#pragma once
#include <string>

namespace fn {
namespace log {

// Append-only log at <datadir>/niutv.log, rotated to niutv.log.1 at ~1 MB. Thread-safe.
// Never log secrets (tokens, passwords).
void write(const char* level, const std::string& msg);
inline void info(const std::string& m) { write("INFO", m); }
inline void warn(const std::string& m) { write("WARN", m); }
inline void error(const std::string& m) { write("ERROR", m); }

void setVerbose(bool on);  // also log every API response body (truncated)
bool verbose();
std::string path();
std::string clip(const std::string& s, size_t maxBytes);  // UTF-8 safe truncate

}  // namespace log
}  // namespace fn
