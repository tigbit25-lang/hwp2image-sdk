// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/JpegEncoder.h"

#include "hwpimg/codec/ByteWriter.h"

#include <cstring>

namespace hwpimg {
namespace codec {

namespace {

// [한글] 기준선(baseline) JPEG 저장기. 표준(JPEG 부록 K) 양자화 표와 허프만 표를 쓰고, 색은 YCbCr 4:2:0 으로 줄인다.
// ZIGZAG: 8x8 계수를 지그재그 순서로 읽는 위치표.
const int32_t ZIGZAG[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                            12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                            35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                            58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

const int32_t STD_LUMA_Q[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                                14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                                18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                                49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
const int32_t STD_CHROMA_Q[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99,
                                  24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
                                  99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                                  99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};

// Annex K.3 standard Huffman tables: code counts per length 1..16, then symbols.
// [한글] 표준 허프만 표 (길이별 코드 개수 BITS 와 기호 VALS): 휘도/색차의 DC, AC.
const int32_t DC_LUMA_BITS[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
const int32_t DC_LUMA_VALS[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
const int32_t DC_CHROMA_BITS[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
const int32_t DC_CHROMA_VALS[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
const int32_t AC_LUMA_BITS[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
const int32_t AC_LUMA_VALS[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71,
    0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72,
    0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83,
    0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
    0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
const int32_t AC_CHROMA_BITS[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
const int32_t AC_CHROMA_VALS[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22,
    0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1,
    0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
    0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
    0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a,
    0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba,
    0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};

// [한글] BITS/VALS 로 기호별 (코드, 길이) 표를 만든다 (JPEG 부록 C).
struct HuffTable {
    int32_t code[256];
    int32_t size[256];

    HuffTable(const int32_t* bits, const int32_t* vals) {
        for (int32_t i = 0; i < 256; i++) {
            code[i] = 0;
            size[i] = 0;
        }
        int32_t c = 0;
        int32_t k = 0;
        for (int32_t len = 1; len <= 16; len++) {
            for (int32_t i = 0; i < bits[len - 1]; i++) {
                code[vals[k]] = c;
                size[vals[k]] = len;
                c++;
                k++;
            }
            c <<= 1;
        }
    }
};

// [한글] 높은 비트부터 채우는 비트 출력기. 0xFF 바이트 뒤에는 0x00 을 넣는다 (바이트 채우기).
class BitWriter {
public:
    explicit BitWriter(ByteWriter& out) : out_(out), acc_(0), count_(0) {}

    void write(int32_t code, int32_t size) {
        acc_ = (acc_ << size) | (code & ((1 << size) - 1));
        count_ += size;
        while (count_ >= 8) {
            int32_t b = static_cast<int32_t>((acc_ >> (count_ - 8)) & 0xFF);
            out_.u8(b);
            if (b == 0xFF) out_.u8(0); // byte stuffing
            count_ -= 8;
        }
        acc_ &= (1LL << count_) - 1;
    }

    void flush() {
        if (count_ > 0) write(0x7F, 7); // pad with 1-bits
        count_ = 0;
        acc_ = 0;
    }

private:
    ByteWriter& out_;
    int64_t acc_;
    int32_t count_;
};

// [한글] 품질(1..100)로 표준 양자화 표를 늘리거나 줄인다 (libjpeg 와 같은 공식).
void scaleTable(const int32_t* base, int32_t quality, int32_t* out) {
    int32_t scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    for (int32_t i = 0; i < 64; i++) {
        int32_t v = (base[i] * scale + 50) / 100;
        out[i] = v < 1 ? 1 : (v > 255 ? 255 : v);
    }
}

/// AAN forward DCT on an 8x8 block in place (values centred on 0).
// [한글] 8x8 순방향 DCT (AAN 빠른 알고리즘). 행, 열 순서로 한 번씩. 결과의 크기 보정은 divisors 에서 한다.
void fdct(double* d) {
    for (int32_t pass = 0; pass < 2; pass++) {
        for (int32_t i = 0; i < 8; i++) {
            // Rows first (pass 0), then columns (pass 1).
            double* p = pass == 0 ? d + i * 8 : d + i;
            int32_t st = pass == 0 ? 1 : 8;
            double t0 = p[0] + p[7 * st], t7 = p[0] - p[7 * st];
            double t1 = p[1 * st] + p[6 * st], t6 = p[1 * st] - p[6 * st];
            double t2 = p[2 * st] + p[5 * st], t5 = p[2 * st] - p[5 * st];
            double t3 = p[3 * st] + p[4 * st], t4 = p[3 * st] - p[4 * st];
            double t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
            p[0] = t10 + t11;
            p[4 * st] = t10 - t11;
            double z1 = (t12 + t13) * 0.707106781;
            p[2 * st] = t13 + z1;
            p[6 * st] = t13 - z1;
            t10 = t4 + t5;
            t11 = t5 + t6;
            t12 = t6 + t7;
            double z5 = (t10 - t12) * 0.382683433;
            double z2 = 0.541196100 * t10 + z5;
            double z4 = 1.306562965 * t12 + z5;
            double z3 = t11 * 0.707106781;
            double z11 = t7 + z3, z13 = t7 - z3;
            p[5 * st] = z13 + z2;
            p[3 * st] = z13 - z2;
            p[1 * st] = z11 + z4;
            p[7 * st] = z11 - z4;
        }
    }
}

// [한글] AAN DCT 의 행·열별 크기 보정값.
const double AAN_SCALE[8] = {1.0, 1.387039845, 1.306562965, 1.175875602, 1.0, 0.785694958, 0.541196100, 0.275899379};

// [한글] 양자화 값과 AAN 보정을 합친 나눗수 표 (계수를 한 번의 나눗셈으로 양자화).
void divisors(const int32_t* q, double* out) {
    for (int32_t r = 0; r < 8; r++) {
        for (int32_t c = 0; c < 8; c++) {
            out[r * 8 + c] = 1.0 / (q[r * 8 + c] * AAN_SCALE[r] * AAN_SCALE[c] * 8.0);
        }
    }
}

// [한글] |v| 를 나타내는 데 필요한 비트 수 (JPEG 의 크기 범주).
int32_t bitLength(int32_t v) {
    int32_t a = v < 0 ? -v : v;
    int32_t n = 0;
    while (a > 0) {
        n++;
        a >>= 1;
    }
    return n;
}

// [한글] 가장 가까운 정수로 (0.5는 0에서 먼 쪽). 버림 변환만 쓰므로 floor/ceil 호출보다 빠르고 값은 같다.
int32_t roundAway(double v) {
    return static_cast<int32_t>(v < 0 ? v - 0.5 : v + 0.5);
}

// [한글] DC 계수: 앞 블록과의 차이를 허프만 부호로 쓴다.
void encodeDc(BitWriter& bw, int32_t value, int32_t& prevDc, const HuffTable& dc) {
    int32_t diff = value - prevDc;
    prevDc = value;
    int32_t n = bitLength(diff);
    bw.write(dc.code[n], dc.size[n]);
    if (n > 0) bw.write(diff < 0 ? diff - 1 : diff, n);
}

// [한글] 64개 값이 모두 v 인 블록 (빈 바탕). DCT 결과가 DC 는 64v, AC 는 모두 정확히 0이므로 DCT 를 건너뛴다.
/// A block whose samples are all `v`: its DCT is exactly 64 v followed by zeros.
void encodeFlatBlock(BitWriter& bw, double v, const double* div, int32_t& prevDc, const HuffTable& dc,
                     const HuffTable& ac) {
    encodeDc(bw, roundAway(v * 64.0 * div[0]), prevDc, dc);
    bw.write(ac.code[0], ac.size[0]);  // EOB
}

// [한글] 8x8 블록 하나: DCT → 양자화 → DC 는 앞 블록과의 차이, AC 는 0 연속 길이와 값으로 허프만 부호화 (16개 넘는 0은 ZRL, 나머지 0은 EOB).
void encodeBlock(BitWriter& bw, double* block, const double* div, int32_t& prevDc, const HuffTable& dc,
                 const HuffTable& ac) {
    fdct(block);
    int32_t q[64];
    for (int32_t i = 0; i < 64; i++) {
        q[i] = roundAway(block[i] * div[i]);
    }
    encodeDc(bw, q[0], prevDc, dc);

    int32_t run = 0;
    for (int32_t k = 1; k < 64; k++) {
        int32_t v = q[ZIGZAG[k]];
        if (v == 0) {
            run++;
            continue;
        }
        while (run > 15) {
            bw.write(ac.code[0xF0], ac.size[0xF0]);
            run -= 16;
        }
        int32_t s = bitLength(v);
        int32_t sym = (run << 4) | s;
        bw.write(ac.code[sym], ac.size[sym]);
        bw.write(v < 0 ? v - 1 : v, s);
        run = 0;
    }
    if (run > 0) bw.write(ac.code[0], ac.size[0]); // EOB
}

// [한글] (x, y) 부터 size x size 화소가 모두 그림 안에 있고 같은 색인지 (빈 바탕).
bool uniform(const std::vector<int32_t>& px, int32_t w, int32_t h, int32_t x, int32_t y, int32_t size) {
    if (x + size > w || y + size > h) return false;
    const int32_t* top = px.data() + static_cast<size_t>(y) * w + x;
    size_t bytes = static_cast<size_t>(size) * sizeof(int32_t);
    if (std::memcmp(top, top + 1, bytes - sizeof(int32_t)) != 0) return false;
    for (int32_t r = 1; r < size; r++) {
        if (std::memcmp(top, top + static_cast<size_t>(r) * w, bytes) != 0) return false;
    }
    return true;
}

// [한글] DHT 마커로 허프만 표 하나를 쓴다.
void writeDht(ByteWriter& w, int32_t cls, int32_t id, const int32_t* bits, const int32_t* vals) {
    int32_t count = 0;
    for (int32_t i = 0; i < 16; i++) count += bits[i];
    w.u16be(0xFFC4);
    w.u16be(2 + 1 + 16 + count);
    w.u8((cls << 4) | id);
    for (int32_t i = 0; i < 16; i++) w.u8(bits[i]);
    for (int32_t i = 0; i < count; i++) w.u8(vals[i]);
}

} // namespace

// [한글] 비트맵을 JPEG 파일로 만든다: SOI, APP0(JFIF, dpi), DQT, SOF0, DHT, SOS, 본문, EOI.
// 16x16 MCU 마다 휘도 4블록과 2x2 평균한 Cb, Cr 블록을 쓴다. 가장자리는 마지막 화소를 반복해 채운다. quality 는 1..100.
std::vector<uint8_t> JpegEncoder::encode(const raster::Bitmap& bmp, int32_t quality, int32_t dpi) {
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    bool subsample = quality < 90;
    int32_t w = bmp.width();
    int32_t h = bmp.height();

    int32_t qLuma[64];
    int32_t qChroma[64];
    scaleTable(STD_LUMA_Q, quality, qLuma);
    scaleTable(STD_CHROMA_Q, quality, qChroma);
    double dLuma[64];
    double dChroma[64];
    divisors(qLuma, dLuma);
    divisors(qChroma, dChroma);

    ByteWriter out;
    out.u16be(0xFFD8); // SOI
    // APP0 JFIF
    out.u16be(0xFFE0);
    out.u16be(16);
    out.ascii("JFIF");
    out.u8(0);
    out.u8(1);
    out.u8(1);
    out.u8(dpi > 0 ? 1 : 0);
    out.u16be(dpi > 0 ? dpi : 1);
    out.u16be(dpi > 0 ? dpi : 1);
    out.u8(0);
    out.u8(0);
    // DQT (zig-zag order)
    out.u16be(0xFFDB);
    out.u16be(2 + 65 * 2);
    out.u8(0);
    for (int32_t i = 0; i < 64; i++) out.u8(qLuma[ZIGZAG[i]]);
    out.u8(1);
    for (int32_t i = 0; i < 64; i++) out.u8(qChroma[ZIGZAG[i]]);
    // SOF0
    out.u16be(0xFFC0);
    out.u16be(17);
    out.u8(8);
    out.u16be(h);
    out.u16be(w);
    out.u8(3);
    out.u8(1);
    out.u8(subsample ? 0x22 : 0x11);
    out.u8(0);
    out.u8(2);
    out.u8(0x11);
    out.u8(1);
    out.u8(3);
    out.u8(0x11);
    out.u8(1);
    writeDht(out, 0, 0, DC_LUMA_BITS, DC_LUMA_VALS);
    writeDht(out, 1, 0, AC_LUMA_BITS, AC_LUMA_VALS);
    writeDht(out, 0, 1, DC_CHROMA_BITS, DC_CHROMA_VALS);
    writeDht(out, 1, 1, AC_CHROMA_BITS, AC_CHROMA_VALS);
    // SOS
    out.u16be(0xFFDA);
    out.u16be(12);
    out.u8(3);
    out.u8(1);
    out.u8(0x00);
    out.u8(2);
    out.u8(0x11);
    out.u8(3);
    out.u8(0x11);
    out.u8(0);
    out.u8(63);
    out.u8(0);

    HuffTable dcL(DC_LUMA_BITS, DC_LUMA_VALS);
    HuffTable acL(AC_LUMA_BITS, AC_LUMA_VALS);
    HuffTable dcC(DC_CHROMA_BITS, DC_CHROMA_VALS);
    HuffTable acC(AC_CHROMA_BITS, AC_CHROMA_VALS);
    BitWriter bw(out);

    const std::vector<int32_t>& px = bmp.pixels();
    int32_t mcu = subsample ? 16 : 8;
    int32_t prevY = 0;
    int32_t prevCb = 0;
    int32_t prevCr = 0;
    std::vector<double> Y(static_cast<size_t>(mcu * mcu));
    std::vector<double> Cb(static_cast<size_t>(mcu * mcu));
    std::vector<double> Cr(static_cast<size_t>(mcu * mcu));
    double block[64];

    for (int32_t my = 0; my < h; my += mcu) {
        for (int32_t mx = 0; mx < w; mx += mcu) {
            int32_t first = px[static_cast<size_t>(my) * w + mx];
            if (((first >> 24) & 0xFF) == 0xFF && uniform(px, w, h, mx, my, mcu)) {
                int32_t r = (first >> 16) & 0xFF;
                int32_t g = (first >> 8) & 0xFF;
                int32_t b = first & 0xFF;
                double cb = -0.168736 * r - 0.331264 * g + 0.5 * b;
                double cr = 0.5 * r - 0.418688 * g - 0.081312 * b;
                if (subsample) {  // the same rounding as averaging four samples
                    cb = (cb + cb + cb + cb) * 0.25;
                    cr = (cr + cr + cr + cr) * 0.25;
                }
                for (int32_t k = 0; k < (subsample ? 4 : 1); k++) {
                    encodeFlatBlock(bw, 0.299 * r + 0.587 * g + 0.114 * b - 128.0, dLuma, prevY, dcL, acL);
                }
                encodeFlatBlock(bw, cb, dChroma, prevCb, dcC, acC);
                encodeFlatBlock(bw, cr, dChroma, prevCr, dcC, acC);
                continue;
            }
            for (int32_t yy = 0; yy < mcu; yy++) {
                int32_t sy = my + yy < h ? my + yy : h - 1; // replicate edge pixels
                for (int32_t xx = 0; xx < mcu; xx++) {
                    int32_t sx = mx + xx < w ? mx + xx : w - 1;
                    int32_t p = px[static_cast<size_t>(sy) * w + sx];
                    int32_t a = (p >> 24) & 0xFF;
                    int32_t r = (p >> 16) & 0xFF;
                    int32_t g = (p >> 8) & 0xFF;
                    int32_t b = p & 0xFF;
                    if (a != 0xFF) { // composite over white
                        r = (r * a + 255 * (255 - a) + 127) / 255;
                        g = (g * a + 255 * (255 - a) + 127) / 255;
                        b = (b * a + 255 * (255 - a) + 127) / 255;
                    }
                    int32_t i = yy * mcu + xx;
                    Y[i] = 0.299 * r + 0.587 * g + 0.114 * b - 128.0;
                    Cb[i] = -0.168736 * r - 0.331264 * g + 0.5 * b;
                    Cr[i] = 0.5 * r - 0.418688 * g - 0.081312 * b;
                }
            }
            int32_t blocks = subsample ? 2 : 1;
            for (int32_t by = 0; by < blocks; by++) {
                for (int32_t bx = 0; bx < blocks; bx++) {
                    for (int32_t i = 0; i < 64; i++) {
                        block[i] = Y[(by * 8 + i / 8) * mcu + bx * 8 + i % 8];
                    }
                    encodeBlock(bw, block, dLuma, prevY, dcL, acL);
                }
            }
            for (int32_t comp = 0; comp < 2; comp++) {
                const std::vector<double>& src = comp == 0 ? Cb : Cr;
                for (int32_t i = 0; i < 64; i++) {
                    int32_t r = i / 8;
                    int32_t c = i % 8;
                    if (subsample) {
                        int32_t o = (r * 2) * mcu + c * 2;
                        block[i] = (src[o] + src[o + 1] + src[o + mcu] + src[o + mcu + 1]) * 0.25;
                    } else {
                        block[i] = src[r * mcu + c];
                    }
                }
                encodeBlock(bw, block, dChroma, comp == 0 ? prevCb : prevCr, dcC, acC);
            }
        }
    }
    bw.flush();
    out.u16be(0xFFD9); // EOI
    return out.take();
}

} // namespace codec
} // namespace hwpimg
