#pragma once

#include <openxr/openxr.h>

namespace quadviews {

// Downstream entry points plus the decision the layer made for one instance.
//
// overrideArmed is the single gate for every rewrite the layer performs, and it
// is true whenever the runtime actually supports XR_VARJO_quad_views. Whether
// the application enabled the extension itself decides only whether the layer
// has to inject it -- not whether the layer stands down, because an application
// can enable the extension and still select PRIMARY_STEREO.
//
// What protects an application that genuinely uses quad views is not the arming
// but the per-call check in quadviews.cpp: every hook rewrites only when the
// application named PRIMARY_STEREO, so a PRIMARY_QUAD_VARJO caller passes
// through untouched even with the override armed.
struct InstanceData {
    PFN_xrGetInstanceProcAddr nextGetInstanceProcAddr = nullptr;
    PFN_xrDestroyInstance nextDestroyInstance = nullptr;

    PFN_xrEnumerateViewConfigurationViews nextEnumerateViewConfigurationViews = nullptr;
    PFN_xrGetViewConfigurationProperties nextGetViewConfigurationProperties = nullptr;
    PFN_xrEnumerateEnvironmentBlendModes nextEnumerateEnvironmentBlendModes = nullptr;
    PFN_xrCreateSession nextCreateSession = nullptr;
    PFN_xrDestroySession nextDestroySession = nullptr;
    PFN_xrBeginSession nextBeginSession = nullptr;
    PFN_xrLocateViews nextLocateViews = nullptr;
    // Extension entry point: null when XR_KHR_visibility_mask is not enabled.
    PFN_xrGetVisibilityMaskKHR nextGetVisibilityMaskKHR = nullptr;

    bool overrideArmed = false;
};

// Per-session state. The dispatch pointers are copied from the owning instance
// so that the hot path (xrLocateViews, once per frame) needs a single lookup
// rather than session -> instance -> dispatch.
struct SessionData {
    PFN_xrDestroySession nextDestroySession = nullptr;
    PFN_xrBeginSession nextBeginSession = nullptr;
    PFN_xrLocateViews nextLocateViews = nullptr;
    PFN_xrGetVisibilityMaskKHR nextGetVisibilityMaskKHR = nullptr;

    bool overrideArmed = false;
    // Set once xrBeginSession has actually been redirected to quad views, so the
    // frame loop only rewrites views for a session that really was overridden.
    bool overrodeViewConfig = false;
};

// All accessors copy under the lock, so a downstream call is never made while
// holding it.
void PutInstance(XrInstance instance, const InstanceData &data);
bool GetInstance(XrInstance instance, InstanceData *out);
void EraseInstance(XrInstance instance);

void PutSession(XrSession session, const SessionData &data);
bool GetSession(XrSession session, SessionData *out);
void EraseSession(XrSession session);

// Records that this session's view configuration was redirected to quad views.
void MarkSessionOverridden(XrSession session);

}  // namespace quadviews
