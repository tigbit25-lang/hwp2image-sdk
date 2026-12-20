// Java mapping: hwpimg.codec.GifDecoder
//
// GIF87a/89a decoder (first frame): global/local colour tables, transparency
// from the graphic control extension, interlacing and LZW decompression.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {

class GifDecoder {
public:
    static bool isGif(const std::vector<uint8_t>& data);
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
