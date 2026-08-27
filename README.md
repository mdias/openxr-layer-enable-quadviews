# XR_APILAYER_MDIAS_enable_quadviews

A Linux OpenXR implicit API layer.

> **Vibe coded.** Written almost entirely by an LLM, then exercised against a
> real runtime and headset (WiVRn/Monado, Quest 3).

**Goal:** force quad views on for applications that render in stereo, on runtimes
that do support quad views.

**Current state:** the override works. When an application asks for
`PRIMARY_STEREO` on a runtime that supports quad views, the layer redirects view
enumeration, session begin, and view location to `PRIMARY_QUAD_VARJO`, injecting
`XR_VARJO_quad_views` at instance creation if the application had not enabled it
itself. The application asks about stereo throughout and never learns the
difference — but it does render four views.

**Enabling the extension is not the same as using it.** An application can enable
`XR_VARJO_quad_views` — to probe it, to gate a settings toggle, or because its
engine enables everything the runtime advertises — and still begin its session
with `PRIMARY_STEREO`. Those applications are overridden too. The only thing that
decides whether the layer interferes is the view configuration the application
actually selects; one that really does select `PRIMARY_QUAD_VARJO` never matches
the stereo gate and passes through untouched. Set
`XR_QUADVIEWSLAYER_OVERRIDE_AWARE_APPS=0` to restore the older, more conservative
policy of standing down for anything that names the extension.

**This only works for applications that allocate from the view count the runtime
reports.** An application that hardcodes two views will fail, loudly, at
`xrEnumerateViewConfigurationViews` or `xrEndFrame`. That is inherent to forcing
quad views without a rendering backend, not a defect. `hello_xr` is generic and
works.

One consequence worth knowing about: an application that queries *both* view
configurations before choosing gets four rescaled views back from its
`PRIMARY_STEREO` query, which may skew that choice. This cannot be avoided by
deferring the rewrite until `xrBeginSession` — swapchains are allocated from the
enumerated count long before then. `XR_QUADVIEWSLAYER_OVERRIDE_AWARE_APPS=0` is
the answer for a title where it matters.

## Build

