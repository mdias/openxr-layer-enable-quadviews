// Quad view interception.
//
// Every hook here follows one rule: rewrite only when the override is armed for
// this handle AND the application named PRIMARY_STEREO. Anything else forwards
// verbatim. The application asks about stereo throughout and never learns that
// the session it is driving is actually a quad view session.

#include "quadviews.h"

#include "config.h"
#include "layer_config.h"
#include "log.h"
#include "state.h"

#include <atomic>
#include <cstring>

namespace quadviews {
namespace {

// Scales one recommended dimension, rounding to nearest, never below 1, and
// never above what the runtime declared as the maximum for that view.
uint32_t ScaleDimension(uint32_t value, int percent, uint32_t maxValue) {
    uint64_t scaled = (static_cast<uint64_t>(value) * static_cast<uint64_t>(percent) + 50) / 100;
    if (scaled < 1) {
        scaled = 1;
    }
    if (maxValue > 0 && scaled > maxValue) {
        scaled = maxValue;
    }
    return static_cast<uint32_t>(scaled);
}

// Logs a message the first time a given call site reaches it. xrLocateViews runs
// once per frame, so unconditional logging there would flood the output.
bool FirstTime(std::atomic<bool> *flag) {
    bool expected = false;
    return flag->compare_exchange_strong(expected, true);
}

void LogViewFovs(const XrView *views, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        Log("  view %u fov L%.3f R%.3f U%.3f D%.3f", i, static_cast<double>(views[i].fov.angleLeft),
            static_cast<double>(views[i].fov.angleRight), static_cast<double>(views[i].fov.angleUp),
            static_cast<double>(views[i].fov.angleDown));
    }
}

// True when two FOVs differ by more than a hair, used only to decide whether the
// override actually fought the runtime for control of the focus views.
bool FovDiffers(const XrFovf &a, const XrFovf &b) {
    constexpr float kTolerance = 0.01f;  // radians, ~0.6 degrees
    const float deltas[] = {a.angleLeft - b.angleLeft, a.angleRight - b.angleRight,
                            a.angleUp - b.angleUp, a.angleDown - b.angleDown};
    for (const float delta : deltas) {
        if (delta > kTolerance || delta < -kTolerance) {
            return true;
        }
    }
    return false;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrEnumerateViewConfigurationViews(
    XrInstance instance, XrSystemId systemId, XrViewConfigurationType viewConfigurationType,
    uint32_t viewCapacityInput, uint32_t *viewCountOutput, XrViewConfigurationView *views) {
    InstanceData data;
    if (!GetInstance(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const bool rewriting = data.overrideArmed && viewConfigurationType == kAppViewConfig;
    const XrViewConfigurationType effective = rewriting ? kQuadViewConfig : viewConfigurationType;

    const XrResult result = data.nextEnumerateViewConfigurationViews(
        instance, systemId, effective, viewCapacityInput, viewCountOutput, views);

    // The capacity-query form carries no views to rescale; the count it reports
    // is the runtime's own (4), which is exactly what the application needs to
    // hear so that it allocates four swapchains.
    if (!rewriting || XR_FAILED(result) || views == nullptr || viewCapacityInput == 0) {
        return result;
    }

    uint32_t count = viewCountOutput != nullptr ? *viewCountOutput : 0;
    if (count > viewCapacityInput) {
        count = viewCapacityInput;
    }

    const Config &config = GetConfig();
    static std::atomic<bool> logged{false};
    const bool announce = FirstTime(&logged);
    if (announce) {
        Log("xrEnumerateViewConfigurationViews: PRIMARY_STEREO -> PRIMARY_QUAD_VARJO, %u views",
            count);
    }

    for (uint32_t i = 0; i < count; ++i) {
        const bool focus = i >= kStereoViewCount;
        const int percent = focus ? config.focusResPercent : config.peripheralResPercent;

        const uint32_t oldWidth = views[i].recommendedImageRectWidth;
        const uint32_t oldHeight = views[i].recommendedImageRectHeight;

        views[i].recommendedImageRectWidth =
            ScaleDimension(oldWidth, percent, views[i].maxImageRectWidth);
        views[i].recommendedImageRectHeight =
            ScaleDimension(oldHeight, percent, views[i].maxImageRectHeight);

        if (announce) {
            Log("  view %u (%s): %ux%u -> %ux%u (%d%%)", i, focus ? "focus" : "peripheral",
                oldWidth, oldHeight,
                views[i].recommendedImageRectWidth, views[i].recommendedImageRectHeight,
                percent);
        }
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrGetViewConfigurationProperties(
    XrInstance instance, XrSystemId systemId, XrViewConfigurationType viewConfigurationType,
    XrViewConfigurationProperties *configurationProperties) {
    InstanceData data;
    if (!GetInstance(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const bool rewriting = data.overrideArmed && viewConfigurationType == kAppViewConfig;
    const XrViewConfigurationType effective = rewriting ? kQuadViewConfig : viewConfigurationType;

    const XrResult result =
        data.nextGetViewConfigurationProperties(instance, systemId, effective, configurationProperties);

    // Hand back the type the application asked about, so its own consistency
    // checks still pass.
    if (rewriting && XR_SUCCEEDED(result) && configurationProperties != nullptr) {
        configurationProperties->viewConfigurationType = viewConfigurationType;
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrEnumerateEnvironmentBlendModes(
    XrInstance instance, XrSystemId systemId, XrViewConfigurationType viewConfigurationType,
    uint32_t environmentBlendModeCapacityInput, uint32_t *environmentBlendModeCountOutput,
    XrEnvironmentBlendMode *environmentBlendModes) {
    InstanceData data;
    if (!GetInstance(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const bool rewriting = data.overrideArmed && viewConfigurationType == kAppViewConfig;
    const XrViewConfigurationType effective = rewriting ? kQuadViewConfig : viewConfigurationType;

    return data.nextEnumerateEnvironmentBlendModes(instance, systemId, effective,
                                                   environmentBlendModeCapacityInput,
                                                   environmentBlendModeCountOutput,
                                                   environmentBlendModes);
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrCreateSession(XrInstance instance,
                                                     const XrSessionCreateInfo *createInfo,
                                                     XrSession *session) {
    InstanceData data;
    if (!GetInstance(instance, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const XrResult result = data.nextCreateSession(instance, createInfo, session);
    if (XR_FAILED(result) || session == nullptr) {
        return result;
    }

    SessionData sessionData;
    sessionData.nextDestroySession = data.nextDestroySession;
    sessionData.nextBeginSession = data.nextBeginSession;
    sessionData.nextLocateViews = data.nextLocateViews;
    sessionData.nextGetVisibilityMaskKHR = data.nextGetVisibilityMaskKHR;
    sessionData.overrideArmed = data.overrideArmed;
    PutSession(*session, sessionData);
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrDestroySession(XrSession session) {
    SessionData data;
    if (!GetSession(session, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }

    // Forward first, so the entry is still reachable if the runtime calls back
    // into the chain during teardown.
    const XrResult result = data.nextDestroySession(session);
    EraseSession(session);
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrBeginSession(XrSession session,
                                                    const XrSessionBeginInfo *beginInfo) {
    SessionData data;
    if (!GetSession(session, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }
    if (beginInfo == nullptr) {
        return XR_ERROR_VALIDATION_FAILURE;
    }

    if (!data.overrideArmed || beginInfo->primaryViewConfigurationType != kAppViewConfig) {
        // Worth saying out loud for the one case that looks like a failure but is
        // not: the override is armed and the application selected quad views by
        // itself, so there is nothing to redirect. Distinguishes "the layer stayed
        // out of the way" from "the layer never ran".
        if (data.overrideArmed && beginInfo->primaryViewConfigurationType == kQuadViewConfig) {
            static std::atomic<bool> logged{false};
            if (FirstTime(&logged)) {
                Log("xrBeginSession: application selected PRIMARY_QUAD_VARJO itself;"
                    " passing through");
            }
        }
        return data.nextBeginSession(session, beginInfo);
    }

    // Copying preserves the next chain, so a chained
    // XrSecondaryViewConfigurationSessionBeginInfoMSFT survives untouched.
    XrSessionBeginInfo overridden = *beginInfo;
    overridden.primaryViewConfigurationType = kQuadViewConfig;

    Log("xrBeginSession: PRIMARY_STEREO -> PRIMARY_QUAD_VARJO");

    const XrResult result = data.nextBeginSession(session, &overridden);
    if (XR_SUCCEEDED(result)) {
        MarkSessionOverridden(session);
    } else {
        Log("  downstream xrBeginSession failed (%d); session was not overridden",
            static_cast<int>(result));
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrLocateViews(XrSession session,
                                                   const XrViewLocateInfo *viewLocateInfo,
                                                   XrViewState *viewState, uint32_t viewCapacityInput,
                                                   uint32_t *viewCountOutput, XrView *views) {
    SessionData data;
    if (!GetSession(session, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }
    if (viewLocateInfo == nullptr) {
        return XR_ERROR_VALIDATION_FAILURE;
    }

    // Gated on overrodeViewConfig rather than overrideArmed: only a session whose
    // xrBeginSession actually succeeded in quad mode should be rewritten here.
    const bool rewriting =
        data.overrodeViewConfig && viewLocateInfo->viewConfigurationType == kAppViewConfig;
    if (!rewriting) {
        return data.nextLocateViews(session, viewLocateInfo, viewState, viewCapacityInput,
                                    viewCountOutput, views);
    }

    XrViewLocateInfo overridden = *viewLocateInfo;
    overridden.viewConfigurationType = kQuadViewConfig;

    const XrResult result = data.nextLocateViews(session, &overridden, viewState, viewCapacityInput,
                                                 viewCountOutput, views);
    if (XR_FAILED(result) || views == nullptr || viewCapacityInput == 0) {
        return result;
    }

    uint32_t count = viewCountOutput != nullptr ? *viewCountOutput : 0;
    if (count > viewCapacityInput) {
        count = viewCapacityInput;
    }
    if (count < kQuadViewCount) {
        // Nothing to derive a focus view from; leave whatever the runtime produced.
        return result;
    }

    const int percent = GetConfig().focusFovPercent;
    static std::atomic<bool> logged{false};
    const bool announce = FirstTime(&logged);

    if (percent == 0) {
        // Sentinel: the runtime's own focus FOV is left exactly as it came back.
        if (announce) {
            Log("xrLocateViews: %u views, focus FOV left to the runtime", count);
            LogViewFovs(views, count);
        }
        return result;
    }

    // Derive the focus FOV from the *peripheral* view rather than from whatever
    // the runtime returned for views 2 and 3.
    //
    // angleLeft and angleDown are negative, so scaling by s < 1 shrinks all four
    // half-angles toward the centre of the peripheral view.
    const float scale = static_cast<float>(percent) / 100.0f;
    bool divergedFromRuntime = false;
    for (uint32_t i = kStereoViewCount; i < kQuadViewCount; ++i) {
        const XrFovf &peripheral = views[i - kStereoViewCount].fov;
        const XrFovf runtimeFocus = views[i].fov;

        views[i].fov.angleLeft = peripheral.angleLeft * scale;
        views[i].fov.angleRight = peripheral.angleRight * scale;
        views[i].fov.angleUp = peripheral.angleUp * scale;
        views[i].fov.angleDown = peripheral.angleDown * scale;

        if (announce && FovDiffers(runtimeFocus, views[i].fov)) {
            divergedFromRuntime = true;
        }
    }

    if (announce) {
        Log("xrLocateViews: %u views, focus FOV forced to %d%% of peripheral", count, percent);
        LogViewFovs(views, count);
        if (divergedFromRuntime) {
            // Worth shouting about: a runtime that computes its own focus views
            // usually has them tied to something. WiVRn centres them on gaze and
            // sizes them to the band its video encoder transmits at a 1:1 pixel
            // ratio, so replacing that makes the application render its sharp
            // region somewhere other than where the encoder preserves detail.
            Log("  WARNING: the runtime supplied a different focus FOV, which this override");
            Log("  discarded. If the runtime couples the focus views to gaze or to a video");
            Log("  encoder, this will look worse, not better. Set %s=0 to keep the runtime's.",
                LAYER_ENV_FOCUS_FOV_PERCENT);
        }
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL layer_xrGetVisibilityMaskKHR(
    XrSession session, XrViewConfigurationType viewConfigurationType, uint32_t viewIndex,
    XrVisibilityMaskTypeKHR visibilityMaskType, XrVisibilityMaskKHR *visibilityMask) {
    SessionData data;
    if (!GetSession(session, &data)) {
        return XR_ERROR_HANDLE_INVALID;
    }
    if (data.nextGetVisibilityMaskKHR == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;
    }

    const bool rewriting =
        data.overrodeViewConfig && viewConfigurationType == kAppViewConfig;
    const XrViewConfigurationType effective = rewriting ? kQuadViewConfig : viewConfigurationType;

    return data.nextGetVisibilityMaskKHR(session, effective, viewIndex, visibilityMaskType,
                                         visibilityMask);
}

}  // namespace

PFN_xrVoidFunction GetQuadViewsHook(const char *name) {
#define RETURN_IF(entry)                                                   \
    if (std::strcmp(name, #entry) == 0) {                                  \
        return reinterpret_cast<PFN_xrVoidFunction>(layer_##entry);        \
    }

    RETURN_IF(xrEnumerateViewConfigurationViews)
    RETURN_IF(xrGetViewConfigurationProperties)
    RETURN_IF(xrEnumerateEnvironmentBlendModes)
    RETURN_IF(xrCreateSession)
    RETURN_IF(xrDestroySession)
    RETURN_IF(xrBeginSession)
    RETURN_IF(xrLocateViews)
    RETURN_IF(xrGetVisibilityMaskKHR)

#undef RETURN_IF
    return nullptr;
}

}  // namespace quadviews
