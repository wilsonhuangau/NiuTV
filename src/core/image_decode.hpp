#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fn {

enum class ImageFormat { Unknown, Jpeg, Png, Webp, Gif };

// Magic-byte sniffing (the server serves webp for posters; stb_image / nanovg cannot read it).
ImageFormat sniffImage(const std::string& bytes);

// Decodes a webp file to RGBA8. Returns false on bad data.
bool decodeWebp(const std::string& bytes, int& width, int& height, std::vector<uint8_t>& rgba);

}  // namespace fn
