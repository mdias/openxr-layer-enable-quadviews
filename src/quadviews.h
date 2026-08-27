#pragma once

#include <openxr/openxr.h>

namespace quadviews {

// The view configuration the layer presents to the application, and the one it
// silently substitutes downstream.
//
// XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO and
// XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO_WITH_FOVEATED_INSET are the same
// value; the Varjo spelling is used throughout for consistency with the
// extension the layer injects.
constexpr XrViewConfigurationType kAppViewConfig = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr XrViewConfigurationType kQuadViewConfig = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO;

// Quad views are [0] left peripheral, [1] right peripheral, [2] left focus,
// [3] right focus -- focus view i is derived from peripheral view
// i - kQuadViewCount / 2.
constexpr uint32_t kQuadViewCount = 4;
constexpr uint32_t kStereoViewCount = 2;

// Returns the hook for name, or nullptr if this layer does not intercept it.
// Only consulted for instances with the override armed.
PFN_xrVoidFunction GetQuadViewsHook(const char *name);

}  // namespace quadviews
