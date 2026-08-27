// A deliberately quad-view-*aware* OpenXR client, for testing the layer.
//
// It enables XR_VARJO_quad_views and then asks about PRIMARY_STEREO anyway --
// exactly the case the layer used to stand down for. Everything it needs to
// prove lives before session creation, so there is no graphics binding and no
// render loop: it needs a runtime with a system attached, and nothing else.
//
// Expected view count for the PRIMARY_STEREO query:
//
//   without the layer                                            2
//   with the layer                                               4
//   with XR_QUADVIEWSLAYER_OVERRIDE_AWARE_APPS=0                 2

#include <openxr/openxr.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

const char *ResultName(XrInstance instance, XrResult result) {
    static char buffer[XR_MAX_RESULT_STRING_SIZE];
    if (instance == XR_NULL_HANDLE || XR_FAILED(xrResultToString(instance, result, buffer))) {
        std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(result));
    }
    return buffer;
}

bool Check(XrInstance instance, XrResult result, const char *what) {
    if (XR_FAILED(result)) {
        std::fprintf(stderr, "aware_app: %s failed: %s\n", what, ResultName(instance, result));
        return false;
    }
    return true;
}

// Reports whether the runtime advertises quad views, so a run without the layer
// on a runtime that lacks the extension is distinguishable from a run where the
// layer simply did nothing.
bool RuntimeHasQuadViews() {
    uint32_t count = 0;
    if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr))) {
        return false;
    }

    std::vector<XrExtensionProperties> properties(count);
    for (XrExtensionProperties &entry : properties) {
        entry.type = XR_TYPE_EXTENSION_PROPERTIES;
        entry.next = nullptr;
    }
    if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, count, &count, properties.data()))) {
        return false;
    }
    properties.resize(count);

    for (const XrExtensionProperties &entry : properties) {
        if (std::strncmp(entry.extensionName, XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
                         XR_MAX_EXTENSION_NAME_SIZE) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main() {
    const bool runtimeHasQuadViews = RuntimeHasQuadViews();
    std::printf("runtime advertises %s: %s\n", XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
                runtimeHasQuadViews ? "yes" : "no");
    if (!runtimeHasQuadViews) {
        // Enabling it anyway would fail instance creation with
        // XR_ERROR_EXTENSION_NOT_PRESENT, which says nothing about the layer.
        std::fprintf(stderr, "aware_app: runtime has no quad view support; nothing to test\n");
        return 77;  // the automake convention for "skipped"
    }

    // The whole point of this client: enable the extension, then ask about
    // stereo.
    const char *const extensions[] = {XR_VARJO_QUAD_VIEWS_EXTENSION_NAME};

    XrInstanceCreateInfo createInfo{};
    createInfo.type = XR_TYPE_INSTANCE_CREATE_INFO;
    // Declare 1.0 deliberately: Monado exposes quad views to a 1.1 application
    // even without the extension, which would muddy what this test proves.
    createInfo.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    createInfo.applicationInfo.applicationVersion = 1;
    std::snprintf(createInfo.applicationInfo.applicationName,
                  sizeof(createInfo.applicationInfo.applicationName), "quadviews_aware_app");
    createInfo.enabledExtensionCount = 1;
    createInfo.enabledExtensionNames = extensions;

    XrInstance instance = XR_NULL_HANDLE;
    if (!Check(XR_NULL_HANDLE, xrCreateInstance(&createInfo, &instance), "xrCreateInstance")) {
        return 1;
    }

    int status = 1;
    do {
        XrSystemGetInfo systemInfo{};
        systemInfo.type = XR_TYPE_SYSTEM_GET_INFO;
        systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;

        XrSystemId systemId = XR_NULL_SYSTEM_ID;
        if (!Check(instance, xrGetSystem(instance, &systemInfo, &systemId), "xrGetSystem")) {
            break;
        }

        // Two-call idiom, the same one a real application uses to size its
        // swapchain arrays. This is the call the layer rewrites.
        uint32_t viewCount = 0;
        if (!Check(instance,
                   xrEnumerateViewConfigurationViews(instance, systemId,
                                                     XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0,
                                                     &viewCount, nullptr),
                   "xrEnumerateViewConfigurationViews (count)")) {
            break;
        }

        std::vector<XrViewConfigurationView> views(viewCount);
        for (XrViewConfigurationView &view : views) {
            view.type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
            view.next = nullptr;
        }
        if (!Check(instance,
                   xrEnumerateViewConfigurationViews(instance, systemId,
                                                     XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                     viewCount, &viewCount, views.data()),
                   "xrEnumerateViewConfigurationViews (read)")) {
            break;
        }
        views.resize(viewCount);

        std::printf("PRIMARY_STEREO reports %u view(s)%s\n", viewCount,
                    viewCount == 4 ? "  <-- the layer overrode us" : "");
        for (uint32_t i = 0; i < viewCount; ++i) {
            std::printf("  view %u: recommended %ux%u, max %ux%u\n", i,
                        views[i].recommendedImageRectWidth, views[i].recommendedImageRectHeight,
                        views[i].maxImageRectWidth, views[i].maxImageRectHeight);
        }
        status = 0;
    } while (false);

    xrDestroyInstance(instance);
    return status;
}
