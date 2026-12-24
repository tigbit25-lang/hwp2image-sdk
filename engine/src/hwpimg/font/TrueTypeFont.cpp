// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/TrueTypeFont.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"

#include <algorithm>

namespace hwpimg {
namespace font {

using io::ByteReader;

namespace {

// [한글] TrueType 글꼴 읽기 (글리프 외곽선이 있는 TTF/TTC 만; CFF 외곽선 .otf 는 지원하지 않음).
const int64_t TAG_TTCF = 0x74746366LL;  // 'ttcf'
const int64_t TAG_TRUE = 0x74727565LL;  // 'true'
const int64_t TAG_OTTO = 0x4F54544FLL;  // 'OTTO'
const int64_t SFNT_V1 = 0x00010000LL;
const int32_t MAX_COMPOSITE_DEPTH = 8;

// [한글] 4글자 태그를 빅엔디언 정수로.
int64_t tagValue(const char* tag) {
    return (static_cast<int64_t>(tag[0]) << 24) | (tag[1] << 16) | (tag[2] << 8) | tag[3];
}

// [한글] 글꼴 파일에서 faceIndex 번째 글꼴의 시작 위치. TTC 는 머리의 위치표에서 찾는다. 범위 밖이면 InvalidArgument.
int64_t faceOffset(const std::vector<uint8_t>& data, int32_t faceIndex) {
    if (data.size() < 12) throw HwpException(ErrorCode::UnsupportedFormat, "Not a font file");
    int64_t tag = ByteReader::u32beAt(data, 0);
    if (tag == TAG_TTCF) {
        int64_t count = ByteReader::u32beAt(data, 8);
        if (faceIndex < 0 || faceIndex >= count) {
            throw HwpException(ErrorCode::InvalidArgument, "Font face index out of range");
        }
        return ByteReader::u32beAt(data, 12 + 4LL * faceIndex);
    }
    if (faceIndex != 0) throw HwpException(ErrorCode::InvalidArgument, "Font face index out of range");
    return 0;
}

// [한글] F2Dot14 고정소수점(복합 글리프 크기) 값을 실수로.
double f2dot14(int32_t v) {
    return v / 16384.0;
}

// [한글] 이름 목록에 같은 이름이 이미 있는지.
bool containsName(const std::vector<std::u16string>& list, const std::u16string& s) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

} // namespace

// [한글] 파일에 든 글꼴 수 (TTC 는 머리 값, 단일 글꼴은 1, 글꼴이 아니면 0).
int32_t TrueTypeFont::faceCount(const std::vector<uint8_t>& data) {
    if (data.size() < 12) return 0;
    int64_t tag = ByteReader::u32beAt(data, 0);
    if (tag == TAG_TTCF) {
        int64_t count = ByteReader::u32beAt(data, 8);
        if (count <= 0 || count > 256 || 12 + 4 * count > static_cast<int64_t>(data.size())) return 0;
        return static_cast<int32_t>(count);
    }
    if (tag == SFNT_V1 || tag == TAG_TRUE) return 1;
    return 0;
}

// [한글] 테이블 목록에서 tag 테이블의 위치와 길이. 없으면 -1, 범위를 벗어나면 CorruptFile.
int64_t TrueTypeFont::findTable(int64_t fontOffset, const char* tag, int64_t& length) const {
    const std::vector<uint8_t>& d = *data_;
    int32_t numTables = ByteReader::u16beAt(d, fontOffset + 4);
    int64_t want = tagValue(tag);
    for (int32_t i = 0; i < numTables; i++) {
        int64_t rec = fontOffset + 12 + 16LL * i;
        if (ByteReader::u32beAt(d, rec) == want) {
            int64_t offset = ByteReader::u32beAt(d, rec + 8);
            length = ByteReader::u32beAt(d, rec + 12);
            if (offset + length > static_cast<int64_t>(d.size())) {
                throw HwpException(ErrorCode::CorruptFile, std::string("Font table out of bounds: ") + tag);
            }
            return offset;
        }
    }
    length = 0;
    return -1;
}

// [한글] 글꼴을 읽는다: head(단위, loca 형식), maxp(글리프 수), hhea/hmtx(폭), name(이름), OS/2(굵기),
// glyf/loca(외곽선), cmap(유니코드 → 글리프). 필요한 테이블이 없거나 깨졌으면 CorruptFile/Unsupported.
std::shared_ptr<TrueTypeFont> TrueTypeFont::load(const std::shared_ptr<const std::vector<uint8_t>>& data,
                                                 int32_t faceIndex) {
    if (!data) throw HwpException(ErrorCode::InvalidArgument, "Font data is null");
    const std::vector<uint8_t>& d = *data;
    int64_t base = faceOffset(d, faceIndex);
    int64_t version = ByteReader::u32beAt(d, base);
    if (version == TAG_OTTO) {
        throw HwpException(ErrorCode::Unsupported, "Fonts with CFF outlines (.otf) are not supported");
    }
    if (version != SFNT_V1 && version != TAG_TRUE) {
        throw HwpException(ErrorCode::UnsupportedFormat, "Not a TrueType font");
    }

    std::shared_ptr<TrueTypeFont> font(new TrueTypeFont());
    font->data_ = data;
    font->base_ = base;
    int64_t len = 0;

    int64_t head = font->findTable(base, "head", len);
    if (head < 0 || len < 54) throw HwpException(ErrorCode::CorruptFile, "Font has no head table");
    font->unitsPerEm_ = ByteReader::u16beAt(d, head + 18);
    if (font->unitsPerEm_ < 16 || font->unitsPerEm_ > 16384) font->unitsPerEm_ = 1000;
    int32_t macStyle = ByteReader::u16beAt(d, head + 44);
    font->bold_ = (macStyle & 1) != 0;
    font->italic_ = (macStyle & 2) != 0;
    font->locaFormat_ = ByteReader::i16beAt(d, head + 50);

    int64_t maxp = font->findTable(base, "maxp", len);
    if (maxp < 0 || len < 6) throw HwpException(ErrorCode::CorruptFile, "Font has no maxp table");
    font->numGlyphs_ = ByteReader::u16beAt(d, maxp + 4);

    int64_t hhea = font->findTable(base, "hhea", len);
    if (hhea < 0 || len < 36) throw HwpException(ErrorCode::CorruptFile, "Font has no hhea table");
    font->ascender_ = ByteReader::i16beAt(d, hhea + 4);
    font->descender_ = ByteReader::i16beAt(d, hhea + 6);
    font->lineGap_ = ByteReader::i16beAt(d, hhea + 8);
    font->numHMetrics_ = ByteReader::u16beAt(d, hhea + 34);

    font->hmtx_ = font->findTable(base, "hmtx", len);
    if (font->hmtx_ < 0 || font->numHMetrics_ <= 0 || len < 4LL * font->numHMetrics_) {
        throw HwpException(ErrorCode::CorruptFile, "Font has no valid hmtx table");
    }

    int64_t os2 = font->findTable(base, "OS/2", len);
    if (os2 >= 0 && len >= 78) {
        font->weightClass_ = ByteReader::u16beAt(d, os2 + 4);
        font->fsType_ = ByteReader::u16beAt(d, os2 + 8);
        int32_t fsSelection = ByteReader::u16beAt(d, os2 + 62);
        if ((fsSelection & 1) != 0) font->italic_ = true;
        if ((fsSelection & 0x20) != 0) font->bold_ = true;
        if ((fsSelection & 0x80) != 0) {  // USE_TYPO_METRICS
            font->ascender_ = ByteReader::i16beAt(d, os2 + 68);
            font->descender_ = ByteReader::i16beAt(d, os2 + 70);
            font->lineGap_ = ByteReader::i16beAt(d, os2 + 72);
        }
    }
    if (font->weightClass_ >= 600) font->bold_ = true;

    font->loca_ = font->findTable(base, "loca", font->locaLength_);
    font->glyf_ = font->findTable(base, "glyf", font->glyfLength_);
    if (font->loca_ < 0 || font->glyf_ < 0) {
        throw HwpException(ErrorCode::Unsupported, "Font has no TrueType outlines");
    }

    int64_t name = font->findTable(base, "name", len);
    if (name >= 0) parseNames(d, name, len, font->familyNames_, font->fullNames_);

    int64_t cmap = font->findTable(base, "cmap", len);
    if (cmap < 0) throw HwpException(ErrorCode::CorruptFile, "Font has no cmap table");
    font->selectCmap(cmap, len);
    return font;
}

// [한글] name 테이블에서 글꼴 계열 이름들(영문·한글 등 여러 언어)을 모은다 (글꼴 이름으로 찾을 때 씀).
void TrueTypeFont::parseNames(const std::vector<uint8_t>& d, int64_t offset, int64_t length,
                              std::vector<std::u16string>& familyNames, std::vector<std::u16string>& fullNames) {
    int32_t count = ByteReader::u16beAt(d, offset + 2);
    int64_t strings = offset + ByteReader::u16beAt(d, offset + 4);
    for (int32_t i = 0; i < count; i++) {
        int64_t rec = offset + 6 + 12LL * i;
        if (rec + 12 > offset + length) break;
        int32_t platform = ByteReader::u16beAt(d, rec);
        int32_t encoding = ByteReader::u16beAt(d, rec + 2);
        int32_t nameId = ByteReader::u16beAt(d, rec + 6);
        int32_t len = ByteReader::u16beAt(d, rec + 8);
        int64_t start = strings + ByteReader::u16beAt(d, rec + 10);
        if (nameId != 1 && nameId != 4 && nameId != 16) continue;
        if (start + len > static_cast<int64_t>(d.size())) continue;
        std::u16string s;
        if (platform == 0 || platform == 3) {
            for (int32_t k = 0; k + 1 < len; k += 2) {
                s.push_back(static_cast<char16_t>(ByteReader::u16beAt(d, start + k)));
            }
        } else if (platform == 1 && encoding == 0) {
            for (int32_t k = 0; k < len; k++) {
                int32_t ch = ByteReader::u8At(d, start + k);
                s.push_back(static_cast<char16_t>(ch < 0x80 ? ch : '?'));
            }
        } else {
            continue;
        }
        if (s.empty()) continue;
        std::vector<std::u16string>& list = nameId == 4 ? fullNames : familyNames;
        if (!containsName(list, s)) list.push_back(s);
    }
}

// [한글] 유니코드 cmap 하위 테이블을 고른다. 우선순위: 형식 12(전체 유니코드) > 형식 4(BMP). 없으면 Unsupported.
void TrueTypeFont::selectCmap(int64_t offset, int64_t length) {
    const std::vector<uint8_t>& d = *data_;
    int32_t count = ByteReader::u16beAt(d, offset + 2);
    int32_t bestScore = 0;
    for (int32_t i = 0; i < count; i++) {
        int64_t rec = offset + 4 + 8LL * i;
        if (rec + 8 > offset + length) break;
        int32_t platform = ByteReader::u16beAt(d, rec);
        int32_t encoding = ByteReader::u16beAt(d, rec + 2);
        int64_t sub = offset + ByteReader::u32beAt(d, rec + 4);
        if (sub + 2 > offset + length) continue;
        int32_t format = ByteReader::u16beAt(d, sub);
        int32_t score = 0;
        if (format == 12 && (platform == 3 && encoding == 10)) score = 6;
        else if (format == 12 && platform == 0) score = 5;
        else if (format == 4 && platform == 3 && encoding == 1) score = 4;
        else if (format == 4 && platform == 0) score = 3;
        else if (format == 4 && platform == 3 && encoding == 0) score = 2;
        if (score > bestScore) {
            bestScore = score;
            cmap_ = sub;
            cmapFormat_ = format;
            symbolCmap_ = platform == 3 && encoding == 0;
        }
    }
    if (cmap_ < 0) throw HwpException(ErrorCode::Unsupported, "Font has no Unicode cmap");
}

// [한글] 코드포인트의 글리프 번호 (형식 4 는 구간 탐색, 형식 12 는 그룹 탐색). 없으면 0.
int32_t TrueTypeFont::glyphIndex(int32_t codePoint) const {
    if (cmap_ < 0 || codePoint < 0) return 0;
    const std::vector<uint8_t>& d = *data_;
    try {
        if (cmapFormat_ == 12) {
            int64_t groups = ByteReader::u32beAt(d, cmap_ + 12);
            int64_t lo = 0, hi = groups - 1;
            while (lo <= hi) {
                int64_t mid = (lo + hi) / 2;
                int64_t g = cmap_ + 16 + 12 * mid;
                int64_t start = ByteReader::u32beAt(d, g);
                int64_t end = ByteReader::u32beAt(d, g + 4);
                if (codePoint < start) hi = mid - 1;
                else if (codePoint > end) lo = mid + 1;
                else return static_cast<int32_t>(ByteReader::u32beAt(d, g + 8) + (codePoint - start));
            }
            return 0;
        }
        // Format 4: segment mapping to delta values (BMP only).
        int32_t cp = codePoint;
        if (symbolCmap_ && cp < 0x100) cp += 0xF000;
        if (cp > 0xFFFF) return 0;
        int32_t segCount = ByteReader::u16beAt(d, cmap_ + 6) / 2;
        int64_t ends = cmap_ + 14;
        int64_t starts = ends + 2LL * segCount + 2;
        int64_t deltas = starts + 2LL * segCount;
        int64_t ranges = deltas + 2LL * segCount;
        int32_t lo = 0, hi = segCount - 1;
        while (lo < hi) {
            int32_t mid = (lo + hi) / 2;
            if (ByteReader::u16beAt(d, ends + 2LL * mid) < cp) lo = mid + 1;
            else hi = mid;
        }
        int32_t seg = lo;
        int32_t end = ByteReader::u16beAt(d, ends + 2LL * seg);
        int32_t start = ByteReader::u16beAt(d, starts + 2LL * seg);
        if (cp > end || cp < start) return 0;
        int32_t delta = ByteReader::u16beAt(d, deltas + 2LL * seg);
        int32_t rangeOffset = ByteReader::u16beAt(d, ranges + 2LL * seg);
        if (rangeOffset == 0) return (cp + delta) & 0xFFFF;
        int64_t addr = ranges + 2LL * seg + rangeOffset + 2LL * (cp - start);
        int32_t g = ByteReader::u16beAt(d, addr);
        return g == 0 ? 0 : (g + delta) & 0xFFFF;
    } catch (const HwpException&) {
        return 0;
    }
}

// [한글] 글리프의 진행 폭(글꼴 단위). hmtx 뒤쪽 글리프는 마지막 폭을 쓴다.
int32_t TrueTypeFont::advanceWidth(int32_t glyph) const {
    if (glyph < 0) glyph = 0;
    int32_t index = glyph < numHMetrics_ ? glyph : numHMetrics_ - 1;
    return ByteReader::u16beAt(*data_, hmtx_ + 4LL * index);
}

// [한글] loca 로 glyf 안 글리프 데이터의 시작/끝 위치를 구한다. 빈 글리프나 범위 밖이면 false.
bool TrueTypeFont::glyphRange(int32_t glyph, int64_t& start, int64_t& end) const {
    if (glyph < 0 || glyph >= numGlyphs_) return false;
    const std::vector<uint8_t>& d = *data_;
    if (locaFormat_ == 0) {
        if (2LL * glyph + 4 > locaLength_) return false;
        start = 2LL * ByteReader::u16beAt(d, loca_ + 2LL * glyph);
        end = 2LL * ByteReader::u16beAt(d, loca_ + 2LL * glyph + 2);
    } else {
        if (4LL * glyph + 8 > locaLength_) return false;
        start = ByteReader::u32beAt(d, loca_ + 4LL * glyph);
        end = ByteReader::u32beAt(d, loca_ + 4LL * glyph + 4);
    }
    if (end <= start || end > glyfLength_) return false;
    start += glyf_;
    end += glyf_;
    return true;
}

// [한글] 복합 글리프가 참조하는 부품 글리프 번호들 (글꼴 부분집합을 만들 때 씀).
void TrueTypeFont::components(int32_t glyph, std::vector<int32_t>& out) const {
    int64_t p = 0, end = 0;
    if (!glyphRange(glyph, p, end)) return;
    const std::vector<uint8_t>& data = *data_;
    if (ByteReader::i16beAt(data, p) >= 0) return;
    p += 10;
    int32_t flags = 0;
    do {
        if (p + 4 > end) return;
        flags = ByteReader::u16beAt(data, p);
        out.push_back(ByteReader::u16beAt(data, p + 2));
        p += 4 + ((flags & 0x0001) != 0 ? 4 : 2);
        if ((flags & 0x0008) != 0) p += 2;
        else if ((flags & 0x0040) != 0) p += 4;
        else if ((flags & 0x0080) != 0) p += 8;
    } while ((flags & 0x0020) != 0);
}

// [한글] 글리프 외곽선을 글꼴 단위 그대로 패스에 덧붙인다.
void TrueTypeFont::appendOutline(int32_t glyph, raster::Path& out) const {
    try {
        appendGlyph(glyph, 1, 0, 0, 1, 0, 0, 0, out);
    } catch (const HwpException&) {
        // A damaged glyph renders as whatever was read before the damage.
    }
}

// Appends `glyph` mapped by x' = a*x + c*y + e, y' = b*x + d*y + f.
// [한글] 글리프 외곽선을 변환 (a,b,c,d,e,f)을 적용해 패스에 덧붙인다. 단순 글리프는 2차 베지어 점들을 풀고
// (곡선 위가 아닌 점이 연속이면 중간점을 넣음), 복합 글리프는 부품마다 자기 변환을 곱해 재귀로 그린다 (깊이 8 제한).
void TrueTypeFont::appendGlyph(int32_t glyph, double a, double b, double c, double d, double e, double f,
                               int32_t depth, raster::Path& out) const {
    int64_t p = 0, end = 0;
    if (!glyphRange(glyph, p, end)) return;
    const std::vector<uint8_t>& data = *data_;
    int32_t numContours = ByteReader::i16beAt(data, p);
    p += 10;

    if (numContours < 0) {
        if (depth >= MAX_COMPOSITE_DEPTH) return;
        int32_t flags = 0;
        do {
            flags = ByteReader::u16beAt(data, p);
            int32_t component = ByteReader::u16beAt(data, p + 2);
            p += 4;
            double dx = 0, dy = 0;
            if ((flags & 0x0001) != 0) {  // ARG_1_AND_2_ARE_WORDS
                dx = ByteReader::i16beAt(data, p);
                dy = ByteReader::i16beAt(data, p + 2);
                p += 4;
            } else {
                int32_t b1 = ByteReader::u8At(data, p);
                int32_t b2 = ByteReader::u8At(data, p + 1);
                dx = b1 >= 0x80 ? b1 - 0x100 : b1;
                dy = b2 >= 0x80 ? b2 - 0x100 : b2;
                p += 2;
            }
            if ((flags & 0x0002) == 0) {  // point matching is not supported: no offset
                dx = 0;
                dy = 0;
            }
            double ma = 1, mb = 0, mc = 0, md = 1;
            if ((flags & 0x0008) != 0) {  // WE_HAVE_A_SCALE
                ma = md = f2dot14(ByteReader::i16beAt(data, p));
                p += 2;
            } else if ((flags & 0x0040) != 0) {  // WE_HAVE_AN_X_AND_Y_SCALE
                ma = f2dot14(ByteReader::i16beAt(data, p));
                md = f2dot14(ByteReader::i16beAt(data, p + 2));
                p += 4;
            } else if ((flags & 0x0080) != 0) {  // WE_HAVE_A_TWO_BY_TWO
                ma = f2dot14(ByteReader::i16beAt(data, p));
                mb = f2dot14(ByteReader::i16beAt(data, p + 2));
                mc = f2dot14(ByteReader::i16beAt(data, p + 4));
                md = f2dot14(ByteReader::i16beAt(data, p + 6));
                p += 8;
            }
            // Compose: child point -> (ma,mb,mc,md,dx,dy) -> parent transform.
            double na = a * ma + c * mb;
            double nb = b * ma + d * mb;
            double nc = a * mc + c * md;
            double nd = b * mc + d * md;
            double ne = a * dx + c * dy + e;
            double nf = b * dx + d * dy + f;
            appendGlyph(component, na, nb, nc, nd, ne, nf, depth + 1, out);
        } while ((flags & 0x0020) != 0);  // MORE_COMPONENTS
        return;
    }
    if (numContours == 0) return;

    std::vector<int32_t> endPts(static_cast<size_t>(numContours));
    for (int32_t i = 0; i < numContours; i++) {
        endPts[i] = ByteReader::u16beAt(data, p + 2LL * i);
    }
    p += 2LL * numContours;
    int32_t numPoints = endPts[numContours - 1] + 1;
    int32_t instructionLength = ByteReader::u16beAt(data, p);
    p += 2 + instructionLength;

    std::vector<int32_t> flags(static_cast<size_t>(numPoints));
    for (int32_t i = 0; i < numPoints;) {
        int32_t fl = ByteReader::u8At(data, p++);
        flags[i++] = fl;
        if ((fl & 0x08) != 0) {  // REPEAT_FLAG
            int32_t repeat = ByteReader::u8At(data, p++);
            for (int32_t r = 0; r < repeat && i < numPoints; r++) flags[i++] = fl;
        }
    }
    std::vector<double> xs(static_cast<size_t>(numPoints));
    std::vector<double> ys(static_cast<size_t>(numPoints));
    int32_t v = 0;
    for (int32_t i = 0; i < numPoints; i++) {
        int32_t fl = flags[i];
        if ((fl & 0x02) != 0) {
            int32_t dv = ByteReader::u8At(data, p++);
            v += (fl & 0x10) != 0 ? dv : -dv;
        } else if ((fl & 0x10) == 0) {
            v += ByteReader::i16beAt(data, p);
            p += 2;
        }
        xs[i] = v;
    }
    v = 0;
    for (int32_t i = 0; i < numPoints; i++) {
        int32_t fl = flags[i];
        if ((fl & 0x04) != 0) {
            int32_t dv = ByteReader::u8At(data, p++);
            v += (fl & 0x20) != 0 ? dv : -dv;
        } else if ((fl & 0x20) == 0) {
            v += ByteReader::i16beAt(data, p);
            p += 2;
        }
        ys[i] = v;
    }
    // Transform once.
    for (int32_t i = 0; i < numPoints; i++) {
        double x = xs[i], y = ys[i];
        xs[i] = a * x + c * y + e;
        ys[i] = b * x + d * y + f;
    }

    int32_t first = 0;
    for (int32_t ci = 0; ci < numContours; ci++) {
        int32_t last = endPts[ci];
        if (last < first || last >= numPoints) break;
        int32_t n = last - first + 1;
        if (n < 2) {
            first = last + 1;
            continue;
        }
        // Find a starting on-curve point (or synthesize one).
        double sx, sy;
        int32_t startIdx;  // index (relative) of the first point after the start
        bool firstOn = (flags[first] & 1) != 0;
        bool lastOn = (flags[last] & 1) != 0;
        if (firstOn) {
            sx = xs[first]; sy = ys[first]; startIdx = 1;
        } else if (lastOn) {
            sx = xs[last]; sy = ys[last]; startIdx = 0;
            n -= 1;  // the last point is consumed as the start
        } else {
            sx = (xs[first] + xs[last]) / 2; sy = (ys[first] + ys[last]) / 2; startIdx = 0;
        }
        out.moveTo(sx, sy);
        bool havePending = false;
        double cx = 0, cy = 0;
        int32_t count = firstOn ? n - 1 : n;
        for (int32_t k = 0; k < count; k++) {
            int32_t idx = first + ((startIdx + k) % (last - first + 1));
            double x = xs[idx], y = ys[idx];
            bool on = (flags[idx] & 1) != 0;
            if (on) {
                if (havePending) out.quadTo(cx, cy, x, y);
                else out.lineTo(x, y);
                havePending = false;
            } else {
                if (havePending) {
                    double mx = (cx + x) / 2, my = (cy + y) / 2;
                    out.quadTo(cx, cy, mx, my);
                }
                cx = x;
                cy = y;
                havePending = true;
            }
        }
        if (havePending) out.quadTo(cx, cy, sx, sy);
        out.close();
        first = last + 1;
    }
}

} // namespace font
} // namespace hwpimg
