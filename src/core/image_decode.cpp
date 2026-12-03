#include "core/image_decode.hpp"

#include <webp/decode.h>

namespace fn {

ImageFormat sniffImage(const std::string& b) {
    if (b.size() >= 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WEBP") == 0) return ImageFormat::Webp;
    if (b.size() >= 3 && (uint8_t)b[0] == 0xFF && (uint8_t)b[1] == 0xD8 && (uint8_t)b[2] == 0xFF) return ImageFormat::Jpeg;
    if (b.size() >= 8 && (uint8_t)b[0] == 0x89 && b.compare(1, 3, "PNG") == 0) return ImageFormat::Png;
    if (b.size() >= 4 && b.compare(0, 3, "GIF") == 0) return ImageFormat::Gif;
    return ImageFormat::Unknown;
}

bool decodeWebp(const std::string& bytes, int& w, int& h, std::vector<uint8_t>& rgba) {
    if (!WebPGetInfo((const uint8_t*)bytes.data(), bytes.size(), &w, &h) || w <= 0 || h <= 0) return false;
    uint8_t* out = WebPDecodeRGBA((const uint8_t*)bytes.data(), bytes.size(), &w, &h);
    if (!out) return false;
    rgba.assign(out, out + (size_t)w * h * 4);
    WebPFree(out);
    return true;
}

}  // namespace fn
