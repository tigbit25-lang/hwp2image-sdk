#include "hwpimg/font/FontSet.h"

namespace hwpimg {
namespace font {

namespace {
// Look-alike characters for symbols the bundled fonts lack: {missing, substitute}.
const int32_t LOOK_ALIKES[][2] = {
    {0x2613, 0x00D7},  // SALTIRE -> MULTIPLICATION SIGN
    {0x2715, 0x00D7},  // MULTIPLICATION X
    {0x2716, 0x00D7},  // HEAVY MULTIPLICATION X
    {0x2717, 0x00D7},  // BALLOT X
    {0x2718, 0x00D7},  // HEAVY BALLOT X
    {0x2713, 0x221A},  // CHECK MARK -> SQUARE ROOT
    {0x2714, 0x221A},  // HEAVY CHECK MARK
    {0x2012, 0x2013},  // FIGURE DASH -> EN DASH
    {0x2E3A, 0x2014},  // TWO-EM DASH -> EM DASH
    {0x22C5, 0x00B7},  // DOT OPERATOR -> MIDDLE DOT
    {0x2219, 0x00B7},  // BULLET OPERATOR
    {0x223C, 0x007E},  // TILDE OPERATOR -> TILDE
    {0x2218, 0x00B0},  // RING OPERATOR -> DEGREE SIGN
    {0x27E8, 0x3008},  // MATHEMATICAL ANGLE BRACKETS -> CJK ANGLE BRACKETS
    {0x27E9, 0x3009},
    {0x22F1, 0x2026},  // DOWN RIGHT DIAGONAL ELLIPSIS -> ELLIPSIS
};
}

int32_t FontSet::find(int32_t codePoint, int32_t& glyph) const {
    for (size_t i = 0; i < faces_.size(); i++) {
        int32_t g = faces_[i].font().glyphIndex(codePoint);
        if (g != 0) {
            glyph = g;
            return static_cast<int32_t>(i);
        }
    }
    for (const auto& pair : LOOK_ALIKES) {
        if (pair[0] == codePoint) return find(pair[1], glyph);
    }
    glyph = 0;
    return 0;
}

} // namespace font
} // namespace hwpimg
