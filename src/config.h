#pragma once

namespace quadviews {

// Tunables read once from the environment, clamped, and logged on first use.
//
// The resolution scales default to 100 (leave the runtime's recommendation
// alone) because a runtime that offers quad views has usually already sized
// them deliberately. WiVRn, for instance, sets the peripheral views to its video
// stream's encoded resolution and the focus views to the band its encoder keeps
// at a 1:1 pixel ratio (compositor::get_view_config), so scaling either one only
// throws away quality. Scale them when a runtime is *not* doing that -- stock
// Monado's emulated path just copies the stereo dimensions into all four views,
// which really does double the pixel count.
struct Config {
    // Focus view FOV half-angles as a percentage of the peripheral view's.
    //
    // 50 reproduces the hardcoded halving that stock Monado applies to its
    // emulated focus views.
    //
    // 0 is a sentinel meaning "leave the runtime's own focus FOV alone", which
    // is the right choice on a runtime that couples the focus views to
    // something -- WiVRn centres them on gaze and matches them to its encoder's
    // foveation band, and imposing a fixed fraction of the peripheral FOV
    // desynchronises both.
    int focusFovPercent = 50;
    // Recommended image size scale for the peripheral views (0 and 1).
    int peripheralResPercent = 100;
    // Recommended image size scale for the focus views (2 and 3).
    int focusResPercent = 100;

    // Whether to also override applications that enable XR_VARJO_quad_views
    // themselves.
    //
    // Defaults to true because enabling the extension and *using* the quad view
    // configuration are independent: an application may enable it to probe it, to
    // gate a settings toggle, or simply because its engine enables everything the
    // runtime advertises, and still begin its session with PRIMARY_STEREO. What
    // decides whether the layer interferes is the view configuration the
    // application selects, not the extensions it enabled -- an application that
    // really does select PRIMARY_QUAD_VARJO never matches the stereo gate in
    // quadviews.cpp and passes through untouched either way.
    //
    // Set to false to restore the older, more conservative policy of standing
    // down for any application that names the extension.
    bool overrideAwareApps = true;
};

const Config &GetConfig();

}  // namespace quadviews
