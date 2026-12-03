#pragma once
#include <string>

namespace fn {

// Lower-case hex digests (own implementations, no mbedtls/openssl dependency).
std::string md5Hex(const std::string& data);
std::string sha256Hex(const std::string& data);

}  // namespace fn
