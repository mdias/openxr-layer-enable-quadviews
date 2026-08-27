#pragma once

namespace quadviews {

// Writes one prefixed line to stderr, and to the file named by
// LAYER_ENV_LOG_FILE if that variable is set. A trailing newline is added.
//
// The file tee exists because the eventual targets are games, frequently under
// Proton, which routinely discard stderr.
[[gnu::format(printf, 1, 2)]] void Log(const char *fmt, ...);

}  // namespace quadviews
