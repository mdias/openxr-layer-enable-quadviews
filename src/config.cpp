#include "config.h"

#include "layer_config.h"
#include "log.h"

#include <openxr/openxr.h>

#include <cctype>
#include <cstdlib>
#include <string>

namespace quadviews {
namespace {

// Returns fallback when unset, empty, unparseable, or out of range. A bad value
// is reported rather than silently ignored -- a typo in a launch script would
// otherwise look exactly like the feature not working.
int ReadPercent(const char *name, int fallback, int lo, int hi) {
    const char *raw = std::getenv(name);
    if (raw == nullptr || raw[0] == '\0') {
        return fallback;
    }

    int value = 0;
    try {
        size_t consumed = 0;
        const std::string text(raw);
        value = std::stoi(text, &consumed);
        if (consumed != text.size()) {
            Log("%s=\"%s\" is not a number, using %d", name, raw, fallback);
            return fallback;
        }
    } catch (const std::exception &) {
        Log("%s=\"%s\" is not a number, using %d", name, raw, fallback);
        return fallback;
    }

    if (value < lo || value > hi) {
        const int clamped = value < lo ? lo : hi;
        Log("%s=%d is outside [%d, %d], clamping to %d", name, value, lo, hi, clamped);
        return clamped;
    }
    return value;
}

// Same discipline as ReadPercent: anything unrecognised is reported rather than
// quietly treated as false.
bool ReadBool(const char *name, bool fallback) {
    const char *raw = std::getenv(name);
    if (raw == nullptr || raw[0] == '\0') {
        return fallback;
    }

    std::string text(raw);
    for (char &c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }

    if (text == "1" || text == "true" || text == "yes" || text == "on") {
        return true;
    }
    if (text == "0" || text == "false" || text == "no" || text == "off") {
        return false;
    }

    Log("%s=\"%s\" is not a boolean, using %s", name, raw, fallback ? "1" : "0");
    return fallback;
}

Config Load() {
    Config config;
    // 0 is allowed for the FOV: it means "keep whatever focus FOV the runtime gives".
    config.focusFovPercent = ReadPercent(LAYER_ENV_FOCUS_FOV_PERCENT, config.focusFovPercent, 0, 100);
    config.peripheralResPercent =
        ReadPercent(LAYER_ENV_PERIPHERAL_RES_PERCENT, config.peripheralResPercent, 10, 200);
    config.focusResPercent = ReadPercent(LAYER_ENV_FOCUS_RES_PERCENT, config.focusResPercent, 10, 200);
    config.overrideAwareApps = ReadBool(LAYER_ENV_OVERRIDE_AWARE_APPS, config.overrideAwareApps);

    if (config.focusFovPercent == 0) {
        Log("config: focus FOV left to the runtime, peripheral resolution %d%%, focus resolution %d%%",
            config.peripheralResPercent, config.focusResPercent);
    } else {
        Log("config: focus FOV %d%%, peripheral resolution %d%%, focus resolution %d%%",
            config.focusFovPercent, config.peripheralResPercent, config.focusResPercent);
    }
    Log("config: applications that enable %s are %s", XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
        config.overrideAwareApps ? "also overridden" : "left alone");
    return config;
}

}  // namespace

const Config &GetConfig() {
    // Function-local static: parsed once, thread-safe initialisation, and no
    // dependency on static init order across translation units.
    static const Config config = Load();
    return config;
}

}  // namespace quadviews
