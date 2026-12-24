// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/JpegDecoder.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace codec {

using io::ByteReader;

namespace {

// [한글] JPEG 읽기 (문서 속 사진): 기준선(SOF0/1)과 프로그레시브(SOF2), 허프만 부호화만 지원한다
// (무손실·산술 부호화는 Unsupported). 회색, YCbCr/RGB 3성분, CMYK/YCCK 4성분과 모든 표본화 비율을 다룬다.
// ZIGZAG: 지그재그 순서 → 8x8 위치. MAX_COEFFICIENTS: 계수 메모리 상한 (깨진 파일 보호).
const int32_t ZIGZAG[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                            12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                            35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                            58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

const int64_t MAX_COEFFICIENTS = 64LL * 1024 * 1024;

// [한글] 손상 오류 (CorruptFile) 를 만든다.
HwpException corrupt(const char* what) {
    return HwpException(ErrorCode::CorruptFile, std::string("JPEG: ") + what);
}

// [한글] 허프만 표: 9비트 빠른 찾기 표 + 길이별 최대 코드로 나머지를 찾는다.
class Huffman {
public:
    bool defined = false;
    // Canonical decoding tables (T.81 F.2.2.3).
    int32_t maxCode[18] = {};
    int32_t valPtr[17] = {};
    int32_t minCode[17] = {};
    std::vector<int32_t> values;
    // 9-bit fast lookup: (length << 8) | value, or 0 when the code is longer.
    std::vector<int32_t> fast;

    void build(const int32_t counts[16], const std::vector<int32_t>& symbols) {
        values = symbols;
        fast.assign(512, 0);
        int32_t code = 0;
        int32_t k = 0;
        for (int32_t len = 1; len <= 16; len++) {
            valPtr[len] = k;
            minCode[len] = code;
            code += counts[len - 1];
            k += counts[len - 1];
            maxCode[len] = counts[len - 1] > 0 ? code - 1 : -1;
            code <<= 1;
        }
        maxCode[17] = 0x7FFFFFFF;
        // Fill the fast table.
        code = 0;
        k = 0;
        for (int32_t len = 1; len <= 9; len++) {
            for (int32_t i = 0; i < counts[len - 1]; i++, k++) {
                int32_t c = (minCode[len] + i) << (9 - len);
                int32_t n = 1 << (9 - len);
                for (int32_t j = 0; j < n; j++) fast[static_cast<size_t>(c + j)] = (len << 8) | values[static_cast<size_t>(k)];
            }
        }
        defined = true;
    }
};

// [한글] 색 성분 하나: 표본화 비율(h, v), 양자화 표 번호, 블록 수, 계수 저장소(프로그레시브), 풀린 화소.
struct Component {
    int32_t id = 0;
    int32_t h = 1;
    int32_t v = 1;
    int32_t tq = 0;
    int32_t blocksPerLine = 0;     // padded to whole MCUs
    int32_t blocksPerColumn = 0;
    int32_t usedBlocksPerLine = 0; // ceil(componentWidth / 8)
    int32_t usedBlocksPerColumn = 0;
    std::vector<int32_t> coefs;    // natural order, blocksPerLine * blocksPerColumn * 64
    int32_t dcTable = 0;
    int32_t acTable = 0;
    int32_t pred = 0;
    std::vector<uint8_t> pixels;   // blocksPerLine*8 wide
};

// [한글] 엔트로피 부호 비트 읽기: 0xFF00 바이트 채우기를 풀고, 마커(RSTn 등)를 만나면 0 비트를 넣는다.
class BitReader {
public:
    BitReader(const std::vector<uint8_t>& d, int64_t pos) : data_(d), pos_(pos) {}

    int32_t bit() {
        if (count_ == 0) fill();
        count_--;
        return (buffer_ >> count_) & 1;
    }

    int32_t bits(int32_t n) {
        int32_t v = 0;
        for (int32_t i = 0; i < n; i++) v = (v << 1) | bit();
        return v;
    }

    int32_t peek9() {
        while (count_ < 9) fillByte();
        return (buffer_ >> (count_ - 9)) & 0x1FF;
    }

    void skip(int32_t n) { count_ -= n; }

    /// Value of `n` bits as a signed DCT magnitude (T.81 F.2.2.1 EXTEND).
    int32_t receiveExtend(int32_t n) {
        if (n == 0) return 0;
        int32_t v = bits(n);
        if (v < (1 << (n - 1))) v = v - (1 << n) + 1;
        return v;
    }

    int32_t decode(const Huffman& h) {
        if (!h.defined) throw corrupt("missing Huffman table");
        int32_t f = h.fast[static_cast<size_t>(peek9())];
        if (f != 0) {
            skip(f >> 8);
            return f & 0xFF;
        }
        int32_t code = 0;
        for (int32_t len = 1; len <= 16; len++) {
            code = (code << 1) | bit();
            if (h.maxCode[len] >= 0 && code <= h.maxCode[len]) {
                int32_t idx = h.valPtr[len] + code - h.minCode[len];
                if (idx < 0 || idx >= static_cast<int32_t>(h.values.size())) throw corrupt("bad Huffman code");
                return h.values[static_cast<size_t>(idx)];
            }
        }
        throw corrupt("bad Huffman code");
    }

    /// Discards buffered bits and skips the next RSTn marker.
    void restart() {
        count_ = 0;
        buffer_ = 0;
        markerHit_ = false;
        while (pos_ + 1 < static_cast<int64_t>(data_.size())) {
            int32_t b = data_[static_cast<size_t>(pos_)] & 0xFF;
            int32_t m = data_[static_cast<size_t>(pos_ + 1)] & 0xFF;
            if (b == 0xFF && m >= 0xD0 && m <= 0xD7) {
                pos_ += 2;
                return;
            }
            if (b == 0xFF && m != 0 && m != 0xFF) return;  // some other marker: leave it
            pos_++;
        }
    }

    /// Position of the first byte not consumed (the next marker after the scan).
    int64_t endOfScan() {
        int64_t p = pos_;
        while (p + 1 < static_cast<int64_t>(data_.size())) {
            if ((data_[static_cast<size_t>(p)] & 0xFF) == 0xFF) {
                int32_t m = data_[static_cast<size_t>(p + 1)] & 0xFF;
                if (m != 0 && !(m >= 0xD0 && m <= 0xD7) && m != 0xFF) return p;
            }
            p++;
        }
        return static_cast<int64_t>(data_.size());
    }

private:
    void fillByte() {
        int32_t b = 0;
        if (!markerHit_ && pos_ < static_cast<int64_t>(data_.size())) {
            b = data_[static_cast<size_t>(pos_)] & 0xFF;
            if (b == 0xFF) {
                int32_t next = pos_ + 1 < static_cast<int64_t>(data_.size()) ? data_[static_cast<size_t>(pos_ + 1)] & 0xFF : 0;
                if (next == 0) {
                    pos_ += 2;
                } else {
                    markerHit_ = true;  // marker: feed zero bits from here on
                    b = 0;
                }
            } else {
                pos_++;
            }
        }
        buffer_ = ((buffer_ << 8) | b) & 0xFFFFFF;
        count_ += 8;
    }

    void fill() { fillByte(); }

    const std::vector<uint8_t>& data_;
    int64_t pos_;
    int32_t buffer_ = 0;
    int32_t count_ = 0;
    bool markerHit_ = false;
};

// [한글] SOF 정보: 크기, 정밀도, 성분들, 최대 표본화 비율, MCU 수, 프로그레시브 여부.
struct Frame {
    bool progressive = false;
    int32_t width = 0;
    int32_t height = 0;
    int32_t hMax = 1;
    int32_t vMax = 1;
    int32_t mcusPerLine = 0;
    int32_t mcusPerColumn = 0;
    std::vector<Component> components;
};

// [한글] 8x8 역DCT (코사인 표로 행→열 두 번 변환) 후 +128 하고 0~255 로 잘라 out 에 쓴다. AC 가 모두 0이면 DC 값 하나로 채운다 (같은 결과, 빠름).
void idctBlock(const int32_t* in, const int32_t* q, uint8_t* out, int32_t stride) {
    // 스레드 안전: 정적 지역 변수 초기화는 C++11부터 한 번만, 동시에 안전하게 실행된다.
    struct CosTable {
        double v[8][8];
        CosTable() {
            for (int32_t x = 0; x < 8; x++) {
                for (int32_t u = 0; u < 8; u++) {
                    double cu = u == 0 ? std::sqrt(0.5) : 1.0;
                    v[x][u] = cu * std::cos((2 * x + 1) * u * 3.14159265358979323846 / 16);
                }
            }
        }
    };
    static const CosTable table;
    const auto& cosTable = table.v;
    double tmp[64];
    double deq[64];
    bool acZero = true;
    for (int32_t i = 0; i < 64; i++) {
        deq[i] = static_cast<double>(in[i]) * q[i];
        if (i > 0 && in[i] != 0) acZero = false;
    }
    if (acZero) {
        // DC only (most blocks of smooth areas): every sample is the same. The sum below
        // would add only exact zeros, so this gives the identical value.
        double s = cosTable[0][0] * (cosTable[0][0] * deq[0] / 2);
        double v = s / 2 + 128;
        int32_t p = v < 0 ? 0 : static_cast<int32_t>(v + 0.5);
        uint8_t px = static_cast<uint8_t>(p > 255 ? 255 : p);
        for (int32_t y = 0; y < 8; y++) {
            for (int32_t x = 0; x < 8; x++) out[static_cast<size_t>(y) * stride + x] = px;
        }
        return;
    }
    for (int32_t y = 0; y < 8; y++) {      // rows: transform along u
        bool rowZero = true;
        for (int32_t u = 0; u < 8; u++) rowZero = rowZero && in[y * 8 + u] == 0;
        if (rowZero) {
            for (int32_t x = 0; x < 8; x++) tmp[y * 8 + x] = 0;
            continue;
        }
        for (int32_t x = 0; x < 8; x++) {
            double s = 0;
            for (int32_t u = 0; u < 8; u++) s += cosTable[x][u] * deq[y * 8 + u];
            tmp[y * 8 + x] = s / 2;
        }
    }
    for (int32_t x = 0; x < 8; x++) {      // columns: transform along v
        for (int32_t y = 0; y < 8; y++) {
            double s = 0;
            for (int32_t v = 0; v < 8; v++) s += cosTable[y][v] * tmp[v * 8 + x];
            // Same as lround() for every value that survives the clamp, without the call.
            double v = s / 2 + 128;
            int32_t p = v < 0 ? 0 : static_cast<int32_t>(v + 0.5);
            out[static_cast<size_t>(y) * stride + x] = static_cast<uint8_t>(p < 0 ? 0 : (p > 255 ? 255 : p));
        }
    }
}

// [한글] 스캔 하나를 푼다. 기준선은 블록을 풀자마자 역DCT 하고, 프로그레시브는 계수를 모아 두었다가
// 모든 스캔이 끝난 뒤 역DCT 한다. DC 첫 스캔/세분 스캔, AC 첫 스캔/세분 스캔(EOB 연속 eobrun)을 각각 처리한다.
class ScanDecoder {
public:
    ScanDecoder(Frame& frame, Huffman* dc, Huffman* ac, const std::vector<std::vector<int32_t>>& qt)
        : f_(frame), dc_(dc), ac_(ac), qt_(qt) {}

    int32_t eobrun = 0;

    void decodeBlock(BitReader& r, Component& c, int32_t blockRow, int32_t blockCol, int32_t ss, int32_t se,
                     int32_t ah, int32_t al) {
        if (blockRow >= c.blocksPerColumn || blockCol >= c.blocksPerLine) return;
        if (!f_.progressive) {
            // Sequential: decode into a scratch block and transform it straight away.
            for (int32_t i = 0; i < 64; i++) block_[i] = 0;
            int32_t* z = block_;
            int32_t t = r.decode(dc_[c.dcTable]);
            int32_t diff = t == 0 ? 0 : r.receiveExtend(t);
            c.pred += diff;
            z[0] = c.pred;
            int32_t k = 1;
            while (k < 64) {
                int32_t rs = r.decode(ac_[c.acTable]);
                int32_t s = rs & 15, run = rs >> 4;
                if (s == 0) {
                    if (run < 15) break;
                    k += 16;
                    continue;
                }
                k += run;
                if (k > 63) break;
                z[ZIGZAG[k]] = r.receiveExtend(s);
                k++;
            }
            int32_t stride = c.blocksPerLine * 8;
            idctBlock(block_, qt_[static_cast<size_t>(c.tq)].data(),
                      &c.pixels[static_cast<size_t>(blockRow) * 8 * stride + static_cast<size_t>(blockCol) * 8], stride);
            return;
        }
        size_t base = (static_cast<size_t>(blockRow) * c.blocksPerLine + blockCol) * 64;
        int32_t* z = &c.coefs[base];
        if (ss == 0) {  // DC scans
            if (ah == 0) {
                int32_t t = r.decode(dc_[c.dcTable]);
                int32_t diff = t == 0 ? 0 : r.receiveExtend(t);
                c.pred += diff;
                z[0] = c.pred * (1 << al);
            } else if (r.bit() != 0) {
                z[0] |= 1 << al;
            }
            return;
        }
        if (ah == 0) {  // AC first
            if (eobrun > 0) {
                eobrun--;
                return;
            }
            int32_t k = ss;
            while (k <= se) {
                int32_t rs = r.decode(ac_[c.acTable]);
                int32_t s = rs & 15, run = rs >> 4;
                if (s == 0) {
                    if (run < 15) {
                        eobrun = (1 << run) - 1;
                        if (run > 0) eobrun += r.bits(run);
                        break;
                    }
                    k += 16;
                    continue;
                }
                k += run;
                if (k > 63) break;
                z[ZIGZAG[k]] = r.receiveExtend(s) * (1 << al);
                k++;
            }
            return;
        }
        // AC refinement (T.81 G.1.2.3).
        int32_t p1 = 1 << al;
        int32_t m1 = -1 * (1 << al);
        int32_t k = ss;
        if (eobrun <= 0) {
            for (; k <= se;) {
                int32_t rs = r.decode(ac_[c.acTable]);
                int32_t s = rs & 15, run = rs >> 4;
                int32_t value = 0;
                if (s == 0) {
                    if (run < 15) {
                        eobrun = (1 << run);
                        if (run > 0) eobrun += r.bits(run);
                        break;
                    }
                } else {
                    value = r.bit() != 0 ? p1 : m1;
                }
                while (k <= se) {
                    int32_t idx = ZIGZAG[k];
                    if (z[idx] != 0) {
                        if (r.bit() != 0 && (z[idx] & p1) == 0) z[idx] += z[idx] >= 0 ? p1 : m1;
                    } else {
                        if (run == 0) {
                            if (value != 0) z[idx] = value;
                            k++;
                            break;
                        }
                        run--;
                    }
                    k++;
                }
            }
        }
        if (eobrun > 0) {
            for (; k <= se; k++) {
                int32_t idx = ZIGZAG[k];
                if (z[idx] != 0 && r.bit() != 0 && (z[idx] & p1) == 0) z[idx] += z[idx] >= 0 ? p1 : m1;
            }
            eobrun--;
        }
    }

private:
    Frame& f_;
    Huffman* dc_;
    Huffman* ac_;
    const std::vector<std::vector<int32_t>>& qt_;
    int32_t block_[64] = {};
};

// Sample of a component at full-resolution pixel (x, y). Subsampled planes are
// interpolated linearly between sample centres (like libjpeg's "fancy" upsampling).
// [한글] 0~255 로 반올림해 자른다.
int32_t clamp255(double v) {
    // Same as lround() then clamping, without the library call.
    if (v < 0) return 0;
    int32_t i = static_cast<int32_t>(v + 0.5);
    return i > 255 ? 255 : i;
}

/// Where one output column or row reads a subsampled component: the two neighbouring
/// samples and the weight of the second, worked out once per line instead of per pixel.
// [한글] 성분 표본을 출력 화소 위치로 늘릴 때의 이웃 두 표본과 보간 비율 (가운데 맞춤 선형 보간).
struct SamplePos {
    int32_t i0;
    int32_t i1;
    double f;
};

// [한글] 출력 크기 outSize 에 대한 성분 표본 위치표 (표본화 비율이 낮은 성분을 늘림).
std::vector<SamplePos> samplePositions(int32_t outSize, int32_t factor, int32_t maxFactor, int32_t compSize) {
    std::vector<SamplePos> pos(static_cast<size_t>(outSize));
    for (int32_t x = 0; x < outSize; x++) {
        double s = (x + 0.5) * factor / maxFactor - 0.5;
        if (s < 0) s = 0;
        int32_t i0 = static_cast<int32_t>(s);
        pos[static_cast<size_t>(x)] = {i0, i0 + 1 < compSize ? i0 + 1 : i0, s - i0};
    }
    return pos;
}

/// One output row of component c, bilinear between the nearest samples.
// [한글] 성분 한 행을 출력 폭으로 늘려 담는다 (최대 비율 성분은 그대로 복사).
void sampleRow(const Frame& f, const Component& c, const std::vector<SamplePos>& xs, const SamplePos& ys, int32_t y,
               int32_t* row) {
    int32_t stride = c.blocksPerLine * 8;
    if (c.h == f.hMax && c.v == f.vMax) {
        const uint8_t* src = &c.pixels[static_cast<size_t>(y) * stride];
        for (int32_t x = 0; x < f.width; x++) row[x] = src[x];
        return;
    }
    const uint8_t* r0 = &c.pixels[static_cast<size_t>(ys.i0) * stride];
    const uint8_t* r1 = &c.pixels[static_cast<size_t>(ys.i1) * stride];
    double fy = ys.f;
    for (int32_t x = 0; x < f.width; x++) {
        const SamplePos& p = xs[static_cast<size_t>(x)];
        double fx = p.f;
        double a = r0[p.i0], b = r0[p.i1], d = r1[p.i0], e = r1[p.i1];
        double v = (a * (1 - fx) + b * fx) * (1 - fy) + (d * (1 - fx) + e * fx) * fy;
        row[x] = static_cast<int32_t>(v + 0.5);
    }
}

} // namespace

// [한글] SOI(FFD8) 다음 마커 시작(FF)으로 판별.
bool JpegDecoder::isJpeg(const std::vector<uint8_t>& d) {
    return d.size() >= 3 && (d[0] & 0xFF) == 0xFF && (d[1] & 0xFF) == 0xD8 && (d[2] & 0xFF) == 0xFF;
}

// [한글] 이 JPEG 를 PDF 에 그대로(DCTDecode) 넣어도 색이 같게 보이면 그 색 공간(/DeviceGray, /DeviceRGB), 아니면 빈 문자열.
// 8비트 1·3성분이고, 우리 디코더와 PDF 리더가 YCbCr 변환을 같게 판단할 때만 그대로 넣는다.
std::string JpegDecoder::pdfColorSpace(const std::vector<uint8_t>& data) {
    if (!isJpeg(data)) return std::string();
    int64_t size = static_cast<int64_t>(data.size());
    int64_t p = 2;
    bool jfif = false;
    int32_t adobeTransform = -1;
    int32_t precision = 0;
    int32_t components = 0;
    bool rgbIds = false;
    while (p + 4 <= size) {
        if ((data[static_cast<size_t>(p)] & 0xFF) != 0xFF) return std::string();
        int32_t marker = data[static_cast<size_t>(p + 1)] & 0xFF;
        if (marker == 0xFF) {
            p++;
            continue;
        }
        p += 2;
        if (marker == 0xDA || marker == 0xD9) break;  // SOS: the header part is over
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
        int32_t len = ByteReader::u16beAt(data, p);
        int64_t seg = p + 2;
        if (len < 2 || p + len > size) return std::string();
        if (marker == 0xE0 && len >= 7 && data[static_cast<size_t>(seg)] == 'J' &&
            data[static_cast<size_t>(seg + 1)] == 'F') {
            jfif = true;
        } else if (marker == 0xEE && len >= 14 && data[static_cast<size_t>(seg)] == 'A' &&
                   data[static_cast<size_t>(seg + 1)] == 'd') {
            adobeTransform = ByteReader::u8At(data, seg + 11);
        } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
            if (len < 8) return std::string();
            precision = ByteReader::u8At(data, seg);
            components = ByteReader::u8At(data, seg + 5);
            if (components == 3 && len >= 8 + 9) {
                rgbIds = ByteReader::u8At(data, seg + 6) == 'R' && ByteReader::u8At(data, seg + 9) == 'G' &&
                         ByteReader::u8At(data, seg + 12) == 'B';
            }
        } else if (marker >= 0xC3 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            return std::string();  // lossless or arithmetic coding
        }
        p += len;
    }
    if (precision != 8) return std::string();
    if (components == 1) return "/DeviceGray";
    if (components != 3) return std::string();
    // decode() converts YCbCr when JFIF says so, else by the Adobe flag, else unless the
    // component ids spell RGB. A PDF reader follows the Adobe flag and otherwise converts.
    bool ours = jfif ? true : adobeTransform >= 0 ? adobeTransform != 0 : !rgbIds;
    bool reader = adobeTransform >= 0 ? adobeTransform != 0 : true;
    return ours == reader ? "/DeviceRGB" : std::string();
}