```sh
cmake -B build -S . -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Requires the OpenXR SDK headers (`openxr` on Arch, `libopenxr-dev` on Debian).
The layer links `OpenXR::headers` only — never the loader, since the loader is
what `dlopen`s it.

## Running it

The layer is **opt-in**. Installing an implicit layer makes it visible to every
OpenXR application on the system, so this one stays dormant until you ask for it:

| Variable | Effect |
| --- | --- |
| `XR_QUADVIEWSLAYER_ENABLE` | Set to activate the layer. Without it, the layer does nothing. |
| `XR_QUADVIEWSLAYER_DISABLE` | Set to force the layer off; wins over the enable variable. |
| `XR_QUADVIEWSLAYER_LOG_FILE` | Optional path to also write the log to. Useful under Proton, which usually discards stderr. |

### Tuning

The two view pairs are named the way the extension names them: views 0 and 1 are
the **peripheral** views, views 2 and 3 the **focus** views.

| Variable | Default | Meaning |
| --- | --- | --- |
| `XR_QUADVIEWSLAYER_FOCUS_FOV_PERCENT` | `50` | Focus view FOV half-angles as a percentage of the peripheral view's. **`0` means "keep the runtime's own focus FOV"** — see the warning below. |
| `XR_QUADVIEWSLAYER_PERIPHERAL_RES_PERCENT` | `100` | Recommended image size scale for the peripheral views 0 and 1. |
| `XR_QUADVIEWSLAYER_FOCUS_RES_PERCENT` | `100` | Recommended image size scale for the focus views 2 and 3. |
| `XR_QUADVIEWSLAYER_OVERRIDE_AWARE_APPS` | `1` | Also override applications that enable `XR_VARJO_quad_views` themselves but still select `PRIMARY_STEREO`. `0` stands down for them. Accepts `0/1`, `off/on`, `no/yes`, `false/true`. |

Bad values are reported and fall back to the default; out-of-range values are
clamped and reported. A typo in a launch script should not look like the feature
silently not working.

### On WiVRn, set `XR_QUADVIEWSLAYER_FOCUS_FOV_PERCENT=0`

The resolution scales default to 100 and the FOV override has an off switch
because a runtime offering quad views has usually already sized them on purpose,
and WiVRn very much has. From `compositor::get_view_config`:

> Quad views are the foveated encoder turned inside out. […] Context views never
> reach the headset at more than the encoded resolution, so there is nothing to
> gain from rendering them larger. The inset views cover the band the encoder
> keeps at a 1:1 pixel ratio, so they are rendered at that same density.

So on WiVRn:

- The **peripheral** views are sized to the video stream's encoded resolution.
  Rendering them larger is wasted work; smaller throws away stream quality.
- The **focus** FOV comes from `foveation::inset_fov`, which is **centred on gaze**
  and sized from the encoder's foveation scale, in tangent space.

Forcing the focus views to a fixed fraction of the peripheral FOV therefore
discards both the gaze centring and the encoder alignment: the application renders
its sharp region somewhere other than where the stream preserves detail. The layer
detects this and warns once, but the right setting on WiVRn is to leave them alone:

```sh
XR_QUADVIEWSLAYER_FOCUS_FOV_PERCENT=0
```

Measured on WiVRn, left focus view, same frame — the difference is not subtle:

| | forced 50 % | runtime's own |
| --- | --- | --- |
| horizontal | `L-0.471 R0.349` (47.0°) | `L-0.194 R0.259` (26.0°) |
| vertical | `U0.384 D-0.480` (49.5°) | `U0.070 D-0.400` (26.9°) |
| centre offset from view axis | −3.5°, −2.8° | **+1.9°, −9.5°** |

The forced band covers **3.3× the solid angle** into the same 631×667 swapchain —
so 3.3× less angular density — and sits about 5° left and 7° above where the
runtime puts it. That vertical offset is the gaze prior: WiVRn expects you to be
looking somewhat downward, and keeps its 1:1 pixels there.

The percentage is useful on runtimes that do *not* couple the focus views to
anything — stock Monado's emulated path hardcodes them to half the peripheral FOV
and copies the stereo dimensions into all four views, which really does double the
pixel count.

### Without installing

The build produces a private XDG tree, so you can exercise the real implicit
path without touching `$HOME` or the system:

```sh
LD_LIBRARY_PATH=$PWD/build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} \
XDG_DATA_HOME=$PWD/build/xdg \
XR_QUADVIEWSLAYER_ENABLE=1 \
  openxr_runtime_list_json
```

`LD_LIBRARY_PATH` is needed because the manifest names the library by filename
alone, which the loader hands to `dlopen` — and the build tree is not on the
dynamic linker's search path. Leave it out and `xrCreateInstance` fails outright
with `XR_ERROR_FILE_ACCESS_ERROR`. The `${…:+:…}` suffix appends to any existing
value rather than replacing it; see [Installing](#installing) for why it is
written that way.

Note that `XR_API_LAYER_PATH` will **not** work for this. The loader
deliberately ignores that override when discovering implicit layers
(`FindManifestFiles` passes an empty override variable for
`MANIFEST_TYPE_IMPLICIT_API_LAYER`), so that an environment variable cannot
inject a layer that activates itself. It does work for explicit activation:

```sh
LD_LIBRARY_PATH=$PWD/build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} \
XR_API_LAYER_PATH=$PWD/build \
XR_ENABLE_API_LAYERS=XR_APILAYER_MDIAS_enable_quadviews \
  openxr_runtime_list_json
