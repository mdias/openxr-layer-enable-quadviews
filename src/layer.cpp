// XR_APILAYER_MDIAS_enable_quadviews
//
// Skeleton implicit OpenXR API layer. Everything passes straight through to the
// next element of the call chain; the layer only observes and logs. It reports
// which extensions the application asked for and which ones the runtime offers,
// which is the information the eventual quad-views feature needs in order to
// decide whether it can force XR_VARJO_quad_views onto an app that never asked.

#include "layer_config.h"
#include "log.h"

#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

using quadviews::Log;

namespace {

// Dispatch state for one instance. The layer is a single shared library that may
// serve several instances at once, so this is keyed by handle rather than kept
// in globals.
struct InstanceData {
    PFN_xrGetInstanceProcAddr nextGetInstanceProcAddr = nullptr;
    PFN_xrDestroyInstance nextDestroyInstance = nullptr;
};

std::mutex g_instancesMutex;
std::unordered_map<XrInstance, InstanceData> g_instances;

// Returns a copy so that callers never hold the mutex across a downstream call.
bool GetInstanceData(XrInstance instance, InstanceData *out) {
    std::lock_guard<std::mutex> lock(g_instancesMutex);
    auto it = g_instances.find(instance);
    if (it == g_instances.end()) {
        return false;
    }
    *out = it->second;
    return true;
}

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

void LogRequestedExtensions(const XrInstanceCreateInfo &info) {
    Log("  application requested %u extension(s):", info.enabledExtensionCount);
    for (uint32_t i = 0; i < info.enabledExtensionCount; ++i) {
        const char *name = info.enabledExtensionNames[i];
        Log("    %s", name != nullptr ? name : "<null>");
    }

    Log("  application requested %u explicit API layer(s):", info.enabledApiLayerCount);
    for (uint32_t i = 0; i < info.enabledApiLayerCount; ++i) {
        const char *name = info.enabledApiLayerNames[i];
        Log("    %s", name != nullptr ? name : "<null>");
    }
}

// Asks the rest of the chain what the runtime supports.
//
// This cannot be done by hooking xrEnumerateInstanceExtensionProperties: the
// loader answers the pre-instance form itself, straight from the runtime and
// layer manifests, and never builds a layer call chain for it, so such a hook
// would never fire. Instead we resolve the function downstream and call it --
// the spec requires xrGetInstanceProcAddr to serve this name on a null instance.
//
// A failure here is logged and swallowed; it must never fail instance creation.
void LogRuntimeExtensions(PFN_xrGetInstanceProcAddr nextGetInstanceProcAddr) {
    auto enumerate = PFN_xrEnumerateInstanceExtensionProperties(nullptr);
    XrResult result = nextGetInstanceProcAddr(
        XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties",
        reinterpret_cast<PFN_xrVoidFunction *>(&enumerate));
    if (XR_FAILED(result) || enumerate == nullptr) {
        Log("  could not resolve xrEnumerateInstanceExtensionProperties downstream (%d);"
            " skipping runtime extension probe",
            static_cast<int>(result));
        return;
    }

    uint32_t count = 0;
    result = enumerate(nullptr, 0, &count, nullptr);
    if (XR_FAILED(result)) {
        Log("  runtime extension probe failed while counting (%d)", static_cast<int>(result));
        return;
    }

    std::vector<XrExtensionProperties> properties(count);
    for (XrExtensionProperties &entry : properties) {
        entry.type = XR_TYPE_EXTENSION_PROPERTIES;
        entry.next = nullptr;
    }

    result = enumerate(nullptr, count, &count, properties.data());
    if (XR_FAILED(result)) {
        Log("  runtime extension probe failed while reading (%d)", static_cast<int>(result));
        return;
    }
    properties.resize(count);

    bool hasQuadViews = false;
    Log("  runtime supports %u extension(s):", count);
    for (const XrExtensionProperties &entry : properties) {
        Log("    %.*s (v%u)", static_cast<int>(XR_MAX_EXTENSION_NAME_SIZE), entry.extensionName,
            entry.extensionVersion);
        if (std::strncmp(entry.extensionName, XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
                         XR_MAX_EXTENSION_NAME_SIZE) == 0) {
            hasQuadViews = true;
        }
    }

    // The trigger condition for the feature this layer will eventually implement.
    Log("  %s is %s", XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
        hasQuadViews ? "SUPPORTED by the runtime" : "not supported by the runtime");
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrDestroyInstance(XrInstance instance) {
    InstanceData data;
    if (!GetInstanceData(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    Log("xrDestroyInstance");

    // Forward first: the entry has to stay reachable in case the runtime calls
    // back into the chain while tearing the instance down.
    const XrResult result = data.nextDestroyInstance(instance);

    {
        std::lock_guard<std::mutex> lock(g_instancesMutex);
        g_instances.erase(instance);
    }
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
    if (!GetInstanceData(instance, &data)) {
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

    // Future quad-views hooks go here: xrGetSystemProperties,
    // xrEnumerateViewConfigurations, xrEnumerateViewConfigurationViews,
    // xrCreateSession, xrLocateViews, xrEndFrame.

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
    LogRequestedExtensions(*info);
    LogRuntimeExtensions(nextGetInstanceProcAddr);

    // Advance the chain by one link. The caller's struct is left untouched; only
    // our copy points at the next element.
    XrApiLayerCreateInfo chainedInfo = *apiLayerInfo;
    chainedInfo.nextInfo = nextInfo->next;

    const XrResult result = nextCreateApiLayerInstance(info, &chainedInfo, instance);
    if (XR_FAILED(result)) {
        Log("  downstream xrCreateApiLayerInstance failed (%d)", static_cast<int>(result));
        return result;
    }

    InstanceData data;
    data.nextGetInstanceProcAddr = nextGetInstanceProcAddr;
    const XrResult lookup = nextGetInstanceProcAddr(
        *instance, "xrDestroyInstance",
        reinterpret_cast<PFN_xrVoidFunction *>(&data.nextDestroyInstance));
    if (XR_FAILED(lookup) || data.nextDestroyInstance == nullptr) {
        // Without this pointer our xrDestroyInstance hook could not forward, so
        // stay out of the chain entirely rather than break teardown.
        Log("  could not resolve xrDestroyInstance downstream (%d); tracking disabled for this"
            " instance",
            static_cast<int>(lookup));
        return result;
    }

    {
        std::lock_guard<std::mutex> lock(g_instancesMutex);
        g_instances[*instance] = data;
    }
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
