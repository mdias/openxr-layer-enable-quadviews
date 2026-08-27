// The layer's own names. Every environment variable here is read by this layer;
// the loader's enable_environment / disable_environment pair lives in
// manifest/api_layer.json.in, which is the only thing that reads them.
//
// LAYER_NAME is repeated in CMakeLists.txt, which needs it for the target name,
// the library filename and the manifest paths.

#pragma once

#define LAYER_NAME "XR_APILAYER_MDIAS_enable_quadviews"
#define LAYER_VERSION_STRING "0.1.0"

// Optional path to tee log output to, for hosts that swallow stderr.
#define LAYER_ENV_LOG_FILE "XR_QUADVIEWSLAYER_LOG_FILE"

// Quad view tunables. See config.h for what they mean and why the defaults are
// what they are.
#define LAYER_ENV_FOCUS_FOV_PERCENT "XR_QUADVIEWSLAYER_FOCUS_FOV_PERCENT"
#define LAYER_ENV_PERIPHERAL_RES_PERCENT "XR_QUADVIEWSLAYER_PERIPHERAL_RES_PERCENT"
#define LAYER_ENV_FOCUS_RES_PERCENT "XR_QUADVIEWSLAYER_FOCUS_RES_PERCENT"
#define LAYER_ENV_OVERRIDE_AWARE_APPS "XR_QUADVIEWSLAYER_OVERRIDE_AWARE_APPS"