```

Both variables are needed: `XR_ENABLE_API_LAYERS` alone fails with `failed to
find layer`, because the installed manifest lives in `implicit.d/` while
explicit lookup only scans `explicit.d/`. Colon-separate to chain layers.

Note that explicit activation **ignores** `XR_QUADVIEWSLAYER_ENABLE` and
`XR_QUADVIEWSLAYER_DISABLE` — the layer loads without the former and stays loaded
despite the latter. Those are implicit-layer-only manifest keys, so in explicit
mode `XR_ENABLE_API_LAYERS` is the only switch. `XR_QUADVIEWSLAYER_LOG_FILE` is
ours rather than the loader's, and works in both modes.

### Installing

```sh
sudo cmake --install build --prefix /usr
```

Two files: the library into `/usr/lib/`, and the manifest into
`/usr/share/openxr/1/api_layers/implicit.d/`, which the loader scans as one of
its XDG data directories.

**The prefix matters.** The manifest names the library by filename only, so the
loader resolves it through `dlopen` and the dynamic linker has to be able to find
it. `/usr/lib` is on that path by default; most other prefixes are not. Check
yours with `ldconfig -v -N | grep '^/'`.

A prefix the linker does not search still installs cleanly and still gets the
layer *discovered* — and then every application you enable it for fails at
`xrCreateInstance` with `XR_ERROR_FILE_ACCESS_ERROR` and `Failed loading layer
information`. It is a hard failure, not a silent no-op. Applications that never
set `XR_QUADVIEWSLAYER_ENABLE` are unaffected, since the loader does not touch
the library at all for those.

To use another prefix, tell the linker about its library directory. Registering
it with `ldconfig` is the tidier of the two ways — it is one-time, applies to
every shell, and needs no environment variable:

```sh
cmake --install build --prefix ~/.local
echo "$HOME/.local/lib" | sudo tee /etc/ld.so.conf.d/quadviews-layer.conf
sudo ldconfig
```

If you want no root at all, `LD_LIBRARY_PATH` works instead, per shell session:

```sh
export LD_LIBRARY_PATH=$HOME/.local/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
```

The `${…:+:…}` guard is worth the noise: it appends the separator only when the
variable already has a value. Both of the obvious spellings —
`$HOME/.local/lib:$LD_LIBRARY_PATH` and `$LD_LIBRARY_PATH:$HOME/.local/lib` —
leave an empty entry behind when it is unset, and `ld.so` reads an empty entry as
the current directory. Every program started from that shell would then search
whatever directory it was launched from.

To uninstall, delete the two installed files — adjusting the prefix to whichever
you used:

```sh
sudo rm /usr/share/openxr/1/api_layers/implicit.d/XR_APILAYER_MDIAS_enable_quadviews.json
sudo rm /usr/lib/libXR_APILAYER_MDIAS_enable_quadviews.so
```

## Testing the aware-application path

`tests/aware_app.cpp` builds to `build/quadviews_aware_app`. It enables
`XR_VARJO_quad_views`, declares OpenXR 1.0 (so quad views are exposed to it
*because of the extension* and not because of the 1.1 rule), and then enumerates
`PRIMARY_STEREO`. No graphics binding and no session, so it needs the runtime
running but no headset render loop, and it exits immediately. Pass
`-DBUILD_TESTING_CLIENT=OFF` to skip building it.

```sh
./build/quadviews_aware_app                                    # 2 views
LD_LIBRARY_PATH=$PWD/build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} \
XDG_DATA_HOME=$PWD/build/xdg XR_QUADVIEWSLAYER_ENABLE=1 \
  ./build/quadviews_aware_app                                  # 4 views
```

Measured on WiVRn:

| Run | `PRIMARY_STEREO` view count | Recommended sizes |
| --- | --- | --- |
| without the layer | 2 | 3096×3243 ×2 |
| with the layer | **4** | 1152×1216 ×2, 631×667 ×2 |
| with `XR_QUADVIEWSLAYER_OVERRIDE_AWARE_APPS=0` | 2 | 3096×3243 ×2 |

The layer log distinguishes the two armed paths:

```
  application enables XR_VARJO_quad_views already; no injection needed, but a
  PRIMARY_STEREO session will still be redirected
  override ARMED (extension already enabled by the application): ...
```

versus, for an application that never named the extension:

```
  injecting XR_VARJO_quad_views into xrCreateInstance
  override ARMED (extension injected): ...