// [한글] JPEG 를 ARGB 비트맵으로 푼다. 마커를 차례로 읽고(DQT, DHT, SOF, SOS, DRI, APP0 JFIF, APP14 Adobe),
// 스캔마다 MCU 를 풀어 성분 화소를 만든 뒤, 색 공간을 libjpeg 와 같은 규칙(JFIF → YCbCr, 그다음 Adobe 표시, 그다음 성분 ID 'RGB')으로 정해 RGB 로 바꾼다.
// 데이터가 중간에 끝나도 풀린 데까지 그림을 돌려준다. 머리가 틀리거나 크기가 상한을 넘으면 CorruptFile/Unsupported.
std::unique_ptr<raster::Bitmap> JpegDecoder::decode(const std::vector<uint8_t>& data) {
    if (!isJpeg(data)) throw HwpException(ErrorCode::UnsupportedFormat, "Not a JPEG image");
    Frame frame;
    bool haveFrame = false;
    std::vector<std::vector<int32_t>> qt(4, std::vector<int32_t>(64, 1));
    Huffman dc[4];
    Huffman ac[4];
    int32_t restartInterval = 0;
    int32_t adobeTransform = -1;
    bool jfif = false;
    int64_t p = 2;
    int64_t size = static_cast<int64_t>(data.size());

    while (p + 4 <= size) {
        if ((data[static_cast<size_t>(p)] & 0xFF) != 0xFF) {
            p++;
            continue;
        }
        int32_t marker = data[static_cast<size_t>(p + 1)] & 0xFF;
        if (marker == 0xFF) {
            p++;
            continue;
        }
        p += 2;
        if (marker == 0xD9) break;                         // EOI
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
        int32_t len = ByteReader::u16beAt(data, p);
        int64_t seg = p + 2;
        int64_t end = p + len;
        if (len < 2 || end > size) throw corrupt("segment runs past the end");

        if (marker == 0xDB) {                               // DQT
            int64_t q = seg;
            while (q < end) {
                int32_t pq = ByteReader::u8At(data, q) >> 4;
                int32_t tq = ByteReader::u8At(data, q) & 15;
                q++;
                if (tq > 3) throw corrupt("bad quantization table id");
                for (int32_t i = 0; i < 64; i++) {
                    int32_t v = pq == 0 ? ByteReader::u8At(data, q + i) : ByteReader::u16beAt(data, q + 2LL * i);
                    qt[static_cast<size_t>(tq)][static_cast<size_t>(ZIGZAG[i])] = v;
                }
                q += pq == 0 ? 64 : 128;
            }
        } else if (marker == 0xC4) {                        // DHT
            int64_t q = seg;
            while (q < end) {
                int32_t tc = ByteReader::u8At(data, q) >> 4;
                int32_t th = ByteReader::u8At(data, q) & 15;
                q++;
                int32_t counts[16];
                int32_t total = 0;
                for (int32_t i = 0; i < 16; i++) {
                    counts[i] = ByteReader::u8At(data, q + i);
                    total += counts[i];
                }
                q += 16;
                if (th > 3 || total > 256) throw corrupt("bad Huffman table");
                std::vector<int32_t> symbols(static_cast<size_t>(total));
                for (int32_t i = 0; i < total; i++) symbols[static_cast<size_t>(i)] = ByteReader::u8At(data, q + i);
                q += total;
                (tc == 0 ? dc[th] : ac[th]).build(counts, symbols);
            }
        } else if (marker == 0xDD) {                        // DRI
            restartInterval = ByteReader::u16beAt(data, seg);
        } else if (marker == 0xE0) {                        // APP0 JFIF
            if (len >= 7 && data[static_cast<size_t>(seg)] == 'J' && data[static_cast<size_t>(seg + 1)] == 'F') jfif = true;
        } else if (marker == 0xEE) {                        // APP14 Adobe
            if (len >= 14 && data[static_cast<size_t>(seg)] == 'A' && data[static_cast<size_t>(seg + 1)] == 'd') {
                adobeTransform = ByteReader::u8At(data, seg + 11);
            }
        } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {  // SOF
            if (ByteReader::u8At(data, seg) != 8) throw HwpException(ErrorCode::Unsupported, "JPEG: only 8-bit samples are supported");
            frame.progressive = marker == 0xC2;
            frame.height = ByteReader::u16beAt(data, seg + 1);
            frame.width = ByteReader::u16beAt(data, seg + 3);
            int32_t n = ByteReader::u8At(data, seg + 5);
            if (frame.width <= 0 || frame.height <= 0 || n <= 0 || n > 4) throw corrupt("bad frame header");
            if (static_cast<int64_t>(frame.width) * frame.height > raster::Bitmap::MAX_PIXELS) {
                throw HwpException(ErrorCode::Unsupported, "JPEG image size is out of range");
            }
            frame.components.clear();
            for (int32_t i = 0; i < n; i++) {
                Component c;
                c.id = ByteReader::u8At(data, seg + 6 + 3LL * i);
                int32_t hv = ByteReader::u8At(data, seg + 7 + 3LL * i);
                c.h = hv >> 4;
                c.v = hv & 15;
                c.tq = ByteReader::u8At(data, seg + 8 + 3LL * i) & 3;
                if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) throw corrupt("bad sampling factors");
                frame.hMax = std::max(frame.hMax, c.h);
                frame.vMax = std::max(frame.vMax, c.v);
                frame.components.push_back(c);
            }
            frame.mcusPerLine = (frame.width + 8 * frame.hMax - 1) / (8 * frame.hMax);
            frame.mcusPerColumn = (frame.height + 8 * frame.vMax - 1) / (8 * frame.vMax);
            int64_t totalCoefs = 0;
            for (Component& c : frame.components) {
                int32_t cw = (frame.width * c.h + frame.hMax - 1) / frame.hMax;
                int32_t ch = (frame.height * c.v + frame.vMax - 1) / frame.vMax;
                c.usedBlocksPerLine = (cw + 7) / 8;
                c.usedBlocksPerColumn = (ch + 7) / 8;
                c.blocksPerLine = frame.mcusPerLine * c.h;
                c.blocksPerColumn = frame.mcusPerColumn * c.v;
                totalCoefs += static_cast<int64_t>(c.blocksPerLine) * c.blocksPerColumn * 64;
            }
            // Progressive images keep every coefficient until the last scan; sequential
            // images are transformed block by block straight into the sample planes.
            if (totalCoefs > (frame.progressive ? MAX_COEFFICIENTS : 4 * MAX_COEFFICIENTS)) {
                throw HwpException(ErrorCode::Unsupported, "JPEG image is too large");
            }
            for (Component& c : frame.components) {
                size_t count = static_cast<size_t>(c.blocksPerLine) * c.blocksPerColumn * 64;
                if (frame.progressive) c.coefs.assign(count, 0);
                c.pixels.assign(count, 0);
            }
            haveFrame = true;
        } else if (marker >= 0xC3 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            throw HwpException(ErrorCode::Unsupported, "JPEG: lossless and arithmetic coding are not supported");
        } else if (marker == 0xDA) {                        // SOS
            if (!haveFrame) throw corrupt("scan before frame header");
            int32_t ns = ByteReader::u8At(data, seg);
            std::vector<Component*> comps;
            for (int32_t i = 0; i < ns; i++) {
                int32_t cid = ByteReader::u8At(data, seg + 1 + 2LL * i);
                int32_t tables = ByteReader::u8At(data, seg + 2 + 2LL * i);
                Component* found = nullptr;
                for (Component& c : frame.components) {
                    if (c.id == cid) found = &c;
                }
                if (found == nullptr) throw corrupt("scan names an unknown component");
                found->dcTable = (tables >> 4) & 3;
                found->acTable = tables & 3;
                comps.push_back(found);
            }
            int64_t q = seg + 1 + 2LL * ns;
            int32_t ss = ByteReader::u8At(data, q);
            int32_t se = ByteReader::u8At(data, q + 1);
            int32_t ah = ByteReader::u8At(data, q + 2) >> 4;
            int32_t al = ByteReader::u8At(data, q + 2) & 15;
            if (!frame.progressive) { ss = 0; se = 63; ah = 0; al = 0; }
            if (ss > 63 || se > 63 || ss > se) throw corrupt("bad spectral selection");

            BitReader r(data, end);
            ScanDecoder dec(frame, dc, ac, qt);
            for (Component* c : comps) c->pred = 0;
            int32_t restartCount = 0;
            try {
                if (comps.size() == 1) {
                    Component& c = *comps[0];
                    for (int32_t by = 0; by < c.usedBlocksPerColumn; by++) {
                        for (int32_t bx = 0; bx < c.usedBlocksPerLine; bx++) {
                            if (restartInterval > 0 && restartCount == restartInterval) {
                                r.restart();
                                restartCount = 0;
                                c.pred = 0;
                                dec.eobrun = 0;
                            }
                            dec.decodeBlock(r, c, by, bx, ss, se, ah, al);
                            restartCount++;
                        }
                    }
                } else {
                    for (int32_t my = 0; my < frame.mcusPerColumn; my++) {
                        for (int32_t mx = 0; mx < frame.mcusPerLine; mx++) {
                            if (restartInterval > 0 && restartCount == restartInterval) {
                                r.restart();
                                restartCount = 0;
                                for (Component* c : comps) c->pred = 0;
                                dec.eobrun = 0;
                            }
                            for (Component* c : comps) {
                                for (int32_t v = 0; v < c->v; v++) {
                                    for (int32_t h = 0; h < c->h; h++) {
                                        dec.decodeBlock(r, *c, my * c->v + v, mx * c->h + h, ss, se, ah, al);
                                    }
                                }
                            }
                            restartCount++;
                        }
                    }
                }
            } catch (const HwpException&) {
                // Damaged entropy data: keep what was decoded so far.
            }
            p = r.endOfScan();
            continue;
        }
        p = end;
    }
    if (!haveFrame) throw corrupt("no frame header");

    // Progressive: inverse DCT of the accumulated coefficients.
    for (Component& c : frame.components) {
        if (!frame.progressive) break;
        int32_t stride = c.blocksPerLine * 8;
        const std::vector<int32_t>& q = qt[static_cast<size_t>(c.tq)];
        for (int32_t by = 0; by < c.blocksPerColumn; by++) {
            for (int32_t bx = 0; bx < c.blocksPerLine; bx++) {
                size_t base = (static_cast<size_t>(by) * c.blocksPerLine + bx) * 64;
                idctBlock(&c.coefs[base], q.data(), &c.pixels[static_cast<size_t>(by) * 8 * stride + static_cast<size_t>(bx) * 8], stride);
            }
        }
        c.coefs.clear();
        c.coefs.shrink_to_fit();
    }

    std::unique_ptr<raster::Bitmap> out(new raster::Bitmap(frame.width, frame.height, 0));
    size_t n = frame.components.size();
    // Colour space as libjpeg decides it: JFIF means YCbCr, then the Adobe flag,
    // then component ids 'R','G','B' mean RGB.
    bool transformYcc = false;
    if (n == 3) {
        if (jfif) transformYcc = true;
        else if (adobeTransform >= 0) transformYcc = adobeTransform != 0;
        else transformYcc = !(frame.components[0].id == 'R' && frame.components[1].id == 'G' && frame.components[2].id == 'B');
    } else if (n == 4) {
        transformYcc = adobeTransform == 2;
    }
    // Sampling positions of each component, worked out once.
    std::vector<std::vector<SamplePos>> colPos(n), rowPos(n);
    for (size_t i = 0; i < n; i++) {
        const Component& c = frame.components[i];
        int32_t cw = (frame.width * c.h + frame.hMax - 1) / frame.hMax;
        int32_t ch = (frame.height * c.v + frame.vMax - 1) / frame.vMax;
        colPos[i] = samplePositions(frame.width, c.h, frame.hMax, cw);
        rowPos[i] = samplePositions(frame.height, c.v, frame.vMax, ch);
    }
    std::vector<std::vector<int32_t>> rows(n, std::vector<int32_t>(static_cast<size_t>(frame.width)));
    std::vector<int32_t>& pixels = out->pixels();
    for (int32_t y = 0; y < frame.height; y++) {
        for (size_t i = 0; i < n; i++) {
            sampleRow(frame, frame.components[i], colPos[i], rowPos[i][static_cast<size_t>(y)], y, rows[i].data());
        }
        int32_t* dst = &pixels[static_cast<size_t>(y) * frame.width];
        for (int32_t x = 0; x < frame.width; x++) {
            int32_t s[4] = {0, 0, 0, 0};
            for (size_t i = 0; i < n; i++) s[i] = rows[i][static_cast<size_t>(x)];
            int32_t r, g, b;
            if (n == 1 || n == 2) {
                r = g = b = s[0];
            } else {
                if (transformYcc) {
                    double yy = s[0], cb = s[1] - 128.0, cr = s[2] - 128.0;
                    r = clamp255(yy + 1.402 * cr);
                    g = clamp255(yy - 0.344136 * cb - 0.714136 * cr);
                    b = clamp255(yy + 1.772 * cb);
                } else {
                    r = s[0];
                    g = s[1];
                    b = s[2];
                }
                if (n == 4) {
                    // Adobe (Photoshop) CMYK is stored inverted. YCCK decodes to 255 - stored value.
                    int32_t k = s[3];
                    if (transformYcc) {
                        r = (255 - r) * k / 255;
                        g = (255 - g) * k / 255;
                        b = (255 - b) * k / 255;
                    } else if (adobeTransform >= 0) {
                        r = r * k / 255;
                        g = g * k / 255;
                        b = b * k / 255;
                    } else {
                        r = (255 - r) * (255 - k) / 255;
                        g = (255 - g) * (255 - k) / 255;
                        b = (255 - b) * (255 - k) / 255;
                    }
                }
            }
            dst[x] = raster::Bitmap::argb(255, r, g, b);
        }
    }
    return out;
}

} // namespace codec
} // namespace hwpimg
