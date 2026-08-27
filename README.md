# XR_APILAYER_MDIAS_enable_quadviews

A Linux OpenXR implicit API layer.

**Goal:** force quad views on for applications that never request
`XR_VARJO_quad_views`, on runtimes that do support it.

**Current state:** skeleton. The full loader plumbing is in place — negotiation,
call-chain hand-off, per-instance dispatch, teardown — but nothing is modified
yet. Every call passes straight through. The layer only reports, at instance
creation, which extensions the application asked for and which ones the runtime
offers. Those two lists are what the eventual feature has to reason about.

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
| `XR_APILAYER_ENABLE_QUADVIEWS_ENABLE` | Set to activate the layer. Without it, the layer does nothing. |
| `XR_APILAYER_ENABLE_QUADVIEWS_DISABLE` | Set to force the layer off; wins over the enable variable. |
| `XR_APILAYER_ENABLE_QUADVIEWS_LOG_FILE` | Optional path to also write the log to. Useful under Proton, which usually discards stderr. |

### Without installing

The build produces a private XDG tree, so you can exercise the real implicit
path without touching `$HOME` or the system:

```sh
XDG_DATA_HOME=$PWD/build/xdg \
XR_APILAYER_ENABLE_QUADVIEWS_ENABLE=1 \
  openxr_runtime_list_json
```

Note that `XR_API_LAYER_PATH` will **not** work for this. The loader
deliberately ignores that override when discovering implicit layers
(`FindManifestFiles` passes an empty override variable for
`MANIFEST_TYPE_IMPLICIT_API_LAYER`), so that an environment variable cannot
inject a layer that activates itself. It does work for explicit activation:

```sh
XR_API_LAYER_PATH=$PWD/build \
XR_ENABLE_API_LAYERS=XR_APILAYER_MDIAS_enable_quadviews \
  openxr_runtime_list_json
```

Both variables are needed: `XR_ENABLE_API_LAYERS` alone fails with `failed to
find layer`, because the installed manifest lives in `implicit.d/` while
explicit lookup only scans `explicit.d/`. Colon-separate to chain layers.

Note that explicit activation **ignores** `XR_APILAYER_ENABLE_QUADVIEWS_ENABLE`
and `XR_APILAYER_ENABLE_QUADVIEWS_DISABLE` — the layer loads without the former
and stays loaded despite the latter. Those are implicit-layer-only manifest
keys, so in explicit mode `XR_ENABLE_API_LAYERS` is the only switch.
`XR_APILAYER_ENABLE_QUADVIEWS_LOG_FILE` is ours rather than the loader's, and
works in both modes.

### Installing for your user

```sh
cmake --install build --prefix ~/.local
```

That puts the manifest in `~/.local/share/openxr/1/api_layers/implicit.d/`,
which the loader scans via `XDG_DATA_HOME`. The manifest's `library_path` is
made absolute at install time, so it resolves wherever the prefix points.

To uninstall, delete the two installed files:

```sh
rm ~/.local/share/openxr/1/api_layers/implicit.d/XR_APILAYER_MDIAS_enable_quadviews.json
rm ~/.local/lib/libXR_APILAYER_MDIAS_enable_quadviews.so
```

## Sample output

```
[XR_APILAYER_MDIAS_enable_quadviews] xrCreateApiLayerInstance: application "OpenXR-Inventory List" (version 0)
[XR_APILAYER_MDIAS_enable_quadviews]   OpenXR API:  1.0.60
[XR_APILAYER_MDIAS_enable_quadviews]   application requested 0 extension(s):
[XR_APILAYER_MDIAS_enable_quadviews]   runtime supports 62 extension(s):
[XR_APILAYER_MDIAS_enable_quadviews]     XR_VARJO_quad_views (v2)
[XR_APILAYER_MDIAS_enable_quadviews]   XR_VARJO_quad_views is SUPPORTED by the runtime
```

## Layout

| Path | Contents |
| --- | --- |
| `src/layer.cpp` | Negotiation, instance creation, dispatch. The insertion point for future hooks is marked in `layer_xrGetInstanceProcAddr`. |
| `src/log.{h,cpp}` | Prefixed logging to stderr, optionally teed to a file. |
| `src/layer.map` | Linker version script. Exports `xrNegotiateLoaderApiLayerInterface` and nothing else. |
| `src/layer_config.h.in` | Generated header. The layer name is defined once in `CMakeLists.txt` and flows into both the C++ and the manifest. |
| `manifest/api_layer.json.in` | Layer manifest template. |

## Notes for the next step

The runtime extension list cannot be obtained by hooking
`xrEnumerateInstanceExtensionProperties`: the loader answers the pre-instance
form itself, from the runtime and layer manifests, and never builds a layer call
chain for it. `LogRuntimeExtensions` instead resolves the function *downstream*
through `nextInfo->nextGetInstanceProcAddr` with a null instance, which the spec
requires to work for that name.

Against WiVRn, the runtime advertises `XR_VARJO_quad_views` while separately
logging `System has quad views but it is not allowed to expose them` — a hint
that there is runtime-side gating to account for beyond the extension list.