```

## Sample output

```
[…] xrCreateApiLayerInstance: application "HelloXR" (version 0)
[…]   OpenXR API:  1.0.60
[…]   application requested 2 extension(s):
[…]     XR_KHR_vulkan_enable
[…]   XR_VARJO_quad_views is SUPPORTED by the runtime
[…]   injecting XR_VARJO_quad_views into xrCreateInstance
[…] config: focus FOV 50%, peripheral resolution 100%, focus resolution 100%
[…] config: applications that enable XR_VARJO_quad_views are also overridden
[…]   override ARMED (extension injected): stereo sessions will be redirected
[…] xrEnumerateViewConfigurationViews: PRIMARY_STEREO -> PRIMARY_QUAD_VARJO, 4 views
[…]   view 0 (peripheral): 1152x1216 -> 1152x1216 (100%)
[…]   view 2 (focus): 631x667 -> 631x667 (100%)
[…] xrBeginSession: PRIMARY_STEREO -> PRIMARY_QUAD_VARJO
```

The direct proof that the injection worked is a *disappearance*: without the
layer, WiVRn logs `System has quad views but it is not allowed to expose them`
and `hello_xr` reports `Available View Configuration Types: (1)`. With it, that
line is gone and the count is `(2)`.

## Layout

| Path | Contents |
| --- | --- |
| `src/layer.cpp` | Negotiation, instance creation (including the extension injection), dispatch. |
| `src/quadviews.{h,cpp}` | The view-configuration hooks and the FOV/resolution math. |
| `src/state.{h,cpp}` | Per-instance and per-session dispatch tables. |
| `src/config.{h,cpp}` | The tuning percentages, parsed and clamped once. |
| `src/log.{h,cpp}` | Prefixed logging to stderr, optionally teed to a file. |
| `src/layer.map` | Linker version script. Exports `xrNegotiateLoaderApiLayerInterface` and nothing else. |
| `src/layer_config.h` | The layer name, its version string, and the names of the environment variables the layer itself reads. |
| `manifest/api_layer.json` | Layer manifest, copied verbatim into the build and install trees — it embeds no paths, so nothing about it is generated. Also where `enable_environment` and `disable_environment` are defined; those two are read by the loader, never by the layer. `implementation_version` must stay `>= 1`, since the loader compares it between duplicate manifests. |
| `tests/aware_app.cpp` | Test client that enables `XR_VARJO_quad_views` and asks about `PRIMARY_STEREO` anyway. The only target here that links the loader. |

## Implementation notes

**Why the extension has to be injected.** Monado's `allowed_to_expose_quad_views`
(`oxr_system.c`) hides the quad view configuration entirely unless the application
enabled `XR_VARJO_quad_views` or declared OpenXR 1.1. Rewriting `xrBeginSession`
alone would name a configuration the runtime does not admit to having. Getting
past that gate is the *only* reason injection exists — which is why an
application that already enabled the extension gets no injection, but is still
overridden.

**Why the whole pipeline has to be rewritten, not just `xrBeginSession`.**
`oxr_session_frame_end.c` returns `XR_ERROR_VALIDATION_FAILURE` unless
`proj->viewCount == 4` once the session is quad. An application still submitting
two projection views would fail on every frame, so view enumeration and view
location are redirected too, and the application really does render four views.

**Why the runtime extension list is probed downstream.** It cannot be obtained by
hooking `xrEnumerateInstanceExtensionProperties`: the loader answers the
pre-instance form itself, from the runtime and layer manifests, and never builds a
layer call chain for it. `RuntimeSupportsQuadViews` instead resolves the function
*downstream* through `nextInfo->nextGetInstanceProcAddr` with a null instance,
which the spec requires to work for that name.

**View order** is `[0]` left peripheral, `[1]` right peripheral, `[2]` left focus,
`[3]` right focus — focus view `i` corresponds to peripheral view `i - 2`.

## Next steps

- Each focus view stays centred on its peripheral view's pose. Eye-tracked focus
  placement is a separate feature; note that WiVRn already does gaze centring
  itself, which is another reason to leave its focus views alone.
- Per-application profiles, if different titles want different tuning.
- Nothing here touches a swapchain. Making a hardcoded-stereo application work
  would require synthesising the focus views in the layer, which means a graphics
  backend.
