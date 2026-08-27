#include "log.h"

#include "layer_config.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace quadviews {
namespace {

std::mutex g_logMutex;

// Opened lazily on first use and deliberately never closed: the layer can be
// unloaded at an awkward point during process teardown, and leaking one FILE*
// for the process lifetime is cheaper than racing that.
FILE *LogFile() {
    static FILE *file = [] () -> FILE * {
        const char *path = std::getenv(LAYER_ENV_LOG_FILE);
        if (path == nullptr || path[0] == '\0') {
            return nullptr;
        }
        return std::fopen(path, "a");
    }();
    return file;
}

}  // namespace

void Log(const char *fmt, ...) {
    char message[2048];

    va_list args;
    va_start(args, fmt);
    std::vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    std::lock_guard<std::mutex> lock(g_logMutex);

    std::fprintf(stderr, "[" LAYER_NAME "] %s\n", message);
    std::fflush(stderr);

    if (FILE *file = LogFile()) {
        std::fprintf(file, "[" LAYER_NAME "] %s\n", message);
        std::fflush(file);
    }
}

}  // namespace quadviews
