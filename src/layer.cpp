// XR_APILAYER_MDIAS_enable_quadviews
//
// Implicit OpenXR API layer that forces quad views onto applications which
// select the stereo view configuration, on runtimes that support quad views --
// including applications that enable XR_VARJO_quad_views but never use it.
//
// This file owns the loader-facing plumbing: negotiation, instance creation, and
// the xrGetInstanceProcAddr dispatch. The view configuration rewriting itself
// lives in quadviews.cpp.
//
// Two things have to happen for the override to work, and this file does the
// first: the extension must be injected into xrCreateInstance. Monado's
// allowed_to_expose_quad_views() hides the quad view configuration entirely
// unless the application enabled XR_VARJO_quad_views or declared OpenXR 1.1, so
// rewriting xrBeginSession alone would target a configuration the runtime never
// admits to having.

#include "config.h"
#include "layer_config.h"
#include "log.h"
#include "quadviews.h"
#include "state.h"

#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include <cstring>
#include <string>
#include <vector>

using quadviews::Config;
using quadviews::GetConfig;
using quadviews::GetInstance;
using quadviews::InstanceData;
using quadviews::Log;

namespace {

// The fixed-size char arrays in XrApplicationInfo are not guaranteed to be
// NUL-terminated by a misbehaving application, so every print of one is bounded.
void LogApplicationInfo(const XrInstanceCreateInfo &info) {
    const XrApplicationInfo &app = info.applicationInfo;
    const XrVersion api = app.apiVersion;

    Log("xrCreateApiLayerInstance: application \"%.*s\" (version %u)",
        static_cast<int>(XR_MAX_APPLICATION_NAME_SIZE), app.applicationName,
        app.applicationVersion);
    Log("  engine:      \"%.*s\" (version %u)",
        static_cast<int>(XR_MAX_ENGINE_NAME_SIZE), app.engineName, app.engineVersion);
    Log("  OpenXR API:  %d.%d.%d", static_cast<int>(XR_VERSION_MAJOR(api)),
        static_cast<int>(XR_VERSION_MINOR(api)), static_cast<int>(XR_VERSION_PATCH(api)));
}

// Returns true if the application enabled XR_VARJO_quad_views itself, which
// decides only whether the layer needs to inject the extension -- not whether it
// stands down. See the decision block in layer_xrCreateApiLayerInstance.
bool LogRequestedExtensions(const XrInstanceCreateInfo &info) {
    bool appRequestedQuadViews = false;

    Log("  application requested %u extension(s):", info.enabledExtensionCount);
    for (uint32_t i = 0; i < info.enabledExtensionCount; ++i) {
        const char *name = info.enabledExtensionNames[i];
        Log("    %s", name != nullptr ? name : "<null>");
        if (name != nullptr && std::strcmp(name, XR_VARJO_QUAD_VIEWS_EXTENSION_NAME) == 0) {
            appRequestedQuadViews = true;
        }
    }

    Log("  application requested %u explicit API layer(s):", info.enabledApiLayerCount);
    for (uint32_t i = 0; i < info.enabledApiLayerCount; ++i) {
        const char *name = info.enabledApiLayerNames[i];
        Log("    %s", name != nullptr ? name : "<null>");
    }
    return appRequestedQuadViews;
}

// Asks the rest of the chain what the runtime supports, and reports whether
// XR_VARJO_quad_views is among it.
//
// This cannot be done by hooking xrEnumerateInstanceExtensionProperties: the
// loader answers the pre-instance form itself, straight from the runtime and
// layer manifests, and never builds a layer call chain for it, so such a hook
// would never fire. Instead we resolve the function downstream and call it --
// the spec requires xrGetInstanceProcAddr to serve this name on a null instance.
//
// A failure here is logged and treated as "no quad views"; it must never fail
// instance creation.
bool RuntimeSupportsQuadViews(PFN_xrGetInstanceProcAddr nextGetInstanceProcAddr, bool verbose) {
    auto enumerate = PFN_xrEnumerateInstanceExtensionProperties(nullptr);
    XrResult result = nextGetInstanceProcAddr(
        XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties",
        reinterpret_cast<PFN_xrVoidFunction *>(&enumerate));
    if (XR_FAILED(result) || enumerate == nullptr) {
        Log("  could not resolve xrEnumerateInstanceExtensionProperties downstream (%d);"
            " assuming no quad view support",
            static_cast<int>(result));
        return false;
    }

    uint32_t count = 0;
    result = enumerate(nullptr, 0, &count, nullptr);
    if (XR_FAILED(result)) {
        Log("  runtime extension probe failed while counting (%d)", static_cast<int>(result));
        return false;
    }

    std::vector<XrExtensionProperties> properties(count);
    for (XrExtensionProperties &entry : properties) {
        entry.type = XR_TYPE_EXTENSION_PROPERTIES;
        entry.next = nullptr;
    }

    result = enumerate(nullptr, count, &count, properties.data());
    if (XR_FAILED(result)) {
        Log("  runtime extension probe failed while reading (%d)", static_cast<int>(result));
        return false;
    }
    properties.resize(count);

    bool hasQuadViews = false;
    if (verbose) {
        Log("  runtime supports %u extension(s):", count);
    }
    for (const XrExtensionProperties &entry : properties) {
        if (verbose) {
            Log("    %.*s (v%u)", static_cast<int>(XR_MAX_EXTENSION_NAME_SIZE), entry.extensionName,
                entry.extensionVersion);
        }
        if (std::strncmp(entry.extensionName, XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
                         XR_MAX_EXTENSION_NAME_SIZE) == 0) {
            hasQuadViews = true;
        }
    }

    Log("  %s is %s", XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
        hasQuadViews ? "SUPPORTED by the runtime" : "not supported by the runtime");
    return hasQuadViews;
}

// Resolves one downstream entry point, leaving the slot null on any failure.
bool Resolve(XrInstance instance, PFN_xrGetInstanceProcAddr gipa, const char *name,
             PFN_xrVoidFunction *slot) {
    const XrResult result = gipa(instance, name, slot);
    if (XR_FAILED(result) || *slot == nullptr) {
        *slot = nullptr;
        return false;
    }
    return true;
}

// Resolves the entry points the quad view hooks forward to. Returns false if any
// is missing, in which case the override must be disarmed -- a hook that cannot
// forward would break the application outright.
bool ResolveQuadViewDispatch(XrInstance instance, PFN_xrGetInstanceProcAddr gipa,
                             InstanceData *data) {
    struct Entry {
        const char *name;
        PFN_xrVoidFunction *slot;
    };

    const Entry required[] = {
        {"xrEnumerateViewConfigurationViews",
         reinterpret_cast<PFN_xrVoidFunction *>(&data->nextEnumerateViewConfigurationViews)},
        {"xrGetViewConfigurationProperties",
         reinterpret_cast<PFN_xrVoidFunction *>(&data->nextGetViewConfigurationProperties)},
        {"xrEnumerateEnvironmentBlendModes",
         reinterpret_cast<PFN_xrVoidFunction *>(&data->nextEnumerateEnvironmentBlendModes)},
        {"xrCreateSession", reinterpret_cast<PFN_xrVoidFunction *>(&data->nextCreateSession)},
        {"xrDestroySession", reinterpret_cast<PFN_xrVoidFunction *>(&data->nextDestroySession)},
        {"xrBeginSession", reinterpret_cast<PFN_xrVoidFunction *>(&data->nextBeginSession)},
        {"xrLocateViews", reinterpret_cast<PFN_xrVoidFunction *>(&data->nextLocateViews)},
    };

    for (const Entry &entry : required) {
        if (!Resolve(instance, gipa, entry.name, entry.slot)) {
            Log("  could not resolve %s downstream", entry.name);
            return false;
        }
    }

    // Optional: only present when the application enabled XR_KHR_visibility_mask.
    // A failure here leaves the pointer null and the hook simply unregistered.
    Resolve(instance, gipa, "xrGetVisibilityMaskKHR",
            reinterpret_cast<PFN_xrVoidFunction *>(&data->nextGetVisibilityMaskKHR));

    return true;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrDestroyInstance(XrInstance instance) {
    InstanceData data;
    if (!GetInstance(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    Log("xrDestroyInstance");

    // Forward first: the entry has to stay reachable in case the runtime calls
    // back into the chain while tearing the instance down.
    const XrResult result = data.nextDestroyInstance(instance);
    quadviews::EraseInstance(instance);
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrGetInstanceProcAddr(XrInstance instance, const char *name,
                                                           PFN_xrVoidFunction *function) {
    if (name == nullptr || function == nullptr) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    *function = nullptr;

    // Pre-instance entry points (xrCreateInstance,
    // xrEnumerateInstanceExtensionProperties, xrEnumerateApiLayerProperties) are
    // serviced by the loader itself, so we have no chain to forward a null
    // instance to.
    if (instance == XR_NULL_HANDLE) {
        return XR_ERROR_HANDLE_INVALID;
    }

    InstanceData data;
    if (!GetInstance(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    if (std::strcmp(name, "xrGetInstanceProcAddr") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(layer_xrGetInstanceProcAddr);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrDestroyInstance") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(layer_xrDestroyInstance);
        return XR_SUCCESS;
    }

    if (data.overrideArmed) {
        // xrGetVisibilityMaskKHR is an extension entry point: only claim it if the
        // runtime actually exposes it, otherwise let the downstream failure stand
        // rather than handing back a pointer to a function nothing implements.
        const bool isVisibilityMask = std::strcmp(name, "xrGetVisibilityMaskKHR") == 0;
        if (!isVisibilityMask || data.nextGetVisibilityMaskKHR != nullptr) {
            if (PFN_xrVoidFunction hook = quadviews::GetQuadViewsHook(name)) {
                *function = hook;
                return XR_SUCCESS;
            }
        }
    }

    return data.nextGetInstanceProcAddr(instance, name, function);
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrCreateApiLayerInstance(
    const XrInstanceCreateInfo *info, const XrApiLayerCreateInfo *apiLayerInfo,
    XrInstance *instance) {
    if (info == nullptr || apiLayerInfo == nullptr || apiLayerInfo->nextInfo == nullptr ||
        instance == nullptr) {
        return XR_ERROR_VALIDATION_FAILURE;
    }

    XrApiLayerNextInfo *nextInfo = apiLayerInfo->nextInfo;
    const PFN_xrGetInstanceProcAddr nextGetInstanceProcAddr = nextInfo->nextGetInstanceProcAddr;
    const PFN_xrCreateApiLayerInstance nextCreateApiLayerInstance =
        nextInfo->nextCreateApiLayerInstance;
    if (nextGetInstanceProcAddr == nullptr || nextCreateApiLayerInstance == nullptr) {
        return XR_ERROR_VALIDATION_FAILURE;
    }

    Log("%s %s", LAYER_NAME, LAYER_VERSION_STRING);
    LogApplicationInfo(*info);
    const bool appRequestedQuadViews = LogRequestedExtensions(*info);
    const bool runtimeHasQuadViews =
        RuntimeSupportsQuadViews(nextGetInstanceProcAddr, /*verbose=*/true);

    // Two independent decisions.
    //
    // Injection exists only to get past Monado's allowed_to_expose_quad_views(),
    // which hides the quad view configuration unless the application enabled the
    // extension. An application that enabled it has already passed that gate, so
    // there is nothing to inject -- but every reason to still arm, because
    // enabling the extension is not the same as using the view configuration.
    bool inject = false;       // add XR_VARJO_quad_views to xrCreateInstance
    bool armOverride = false;  // rewrite PRIMARY_STEREO -> PRIMARY_QUAD_VARJO

    if (!runtimeHasQuadViews) {
        Log("  runtime has no quad view support; standing down");
    } else if (appRequestedQuadViews && !GetConfig().overrideAwareApps) {
        Log("  application enables %s and %s is off; standing down",
            XR_VARJO_QUAD_VIEWS_EXTENSION_NAME, LAYER_ENV_OVERRIDE_AWARE_APPS);
    } else {
        armOverride = true;
        // Never inject a name the application already listed.
        inject = !appRequestedQuadViews;
        if (appRequestedQuadViews) {
            Log("  application enables %s already; no injection needed, but a"
                " PRIMARY_STEREO session will still be redirected",
                XR_VARJO_QUAD_VIEWS_EXTENSION_NAME);
        }
    }

    // Advance the chain by one link. The caller's struct is left untouched; only
    // our copy points at the next element.
    XrApiLayerCreateInfo chainedInfo = *apiLayerInfo;
    chainedInfo.nextInfo = nextInfo->next;

    // Injecting the extension is what unlocks the quad view configuration. The
    // extension list is copied rather than modified in place -- the caller's
    // struct belongs to the application.
    XrInstanceCreateInfo chainedCreateInfo = *info;
    std::vector<const char *> extensions;
    if (inject) {
        extensions.reserve(info->enabledExtensionCount + 1);
        for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
            extensions.push_back(info->enabledExtensionNames[i]);
        }
        extensions.push_back(XR_VARJO_QUAD_VIEWS_EXTENSION_NAME);

        chainedCreateInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        chainedCreateInfo.enabledExtensionNames = extensions.data();
        Log("  injecting %s into xrCreateInstance", XR_VARJO_QUAD_VIEWS_EXTENSION_NAME);
    }

    const XrResult result = nextCreateApiLayerInstance(&chainedCreateInfo, &chainedInfo, instance);
    if (XR_FAILED(result)) {
        Log("  downstream xrCreateApiLayerInstance failed (%d)", static_cast<int>(result));
        return result;
    }

    InstanceData data;
    data.nextGetInstanceProcAddr = nextGetInstanceProcAddr;

    // xrDestroyInstance is the one entry point needed even when standing down,
    // for teardown. Without it, stay out of the chain entirely.
    if (!Resolve(*instance, nextGetInstanceProcAddr, "xrDestroyInstance",
                 reinterpret_cast<PFN_xrVoidFunction *>(&data.nextDestroyInstance))) {
        Log("  could not resolve xrDestroyInstance downstream;"
            " tracking disabled for this instance");
        return result;
    }

    // Disarm rather than bail: a missing view entry point costs the feature, not
    // the application.
    if (armOverride && !ResolveQuadViewDispatch(*instance, nextGetInstanceProcAddr, &data)) {
        Log("  quad view dispatch incomplete; override disarmed for this instance");
        armOverride = false;
    }

    data.overrideArmed = armOverride;
    if (armOverride) {
        const Config &config = GetConfig();
        Log("  override ARMED (%s): stereo sessions will be redirected to quad views"
            " (focus FOV %d%%, peripheral res %d%%, focus res %d%%)",
            inject ? "extension injected" : "extension already enabled by the application",
            config.focusFovPercent, config.peripheralResPercent, config.focusResPercent);
    }

    quadviews::PutInstance(*instance, data);
    return result;
}

}  // namespace

extern "C" [[gnu::visibility("default")]] XRAPI_ATTR XrResult XRAPI_CALL
xrNegotiateLoaderApiLayerInterface(const XrNegotiateLoaderInfo *loaderInfo, const char *layerName,
                                   XrNegotiateApiLayerRequest *apiLayerRequest) {
    if (loaderInfo == nullptr || apiLayerRequest == nullptr) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    if (layerName != nullptr && std::strcmp(layerName, LAYER_NAME) != 0) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    if (loaderInfo->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        loaderInfo->structVersion != XR_LOADER_INFO_STRUCT_VERSION ||
        loaderInfo->structSize != sizeof(XrNegotiateLoaderInfo)) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    // The request struct reuses the *info* version macro; there is no
    // XR_API_LAYER_REQUEST_STRUCT_VERSION.
    if (apiLayerRequest->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST ||
        apiLayerRequest->structVersion != XR_API_LAYER_INFO_STRUCT_VERSION ||
        apiLayerRequest->structSize != sizeof(XrNegotiateApiLayerRequest)) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    if (XR_CURRENT_LOADER_API_LAYER_VERSION < loaderInfo->minInterfaceVersion ||
        XR_CURRENT_LOADER_API_LAYER_VERSION > loaderInfo->maxInterfaceVersion) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    if (XR_CURRENT_API_VERSION < loaderInfo->minApiVersion ||
        XR_CURRENT_API_VERSION > loaderInfo->maxApiVersion) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    apiLayerRequest->layerInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    apiLayerRequest->layerApiVersion = XR_CURRENT_API_VERSION;
    apiLayerRequest->getInstanceProcAddr = layer_xrGetInstanceProcAddr;
    apiLayerRequest->createApiLayerInstance = layer_xrCreateApiLayerInstance;
    return XR_SUCCESS;
}
