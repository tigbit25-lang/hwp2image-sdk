// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/hwp3/Hwp3Parser.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/crypto/Des.h"
#include "hwpimg/hwp3/Johab.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/Checksum.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/io/Inflate.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>

namespace hwpimg {
namespace hwp3 {

using model::Control;
using model::ControlKind;

namespace {

// [한글] HWP 3.x 문서 파서 (아래아한글 옛 형식). 구조: 30바이트 서명, 128바이트 문서 정보, 1008바이트 요약 정보,
// 추가 정보 블록들, 그 뒤 (압축되었을 수 있는) 본문: 글꼴 이름, 스타일, 문단 목록. 글자는 조합형(Johab) 2바이트 hchar.
// 같은 내용의 글자 모양·문단 모양·탭·테두리는 하나로 합쳐(intern) HWP 5 와 같은 DocInfo 표로 만든다.
const char SIGNATURE[] = "HWP Document File V3.00";
const int32_t SIGNATURE_SIZE = 30;
const int32_t DOC_INFO_SIZE = 128;
const int32_t SUMMARY_SIZE = 1008;
const int32_t MAX_DEPTH = 16;
const double PI = 3.14159265358979323846;

// [한글] 리틀엔디언 정수 읽기 (범위 밖은 0).
int32_t u16At(const std::vector<uint8_t>& b, size_t at) {
    if (at + 1 >= b.size()) return 0;
    return b[at] | (b[at + 1] << 8);
}

int32_t i16At(const std::vector<uint8_t>& b, size_t at) {
    int32_t v = u16At(b, at);
    return v >= 0x8000 ? v - 0x10000 : v;
}

int64_t u32At(const std::vector<uint8_t>& b, size_t at) {
    if (at + 3 >= b.size()) return 0;
    return static_cast<int64_t>(b[at]) | (static_cast<int64_t>(b[at + 1]) << 8) | (static_cast<int64_t>(b[at + 2]) << 16)
        | (static_cast<int64_t>(b[at + 3]) << 24);
}

// [한글] 부호 있는 1바이트 퍼센트 값 (-100..100, 범위 밖은 0).
int32_t percentAt(const std::vector<uint8_t>& b, size_t at) {
    if (at >= b.size()) return 0;
    int32_t v = static_cast<int8_t>(b[at]);
    return v >= -100 && v <= 100 ? v : 0;
}

int32_t i32At(const std::vector<uint8_t>& b, size_t at) {
    return static_cast<int32_t>(static_cast<uint32_t>(u32At(b, at)));
}

/// An elliptic arc as a polygon: centre c, half axes u and v (any parallelogram), clockwise from angle a over `sweep`.
// [한글] 기울어진 타원의 호를 점 목록으로. 중심 c, 두 반축 벡터 u, v, 시작 각 a, 도는 각 sweep (라디안).
std::vector<int32_t> arcPoints(double cx, double cy, double ux, double uy, double vx, double vy, double a, double sweep) {
    const int32_t steps = 72;
    std::vector<int32_t> out;
    for (int32_t k = 0; k <= steps; k++) {
        double t = a + sweep * k / steps;
        out.push_back(static_cast<int32_t>(std::lround(cx + ux * std::cos(t) + vx * std::sin(t))));
        out.push_back(static_cast<int32_t>(std::lround(cy + uy * std::cos(t) + vy * std::sin(t))));
    }
    return out;
}

/// HWP 3.x eight-colour palette (black, blue, green, cyan, red, magenta, yellow, white) as COLORREF.
// [한글] HWP 3.x 의 8색 팔레트 번호 → 색.
int32_t paletteColor(int32_t index) {
    static const int32_t COLORS[8] = {0x000000, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF};
    return index >= 0 && index < 8 ? COLORS[index] : 0;
}

/// Palette colour mixed with white: `ratio` percent of the colour.
// [한글] 팔레트 색을 흰색과 섞는다 (ratio % 만큼 색).
int32_t tint(int32_t color, int32_t ratio) {
    ratio = std::max(0, std::min(100, ratio));
    int32_t out = 0;
    for (int32_t shift = 0; shift <= 16; shift += 8) {
        int32_t c = (color >> shift) & 0xFF;
        out |= ((c * ratio + 255 * (100 - ratio)) / 100) << shift;
    }
    return out;
}

/// Hancom maps the old HWP 3.x font names to its HFT faces of the same design.
// [한글] 옛 글꼴 이름을 한컴이 쓰는 같은 모양의 HFT 글꼴 이름으로 바꾼다 (글자 폭 표를 맞추기 위해).
std::u16string mapFontName(const std::u16string& name) {
    struct Map {
        const char16_t* from;
        const char16_t* to;
    };
    static const Map MAP[] = {
        {u"신명조", u"한양신명조"}, {u"견명조", u"한양견명조"}, {u"중고딕", u"한양중고딕"},
        {u"견고딕", u"한양견고딕"}, {u"그래픽", u"한양그래픽"}, {u"궁서", u"한양궁서"},
    };
    size_t b = name.find_first_not_of(u' ');
    size_t e = name.find_last_not_of(u' ');
    std::u16string trimmed = b == std::u16string::npos ? std::u16string() : name.substr(b, e - b + 1);
    for (const Map& m : MAP) {
        if (trimmed == m.from) return m.to;
    }
    return trimmed;
}

// [한글] 그림 데이터 서명으로 확장자 (png/jpg/gif/bmp/tif/wmf/emf; 모르면 bmp).
std::u16string imageExtension(const std::vector<uint8_t>& d) {
    if (d.size() >= 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') return u"png";
    if (d.size() >= 3 && d[0] == 0xFF && d[1] == 0xD8) return u"jpg";
    if (d.size() >= 6 && d[0] == 'G' && d[1] == 'I' && d[2] == 'F') return u"gif";
    if (d.size() >= 2 && d[0] == 'B' && d[1] == 'M') return u"bmp";
    if (d.size() >= 4 && ((d[0] == 'I' && d[1] == 'I') || (d[0] == 'M' && d[1] == 'M'))) return u"tif";
    if (d.size() >= 4 && d[0] == 0xD7 && d[1] == 0xCD && d[2] == 0xC6 && d[3] == 0x9A) return u"wmf";
    if (d.size() >= 44 && d[0] == 1 && d[1] == 0 && d[2] == 0 && d[3] == 0 && d[40] == ' ' && d[41] == 'E') return u"emf";
    return u"bmp";
}

/// Table cell border line: 1 thin, 2 thick, 3 dotted, 4 double.
// [한글] 표 칸 테두리 값: 1 가는 선, 2 굵은 선, 3 점선, 4 이중선.
model::BorderLine cellLine(int32_t v) {
    model::BorderLine line;
    switch (v) {
    case 1: line.type = 1; line.width = 1; break;
    case 2: line.type = 1; line.width = 6; break;
    case 3: line.type = 3; line.width = 1; break;
    case 4: line.type = 8; line.width = 7; break;
    default: line.type = 0; line.width = 0; break;
    }
    return line;
}

// [한글] 합치기(intern)용 키 문자열에 값 하나를 덧붙인다.
void appendKey(std::string& key, int64_t v) {
    key += std::to_string(v);
    key.push_back(',');
}


/// Attaches a box or picture caption. HWP 3.x keeps a caption list even when it is empty, and
/// a position word in menu order: taken clockwise from the top left (top left, top, top right,
/// right, bottom right, bottom, bottom left, left). Only "top" is confirmed against Hancom output.
// [한글] 글상자/그림에 캡션을 붙인다. 위치 값은 왼쪽 위부터 시계 방향 8곳. 전체 크기에 캡션과 간격이 포함되어 있다.
void attachCaption(model::Control& control, const std::vector<uint8_t>& info, std::vector<model::Paragraph> list) {
    bool any = false;
    for (const model::Paragraph& p : list) {
        if (!p.controls.empty()) any = true;
        for (char16_t ch : p.text) {
            if (ch != u' ' && ch != u'\r' && ch != u'\n') any = true;
        }
    }
    if (!any) return;
    static const int32_t SIDES[8] = {2, 2, 2, 1, 3, 3, 3, 0};
    int32_t pos = u16At(info, 70);
    model::Caption cap;
    cap.side = SIDES[pos & 7];
    int32_t capW = u16At(info, 46) * 4;
    int32_t capH = u16At(info, 48) * 4;
    if (cap.side == 0 || cap.side == 1) cap.width = capW;
    // The whole size holds the box, the caption and the gap between them.
    int32_t spare = cap.side >= 2 ? (u16At(info, 54) - u16At(info, 44)) * 4 - capH
                                  : (u16At(info, 52) - u16At(info, 42)) * 4 - capW;
    cap.gap = std::max(0, std::min(spare, 2000));
    cap.list = static_cast<int32_t>(control.lists.size());
    control.lists.push_back(std::move(list));
    control.caption = cap;
}

} // namespace

// [한글] 서명 'HWP Document File V3.00' 으로 판별.
bool Hwp3Parser::isHwp3(const std::vector<uint8_t>& data) {
    const size_t n = sizeof(SIGNATURE) - 1;
    return data.size() >= n && std::memcmp(data.data(), SIGNATURE, n) == 0;
}

// [한글] HWP 3.x 문서를 읽어 공통 문서 모델로 만든다. 구역은 하나.
// 문서 정보에서 용지·여백·각주 구분선·쪽 테두리·시작 쪽 번호를 읽고, 본문이 압축되어 있으면 푼다.
// 오류: 서명이 틀리면 CorruptFile, 암호가 있는데 암호를 주지 않으면 Encrypted, 틀리면 WrongPassword.
std::unique_ptr<model::Document> Hwp3Parser::parse(const std::vector<uint8_t>& data, const std::string& password) {
    if (!isHwp3(data) || data.size() < static_cast<size_t>(SIGNATURE_SIZE + DOC_INFO_SIZE + SUMMARY_SIZE)) {
        throw HwpException(ErrorCode::CorruptFile, "Not an HWP 3.x document");
    }
    io::ByteReader info(data, SIGNATURE_SIZE, DOC_INFO_SIZE);
    std::vector<uint8_t> di = info.readBytes(DOC_INFO_SIZE);
    const bool encrypted = u16At(di, 96) != 0;
    if (encrypted && password.empty()) {
        throw HwpException(ErrorCode::Encrypted, "The HWP 3.x document is password protected");
    }

    auto doc = std::make_unique<model::Document>();
    doc->format = model::SourceFormat::Hwp3;
    doc->version = "3.0.0." + std::to_string(di[125]);

    model::Section section;
    model::PageDef& pd = section.pageDef;
    pd.height = u16At(di, 6) * 4;
    pd.width = u16At(di, 8) * 4;
    pd.marginTop = u16At(di, 10) * 4;
    pd.marginBottom = u16At(di, 12) * 4;
    pd.marginLeft = u16At(di, 14) * 4;
    pd.marginRight = u16At(di, 16) * 4;
    pd.marginHeader = u16At(di, 18) * 4;
    pd.marginFooter = u16At(di, 20) * 4;
    pd.marginGutter = u16At(di, 22) * 4;
    pd.attr = di[5] != 0 ? 1 : 0;

    // Footnote separator: 0 = 5 cm, 1 = a third of the column, 2 = the column, 3 = none.
    model::NoteShape& fn = section.footnoteShape;
    int32_t columnWidth = pd.width - pd.marginLeft - pd.marginRight - pd.marginGutter;
    switch (di[111]) {
    case 0: fn.lineLength = 14173; break;
    case 1: fn.lineLength = columnWidth / 3; break;
    case 3: fn.lineType = 0; break;
    default: fn.lineLength = -4; break;
    }
    // [한글] 각주 간격 (규격 표 3): 104 본문과 구분선, 106 구분선과 각주, 108 각주와 각주. 100 은 각주 시작 번호,
    // 110 은 번호 뒤 ')' (0 이면 붙이지 않음).
    // Gaps: body to separator (104), separator to note (106), note to note (108). 100 = first number, 110 = suffix.
    if (u16At(di, 104) != 0) fn.aboveLine = u16At(di, 104) * 4;
    if (u16At(di, 106) != 0) fn.belowLine = u16At(di, 106) * 4;
    if (u16At(di, 108) != 0) fn.betweenNotes = u16At(di, 108) * 4;
    fn.suffix = di[110] >= 0x20 && di[110] < 0x7F ? static_cast<char16_t>(di[110]) : char16_t(0);

    const bool compressed = di[124] != 0;
    const int32_t infoBlockLength = u16At(di, 126);
    const size_t bodyStart = static_cast<size_t>(SIGNATURE_SIZE + DOC_INFO_SIZE + SUMMARY_SIZE) + infoBlockLength;
    if (bodyStart > data.size()) throw HwpException(ErrorCode::CorruptFile, "HWP 3.x info blocks run past the file");

    std::vector<uint8_t> body;
    if (encrypted) {
        body = decryptBody(data, bodyStart, password);
    } else if (compressed) {
        body = io::Inflate::inflateRaw(data, static_cast<int32_t>(bodyStart), static_cast<int32_t>(data.size() - bodyStart), 0);
    } else {
        body.assign(data.begin() + static_cast<std::ptrdiff_t>(bodyStart), data.end());
    }

    Hwp3Parser p(*doc);
    p.columnWidth_ = columnWidth;
    section.hideFirstEmptyLine = di[122] != 0;
    // Page border: line kind (0 none) with gaps to the body, left, right, top, bottom.
    if (u16At(di, 120) != 0) {
        model::BorderFill bf;
        model::BorderLine* lines[4] = {&bf.left, &bf.right, &bf.top, &bf.bottom};
        for (model::BorderLine* l : lines) {
            l->type = 1;
            l->width = 1;
            l->color = 0;
        }
        section.pageBorder.borderFillId = p.internBorderFill(bf);
        for (int32_t k = 0; k < 4; k++) section.pageBorder.offset[k] = u16At(di, static_cast<size_t>(112 + 2 * k)) * 4;
    }
    p.parseBody(body, section);

    // Page numbering starts where the document says.
    int32_t startPage = u16At(di, 98);
    if (startPage > 1 && !section.paragraphs.empty()) {
        auto nn = std::make_shared<model::GenericControl>(ControlKind::NewNumber, 0);
        nn->numberType = 0;
        nn->newNumber = startPage;
        section.paragraphs[0].controls.insert(section.paragraphs[0].controls.begin(), nn);
    }
    const int32_t startNote = u16At(di, 100);
    if (startNote > 1 && !section.paragraphs.empty()) {
        auto nn = std::make_shared<model::GenericControl>(ControlKind::NewNumber, 0);
        nn->numberType = 1;
        nn->newNumber = startNote;
        section.paragraphs[0].controls.insert(section.paragraphs[0].controls.begin(), nn);
    }
    doc->sections.push_back(std::move(section));
    return doc;
}

// [한글] 암호 문서의 본문 복호화: 암호(UTF-16LE)를 7바이트로 접어 DES 키를 만들고 복호화한 뒤
// raw DEFLATE 를 풀고 CRC-32 와 크기를 확인한다. 맞지 않으면 WrongPassword. 앞 256바이트(암호 확인용)는 뺀다.
std::vector<uint8_t> Hwp3Parser::decryptBody(const std::vector<uint8_t>& data, size_t bodyStart, const std::string& password) {
    // Key: the UTF-16LE password bytes folded into 7 bytes (xor, rotate left), spread over
    // the 7 high bits of 8 DES key bytes.
    std::u16string pw = io::FileUtil::utf8ToUtf16(password);
    uint8_t rolling[7] = {0, 0, 0, 0, 0, 0, 0};
    size_t index = 0;
    for (char16_t c : pw) {
        for (int32_t half = 0; half < 2; half++) {
            uint8_t b = static_cast<uint8_t>(half == 0 ? (c & 0xFF) : (c >> 8));
            uint8_t& slot = rolling[index % 7];
            uint8_t x = static_cast<uint8_t>(slot ^ b);
            slot = static_cast<uint8_t>((x << 1) | (x >> 7));
            index++;
        }
    }
    uint8_t key[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (int32_t bit = 0; bit < 56; bit++) {
        int32_t v = (rolling[bit / 8] >> (7 - bit % 8)) & 1;
        key[bit / 7] = static_cast<uint8_t>(key[bit / 7] | (v << (7 - bit % 7)));
    }
    std::vector<uint8_t> payload(data.begin() + static_cast<std::ptrdiff_t>(bodyStart), data.end());
    crypto::Des(key).decryptEcb(payload, 0);

    // Raw DEFLATE, then CRC-32 and size of the result; the first 256 bytes check the password.
    std::vector<uint8_t> plain;
    try {
        plain = io::Inflate::inflateRaw(payload);
    } catch (const HwpException&) {
        throw HwpException(ErrorCode::WrongPassword, "Wrong password for the HWP 3.x document");
    }
    int64_t crc = io::Checksum::crc32(plain, 0, static_cast<int32_t>(plain.size()), 0);
    bool verified = false;
    size_t from = payload.size() > 24 ? payload.size() - 24 : 0;
    for (size_t at = from; at + 8 <= payload.size() && !verified; at++) {
        verified = u32At(payload, at) == crc && u32At(payload, at + 4) == static_cast<int64_t>(plain.size());
    }
    if (!verified || plain.size() <= 256) {
        throw HwpException(ErrorCode::WrongPassword, "Wrong password for the HWP 3.x document");
    }
    return std::vector<uint8_t>(plain.begin() + 256, plain.end());
}

// [한글] 본문: 언어별 글꼴 이름표, 스타일 표, 그다음 문단 목록. 각 표의 0번은 기본값으로 둔다.
void Hwp3Parser::parseBody(const std::vector<uint8_t>& body, model::Section& section) {
    io::ByteReader r(body);
    model::DocInfo& info = doc_.docInfo;

    // Font names per language: u16 count, then 40-byte kchar names.
    for (int32_t lang = 0; lang < model::LANG_COUNT; lang++) {
        int32_t n = r.readU16();
        for (int32_t i = 0; i < n; i++) {
            std::vector<uint8_t> name = r.readBytes(40);
            model::FaceName face;
            face.name = mapFontName(Johab::decodeKchar(name.data(), name.size()));
            info.faceNames[lang].push_back(face);
        }
    }

    // Shape 0 of each table is the default the format falls back to.
    info.charShapes.push_back(model::CharShape());
    {
        model::ParaShape ps;
        ps.attr1 = 1 << 7;
        info.paraShapes.push_back(ps);
        paraShapeIds_[""] = 0;
    }
    info.tabDefs.push_back(model::TabDef());

    // Styles: 20-byte name, character shape, paragraph shape.
    int32_t styles = r.readU16();
    for (int32_t i = 0; i < styles; i++) {
        std::vector<uint8_t> name = r.readBytes(20);
        model::Style st;
        st.name = Johab::decodeKchar(name.data(), name.size());
        st.charShapeId = internCharShape(readCharShape(r));
        st.paraShapeId = readParaShape(r);
        info.styles.push_back(st);
    }

    section.paragraphs = readParagraphList(r, 0);

    // Additional info blocks: u32 id, u32 length, data. Block 1 holds an embedded picture.
    while (r.remaining() >= 8) {
        int64_t id = r.readU32();
        int64_t length = r.readU32();
        if (id == 0 && length == 0) break;
        if (length < 0 || length > r.remaining()) break;
        std::vector<uint8_t> data = r.readBytes(static_cast<int32_t>(length));
        if (id != 1 || data.size() < 32) continue;
        std::u16string name = Johab::decodeKchar(data.data(), 16);
        model::BinDataItem item;
        item.id = pictureId(name);
        item.storageId = item.id;
        item.type = model::BinDataType::Embedding;
        item.data.assign(data.begin() + 32, data.end());
        item.extension = imageExtension(item.data);
        bool known = false;
        for (model::BinDataItem& b : info.binData) {
            if (b.id == item.id) {
                b = item;
                known = true;
            }
        }
        if (!known) info.binData.push_back(item);
    }
    std::sort(info.binData.begin(), info.binData.end(),
              [](const model::BinDataItem& a, const model::BinDataItem& b) { return a.id < b.id; });
}

// [한글] 글자 모양 원시 값 (크기, 언어별 글꼴·장평·자간, 색, 속성).
Hwp3Parser::RawCharShape Hwp3Parser::readCharShape(io::ByteReader& r) {
    RawCharShape cs;
    cs.size = r.readU16();
    for (int32_t& f : cs.fonts) f = r.readU8();
    for (int32_t& v : cs.ratios) v = r.readU8();
    for (int32_t& v : cs.spacings) v = r.readI8();
    cs.shadeColor = r.readU8();
    cs.textColor = r.readU8();
    cs.shadeRatio = r.readU8();
    cs.attr = r.readU8();
    r.skip(4);
    return cs;
}

// [한글] 같은 글자 모양이면 같은 ID 를 돌려주고, 처음 보는 것이면 DocInfo 에 추가한다.
int32_t Hwp3Parser::internCharShape(const RawCharShape& raw) {
    std::string key;
    appendKey(key, raw.size);
    for (int32_t i = 0; i < 7; i++) {
        appendKey(key, raw.fonts[i]);
        appendKey(key, raw.ratios[i]);
        appendKey(key, raw.spacings[i]);
    }
    appendKey(key, raw.shadeColor);
    appendKey(key, raw.textColor);
    appendKey(key, raw.shadeRatio);
    appendKey(key, raw.attr);
    auto it = charShapeIds_.find(key);
    if (it != charShapeIds_.end()) return it->second;

    model::CharShape cs;
    cs.baseSize = raw.size * 4;
    for (int32_t i = 0; i < 7; i++) {
        int32_t faces = static_cast<int32_t>(doc_.docInfo.faceNames[i].size());
        cs.faceIds[i] = raw.fonts[i] < faces ? raw.fonts[i] : 0;
        cs.ratios[i] = raw.ratios[i] > 0 ? raw.ratios[i] : 100;
        cs.spacings[i] = raw.spacings[i];
    }
    cs.textColor = paletteColor(raw.textColor);
    cs.shadeColor = raw.shadeRatio > 0 ? tint(paletteColor(raw.shadeColor), raw.shadeRatio) : -1;
    int64_t attr = 0;
    if (raw.attr & 0x01) attr |= 0x1;          // italic
    if (raw.attr & 0x02) attr |= 0x2;          // bold
    if (raw.attr & 0x04) attr |= 1 << 2;       // underline below
    if (raw.attr & 0x08) attr |= 1LL << 8;     // outline
    if (raw.attr & 0x10) attr |= 1LL << 11;    // shadow
    if (raw.attr & 0x20) attr |= 1LL << 15;    // superscript
    if (raw.attr & 0x40) attr |= 1LL << 16;    // subscript
    if (raw.attr & 0x80) attr |= 1LL << 25;    // spaces as wide as the font's own
    cs.attr = attr;
    cs.underlineColor = cs.textColor;
    int32_t id = static_cast<int32_t>(doc_.docInfo.charShapes.size());
    doc_.docInfo.charShapes.push_back(cs);
    charShapeIds_[key] = id;
    return id;
}

// [한글] 문단 모양 (여백, 들여쓰기, 줄 간격, 정렬, 탭, 테두리, 문단 앞뒤 간격)을 읽어 합친 ID 를 돌려준다.
int32_t Hwp3Parser::readParaShape(io::ByteReader& r) {
    int32_t left = r.readU16();
    int32_t right = r.readU16();
    int32_t indent = r.readI16();
    int32_t lineSpacing = r.readU16();
    int32_t below = r.readU16();
    int32_t wordSpacing = r.readU8();
    int32_t align = r.readU8();
    model::TabDef td;
    for (int32_t i = 0; i < 40; i++) {
        int32_t type = r.readU8();
        int32_t leader = r.readU8();
        int32_t pos = r.readU16();
        // Unset slots and the default stops every 1000 hunit are not real tab stops.
        if (type == 0 && leader == 0 && (pos == 0 || pos == 1000 * (i + 1))) continue;
        model::TabStop t;
        t.position = pos * 4;
        t.type = type <= 3 ? type : 0;
        t.leader = leader != 0 ? 3 : 0;
        td.stops.push_back(t);
    }
    int32_t columns = r.readU8();
    int32_t columnLine = r.readU8();  // 0 none, 1-4 kinds of divider
    int32_t columnGap = r.readU16();
    r.skip(4);
    int32_t shade = r.readU8();
    int32_t border = r.readU8();
    r.readU8();  // border connection: runs of bordered paragraphs are boxed together anyway
    int32_t above = r.readU16();
    r.skip(2);

    model::ParaShape ps;
    // HWP 3.x keeps the left margin of the following lines; a negative indent hangs the
    // first line out of it. HWP 5.0 measures the margin at the first line.
    ps.leftMargin = (indent < 0 ? std::max(0, left + indent) : left) * 4;
    ps.rightMargin = right * 4;
    ps.indent = indent * 4;
    ps.spacingBefore = above * 4;
    ps.spacingAfter = below * 4;
    if (lineSpacing & 0x8000) {
        ps.lineSpacingType = model::LineSpacingType::Fixed;
        ps.lineSpacing = (lineSpacing & 0x7FFF) * 4;
    } else {
        ps.lineSpacingType = model::LineSpacingType::Percent;
        ps.lineSpacing = lineSpacing > 0 ? lineSpacing : 160;
    }
    // Alignment: 0 justify, 1 left, 2 right, 3 centre, 4 distribute, 5 divide (6/7 variants).
    static const int32_t ALIGN[8] = {0, 1, 2, 3, 4, 5, 0, 5};
    int32_t a = ALIGN[align & 7];
    ps.attr1 = static_cast<int64_t>(a) << 2;
    // Hangul 97 breaks Korean text anywhere in justified paragraphs, at words otherwise.
    if (a == 0 || align == 7) ps.attr1 |= 1 << 7;
    // Word spacing becomes the minimum space a space may shrink to (Hancom's own conversion).
    ps.attr1 |= static_cast<int64_t>(std::min(75, wordSpacing)) << 9;
    if (!td.stops.empty()) ps.tabDefId = internTabDef(td);
    if (border != 0 || shade != 0) {
        model::BorderFill bf;
        if (border != 0) {
            model::BorderLine* lines[4] = {&bf.left, &bf.right, &bf.top, &bf.bottom};
            for (model::BorderLine* l : lines) {
                l->type = 1;
                l->width = 1;
                l->color = 0;
            }
        }
        if (shade != 0) {
            bf.fillType = 1;
            bf.backgroundColor = tint(0, shade);
        }
        ps.borderFillId = internBorderFill(bf);
    }
    int32_t id = internParaShape(ps);
    if (columns > 1) columnDefs_[id] = {std::min(columns, 255), columnGap * 4, columnLine};
    return id;
}

// [한글] 문단 모양/탭 정의/테두리 채우기를 내용으로 합친다 (같으면 같은 ID).
int32_t Hwp3Parser::internParaShape(const model::ParaShape& ps) {
    std::string key;
    appendKey(key, ps.attr1);
    appendKey(key, ps.leftMargin);
    appendKey(key, ps.rightMargin);
    appendKey(key, ps.indent);
    appendKey(key, ps.spacingBefore);
    appendKey(key, ps.spacingAfter);
    appendKey(key, ps.lineSpacing);
    appendKey(key, static_cast<int32_t>(ps.lineSpacingType));
    appendKey(key, ps.tabDefId);
    appendKey(key, ps.borderFillId);
    auto it = paraShapeIds_.find(key);
    if (it != paraShapeIds_.end()) return it->second;
    int32_t id = static_cast<int32_t>(doc_.docInfo.paraShapes.size());
    doc_.docInfo.paraShapes.push_back(ps);
    paraShapeIds_[key] = id;
    return id;
}

int32_t Hwp3Parser::internTabDef(const model::TabDef& td) {
    std::string key;
    for (const model::TabStop& t : td.stops) {
        appendKey(key, t.position);
        appendKey(key, t.type);
        appendKey(key, t.leader);
    }
    auto it = tabDefIds_.find(key);
    if (it != tabDefIds_.end()) return it->second;
    int32_t id = static_cast<int32_t>(doc_.docInfo.tabDefs.size());
    doc_.docInfo.tabDefs.push_back(td);
    tabDefIds_[key] = id;
    return id;
}

int32_t Hwp3Parser::internBorderFill(const model::BorderFill& bf) {
    std::string key;
    const model::BorderLine* lines[5] = {&bf.left, &bf.right, &bf.top, &bf.bottom, &bf.diagonal};
    for (const model::BorderLine* l : lines) {
        appendKey(key, l->type);
        appendKey(key, l->width);
        appendKey(key, l->color);
    }
    appendKey(key, bf.attr);
    appendKey(key, bf.fillType);
    appendKey(key, bf.backgroundColor);
    auto it = borderFillIds_.find(key);
    if (it != borderFillIds_.end()) return it->second;
    doc_.docInfo.borderFills.push_back(bf);
    int32_t id = static_cast<int32_t>(doc_.docInfo.borderFills.size());  // 1-based
    borderFillIds_[key] = id;
    return id;
}

// [한글] 그림 이름(내장 그림)을 BinData ID 로. 처음 보는 이름이면 새로 등록한다.
int32_t Hwp3Parser::pictureId(const std::u16string& name) {
    auto it = pictureIds_.find(name);
    if (it != pictureIds_.end()) return it->second;
    int32_t id = static_cast<int32_t>(pictureIds_.size()) + 1;
    pictureIds_[name] = id;
    model::BinDataItem item;
    item.id = id;
    item.storageId = id;
    item.type = model::BinDataType::Link;
    item.linkPath = name;
    size_t dot = name.rfind(u'.');
    item.extension = dot == std::u16string::npos ? u"bmp" : name.substr(dot + 1);
    doc_.docInfo.binData.push_back(item);
    return id;
}

// [한글] 문단 목록: 문단마다 머리(글자 수, 줄 수, 모양), 줄 정보, 글자 모양 바뀌는 곳, 그다음 글자들.
// 특수 글자(코드 < 32)는 readControl 로 처리한다. 중첩 깊이 16 을 넘으면 CorruptFile.
std::vector<model::Paragraph> Hwp3Parser::readParagraphList(io::ByteReader& r, int32_t depth) {
    std::vector<model::Paragraph> out;
    if (depth > MAX_DEPTH) throw HwpException(ErrorCode::CorruptFile, "HWP 3.x objects nested too deeply");
    int32_t paraShapeId = 0;
    bool breakNext = false;
    bool columnBreakNext = false;
    int32_t columns = 1;
    while (true) {
        int32_t followPrev = r.readU8();
        int32_t charCount = r.readU16();
        if (charCount == 0) {
            r.skip(40);
            break;
        }
        int32_t lineCount = r.readU16();
        int32_t withShapes = r.readU8();
        int32_t flags = r.readU8();
        r.readU32();  // special character flags
        int32_t style = r.readU8();
        int32_t repShape = internCharShape(readCharShape(r));
        if (followPrev == 0) paraShapeId = readParaShape(r);
        // Hangul 97's own line layout: start (hchar), space correction, height, y, x, x, flags.
        std::vector<int32_t> lines;
        bool layoutStored = false;
        for (int32_t li = 0; li < lineCount; li++) {
            for (int32_t f = 0; f < 7; f++) {
                int32_t v = f == 1 ? r.readI16() : r.readU16();
                lines.push_back(v);
                if (v != 0 && f != 2) layoutStored = true;  // converters store heights only
            }
        }

        std::vector<std::pair<int32_t, int32_t>> shapeAt;  // (hchar slot, char shape id)
        if (withShapes != 0) {
            for (int32_t i = 0; i < charCount; i++) {
                if (r.readU8() != 1) shapeAt.push_back(std::make_pair(i, internCharShape(readCharShape(r))));
            }
        }

        model::Paragraph para;
        // [한글] 문단 플래그: 비트 3 블록 보호 시작, 4 중간, 5 끝, 6 외톨이줄 보호. 블록 보호는 HWP 5 의 문단 보호로 바꾼다.
        // '다음 문단과 함께'로는 바꾸지 않는다: 한컴은 여러 쪽에 걸친 블록을 쪽마다 새로 시작하지 않는다 (hwp3-sample16).
        // Protected blocks become "keep lines", not "keep with next" (Hancom does not hold such a block together); bit 6 is widow control.
        int32_t shapeId = paraShapeId;
        if ((flags & 0x78) != 0) {
            model::ParaShape kept = doc_.docInfo.paraShapes[static_cast<size_t>(paraShapeId)];
            if ((flags & 0x40) != 0) kept.attr1 |= 1LL << 16;
            if ((flags & 0x38) != 0) kept.attr1 |= 1LL << 18;
            shapeId = internParaShape(kept);
        }
        para.paraShapeId = shapeId;
        para.styleId = style;
        std::vector<int32_t> slotText(static_cast<size_t>(charCount), 0);
        int32_t slot = 0;
        while (slot < charCount) {
            int32_t start = slot;
            int32_t textAt = static_cast<int32_t>(para.text.size());
            int32_t ch = r.readU16();
            slot++;
            bool ok = true;
            if (ch > 0 && ch < 32 && ch != 13) {
                ok = readControl(r, ch, depth, para, slot);
            } else if (ch != 0 && ch != 13) {
                Johab::decode(ch, para.text);
            }
            for (int32_t k = start; k < std::min(slot, charCount); k++) slotText[static_cast<size_t>(k)] = textAt;
            if (!ok) break;
        }

        model::CharShapeRun first;
        first.start = 0;
        first.charShapeId = repShape;
        para.charShapeRuns.push_back(first);
        for (const auto& s : shapeAt) {
            model::CharShapeRun run;
            run.start = slotText[static_cast<size_t>(s.first)];
            run.charShapeId = s.second;
            model::CharShapeRun& last = para.charShapeRuns.back();
            if (last.start == run.start) last.charShapeId = run.charShapeId;
            else if (last.charShapeId != run.charShapeId) para.charShapeRuns.push_back(run);
        }

        // Lines as stored: Hancom converts them to line segments one to one (y and x in hunit).
        if (layoutStored) {
            const model::ParaShape& ps = doc_.docInfo.paraShapes[static_cast<size_t>(paraShapeId)];
            const int32_t width = depth == 0 ? columnWidth_ : 0;
            for (int32_t li = 0; li < lineCount; li++) {
                const int32_t* l = &lines[static_cast<size_t>(li) * 7];
                model::LineSeg seg;
                seg.textStart = li == 0 ? 0
                    : (l[0] < charCount ? slotText[static_cast<size_t>(l[0])] : static_cast<int32_t>(para.text.size()));
                seg.lineHeight = l[2] * 4;
                seg.textHeight = seg.lineHeight;
                seg.baselineGap = (seg.lineHeight * 85 + 50) / 100;
                seg.vertPos = l[3] * 4;
                para.lineSegs.push_back(seg);
            }
            // Line spacing follows the tallest character of the line (not objects in it),
            // rounded in hunit like Hangul 97.
            for (size_t li = 0; li < para.lineSegs.size(); li++) {
                model::LineSeg& seg = para.lineSegs[li];
                int32_t to = li + 1 < para.lineSegs.size() ? para.lineSegs[li + 1].textStart : static_cast<int32_t>(para.text.size());
                int32_t font = 0;
                for (size_t k = 0; k < para.charShapeRuns.size(); k++) {
                    int32_t a = para.charShapeRuns[k].start;
                    int32_t e = k + 1 < para.charShapeRuns.size() ? para.charShapeRuns[k + 1].start : INT32_MAX;
                    // The last line also carries the shape of the paragraph end.
                    int32_t end = li + 1 == para.lineSegs.size() ? to + 1 : std::max(to, seg.textStart + 1);
                    if (a >= end || e <= seg.textStart) continue;
                    font = std::max(font, doc_.docInfo.charShapes[static_cast<size_t>(para.charShapeRuns[k].charShapeId)].baseSize);
                }
                int32_t base = font > 0 && font < seg.lineHeight ? font : seg.lineHeight;
                if (ps.lineSpacingType == model::LineSpacingType::Percent) {
                    int64_t num = static_cast<int64_t>(base) * (ps.lineSpacing - 100);
                    seg.lineSpacing = static_cast<int32_t>((num >= 0 ? (num + 200) / 400 : (num - 200) / 400) * 4);
                } else {
                    seg.lineSpacing = std::max(0, ps.lineSpacing - seg.lineHeight);
                }
                const int32_t* l = &lines[li * 7];
                seg.columnStart = l[5] > 0 ? l[5] * 4 : ps.leftMargin;
                seg.segmentWidth = width > 0 ? std::max(0, width - seg.columnStart - ps.rightMargin) : 0;
                // [한글] 일곱째 값은 단 왼쪽에서 잰 줄의 오른쪽 끝(hunit)이다. 개체 옆에서 좁아진 줄은 그만큼만 쓴다
                // (단 전체 폭으로 보면 양쪽 맞춤 글이 옆 그림 위로 퍼짐). 0 이나 0x8000 비트(쪽 첫 줄 표시)는 폭이 아니다.
                // The seventh value is the line's right edge from the column's left; it is narrower beside an object.
                const int32_t edge = l[6];
                if (edge > 0 && edge < 0x8000 && edge * 4 > seg.columnStart && edge * 4 - seg.columnStart < seg.segmentWidth) {
                    seg.segmentWidth = edge * 4 - seg.columnStart;
                }
                seg.flags = edge;
            }
        }

        // A page or column break flag ends the page after this paragraph.
        if (breakNext) para.breakType |= 4;
        else if (columnBreakNext) para.breakType |= 8;
        breakNext = (flags & 0x02) != 0;
        columnBreakNext = (flags & 0x01) != 0;

        // Columns come with the paragraph shape: a change starts a new column layout.
        if (depth == 0) {
            auto cd = columnDefs_.find(paraShapeId);
            int32_t count = cd == columnDefs_.end() ? 1 : cd->second.count;
            if (count != columns || (out.empty() && count > 1)) {
                auto col = std::make_shared<model::GenericControl>(ControlKind::ColumnDef, 0);
                col->columnCount = count;
                col->columnGap = cd == columnDefs_.end() ? 0 : cd->second.gap;
                if (cd != columnDefs_.end() && cd->second.line > 0) {
                    // Divider kinds in menu order, taken like the cell lines: thin, thick, dotted, double.
                    const model::BorderLine divider = cellLine(std::min(cd->second.line, 4));
                    col->columnLineType = divider.type;
                    col->columnLineWidth = divider.width;
                }
                para.controls.insert(para.controls.begin(), col);
                if (!out.empty()) para.breakType |= 2;
                columns = count;
            }
        }
        out.push_back(std::move(para));
    }
    return out;
}

// [한글] 특수 글자 하나: 탭, 묶음/고정폭 빈칸, 하이픈, 겹침 글자, 메일 머지·찾아보기·개요 번호, 숨은 설명,
// 머리말/꼬리말, 각주/미주, 필드·책갈피·날짜, 글상자·표·그림·선 등. 데이터가 모자라면 false (문단을 거기서 끝냄).
bool Hwp3Parser::readControl(io::ByteReader& r, int32_t ch, int32_t depth, model::Paragraph& para, int32_t& slot) {
    auto need = [&r](int32_t n) { return r.remaining() >= n; };
    switch (ch) {
    case 9: {  // tab: width, leader
        if (!need(6)) return false;
        r.skip(6);
        slot += 3;
        para.text.push_back(u'\t');
        return true;
    }
    case 30:
    case 31: {  // non-breaking space, fixed-width space
        if (!need(2)) return false;
        r.skip(2);
        slot += 1;
        para.text.push_back(ch == 30 ? char16_t(0x00A0) : char16_t(0x2007));
        return true;
    }
    case 24: {  // hyphen
        if (!need(4)) return false;
        r.skip(4);
        slot += 2;
        para.text.push_back(u'-');
        return true;
    }
    case 25: {  // title mark
        if (!need(4)) return false;
        r.skip(4);
        slot += 2;
        return true;
    }
    case 23: {  // overlapping characters: up to three hchars drawn over each other
        if (!need(8)) return false;
        std::vector<uint8_t> b = r.readBytes(8);
        slot += 4;
        for (int32_t k = 0; k < 3; k++) {
            int32_t c = u16At(b, static_cast<size_t>(k * 2));
            if (c != 0 && Johab::decode(c, para.text)) break;
        }
        return true;
    }
    case 22: {  // mail merge field
        if (!need(22)) return false;
        r.skip(22);
        slot += 11;
        return true;
    }
    case 26: {  // index mark
        if (!need(244)) return false;
        r.skip(244);
        slot += 122;
        return true;
    }
    case 28: {  // outline number
        if (!need(62)) return false;
        r.skip(62);
        slot += 31;
        return true;
    }
    case 1: {
        if (!need(6)) return false;
        int64_t v = r.readU32();
        int32_t c2 = r.readU16();
        slot += 3;
        int32_t c1 = static_cast<int32_t>((v >> 16) & 0xFFFF);
        if (c1 >= u'0' && c1 <= u'9') para.text.push_back(static_cast<char16_t>(c1));
        if (c2 >= u'0' && c2 <= u'9') para.text.push_back(static_cast<char16_t>(c2));
        return true;
    }
    case 18:
    case 19:
    case 20:
    case 21: {
        if (!need(6)) return false;
        std::vector<uint8_t> b = r.readBytes(6);
        slot += 3;
        int32_t a = u16At(b, 0);
        int32_t v = u16At(b, 2);
        int32_t numberType = (a >= 1 && a <= 5) ? a : 0;
        if (ch == 18) {
            auto c = std::make_shared<model::GenericControl>(ControlKind::AutoNumber, 0);
            c->numberType = numberType;
            para.controls.push_back(c);
            para.text.push_back(model::FIELD_CHAR);
        } else if (ch == 19) {
            auto c = std::make_shared<model::GenericControl>(ControlKind::NewNumber, 0);
            c->numberType = numberType;
            c->newNumber = v;
            para.controls.push_back(c);
        } else if (ch == 20) {
            auto c = std::make_shared<model::GenericControl>(ControlKind::PageNumberPos, 0);
            c->pageNumberPosition = a <= 10 ? a : 0;
            static const int32_t FORMAT[6] = {0, 2, 3, 0, 2, 3};
            c->numberFormat = v < 6 ? FORMAT[v] : 0;
            if (v >= 3 && v <= 5) c->sideChar = u'-';
            para.controls.push_back(c);
        } else if (a == 1) {
            auto c = std::make_shared<model::GenericControl>(ControlKind::PageHide, 0);
            if (v & 1) c->hideFlags |= 1;
            if (v & 2) c->hideFlags |= 2;
            if (v & 4) c->hideFlags |= 32;
            if (v & 8) c->hideFlags |= 8;
            para.controls.push_back(c);
        }
        return true;
    }
    default:
        break;
    }

    // Object controls: an 8-byte header (4 hchars), then data that is not counted in hchars.
    if (!need(6)) return false;
    int64_t size = r.readU32();
    r.readU16();
    slot += 3;
    if (ch == 8) slot += 44;
    std::shared_ptr<Control> obj;
    switch (ch) {
    case 10:
        obj = readBox(r, depth);
        break;
    case 11:
        obj = readPicture(r, depth);
        break;
    case 14:
        obj = readLine(r);
        break;
    case 15: {  // hidden comment
        r.skip(8);
        readParagraphList(r, depth + 1);
        return true;
    }
    case 16: {  // header or footer
        std::vector<uint8_t> info = r.readBytes(10);
        auto c = std::make_shared<model::GenericControl>(info[8] == 1 ? ControlKind::Footer : ControlKind::Header, 0);
        c->applyPage = info[9] <= 2 ? info[9] : 0;
        c->lists.push_back(readParagraphList(r, depth + 1));
        para.controls.push_back(c);
        return true;
    }
    case 17: {  // footnote or endnote
        std::vector<uint8_t> info = r.readBytes(14);
        bool endnote = u16At(info, 10) == 1;
        auto c = std::make_shared<model::GenericControl>(endnote ? ControlKind::Endnote : ControlKind::Footnote, 0);
        c->lists.push_back(readParagraphList(r, depth + 1));
        para.controls.push_back(c);
        para.text.push_back(model::FIELD_CHAR);
        return true;
    }
    case 5:  // field
        if (size > 0) {
            if (size > r.remaining()) return false;
            r.skip(static_cast<int32_t>(size));
        }
        return true;
    case 6:  // bookmark
        r.skip(34);
        return true;
    case 7:  // date format
        r.skip(76);
        return true;
    case 8:  // date code
        r.skip(88);
        return true;
    case 29:  // cross reference
        if (size < 1000000) {
            if (size > r.remaining()) return false;
            r.skip(static_cast<int32_t>(size));
        }
        return true;
    default:
        return true;
    }
    if (obj) {
        para.controls.push_back(obj);
        para.text.push_back(model::OBJECT_CHAR);
    }
    return true;
}

// [한글] 개체 배치: 기준(0 글자처럼, 1 문단, 2 쪽, 3 용지), 위치, 크기, 여백, 감싸기(위아래/투명/사각형).
void Hwp3Parser::readPlacement(const std::vector<uint8_t>& info, bool picture, model::ObjectPlacement& p) {
    int32_t refPos = info[8];
    int32_t wrap = info[9];
    int64_t attr = 0;
    // Reference: 0 like a character, 1 paragraph, 2 page, 3 paper.
    int32_t vertRel = 2;
    int32_t horzRel = 3;
    if (refPos == 0) attr |= 0x1;
    if (refPos == 2) {
        vertRel = 1;
        horzRel = 1;
    } else if (refPos == 3) {
        vertRel = 0;
        horzRel = 0;
    }
    // Wrap: 0 top and bottom, 1 transparent (behind text; pictures in front), 2 square.
    int32_t textWrap = wrap == 0 ? 1 : (wrap == 1 ? (picture ? 3 : 2) : 0);
    if (refPos == 0 && textWrap == 0) textWrap = 1;
    if (refPos <= 1) attr |= 1LL << 13;  // kept in the page body with its paragraph
    if (picture && refPos == 1) attr |= 1LL << 14;
    int32_t horz = i16At(info, 10);
    int32_t vert = i16At(info, 12);
    int32_t horzAlign = 0;
    int32_t vertAlign = 0;
    if (horz == -2) horzAlign = 2;
    else if (horz == -3) horzAlign = 1;
    else if (horz >= 0) p.horzOffset = horz * 4;
    if (vert == -2) vertAlign = 2;
    else if (vert == -3) vertAlign = 1;
    else if (vert >= 0) p.vertOffset = vert * 4;
    attr |= static_cast<int64_t>(vertRel) << 3;
    attr |= static_cast<int64_t>(vertAlign) << 5;
    attr |= static_cast<int64_t>(horzRel) << 8;
    attr |= static_cast<int64_t>(horzAlign) << 10;
    attr |= static_cast<int64_t>(textWrap) << 21;
    p.attr = attr;
    p.width = u16At(info, 42) * 4;
    p.height = u16At(info, 44) * 4;
    for (int32_t k = 0; k < 4; k++) p.outerMargin[k] = i16At(info, static_cast<size_t>(18 + 2 * k)) * 4;
}

// [한글] 글상자 계열 개체 (표, 글상자, 수식, 버튼): 칸 정보와 칸마다 문단 목록, 캡션.
std::shared_ptr<Control> Hwp3Parser::readBox(io::ByteReader& r, int32_t depth) {
    std::vector<uint8_t> info = r.readBytes(84);
    int32_t objType = u16At(info, 78);  // 0 table, 1 text box, 2 equation, 3 button
    int32_t cellCount = u16At(info, 80);
    if (cellCount < 0 || cellCount * 27 > r.remaining()) throw HwpException(ErrorCode::CorruptFile, "HWP 3.x box cells run past the data");
    std::vector<uint8_t> cellData = r.readBytes(cellCount * 27);

    auto table = std::make_shared<model::TableControl>();
    readPlacement(info, false, table->placement);
    int32_t pad[4];
    for (int32_t k = 0; k < 4; k++) pad[k] = i16At(info, static_cast<size_t>(34 + 2 * k)) * 4;
    for (int32_t k = 0; k < 4; k++) table->padding[k] = pad[k];
    table->pageBreak = 1;

    // Cells carry their box in hunit; rows and columns come from the distinct edges.
    struct Geo {
        int32_t x0, y0, x1, y1;
    };
    std::vector<Geo> geo;
    std::vector<int32_t> xs;
    std::vector<int32_t> ys;
    for (int32_t i = 0; i < cellCount; i++) {
        size_t o = static_cast<size_t>(i) * 27;
        Geo g;
        g.x0 = u16At(cellData, o + 4) * 4;
        g.y0 = u16At(cellData, o + 6) * 4;
        g.x1 = g.x0 + u16At(cellData, o + 8) * 4;
        g.y1 = g.y0 + u16At(cellData, o + 10) * 4;
        geo.push_back(g);
        xs.push_back(g.x0);
        ys.push_back(g.y0);
    }
    int32_t right = 0;
    int32_t bottom = 0;
    for (const Geo& g : geo) {
        right = std::max(right, g.x1);
        bottom = std::max(bottom, g.y1);
    }
    xs.push_back(right);
    ys.push_back(bottom);
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    // An edge within 40 HWPUNIT of a grid line ends on that line.
    auto edgeIndex = [](const std::vector<int32_t>& v, int32_t pos, int32_t from) {
        for (size_t k = static_cast<size_t>(from) + 1; k < v.size(); k++) {
            if (v[k] >= pos - 40) return static_cast<int32_t>(k);
        }
        return static_cast<int32_t>(v.size()) - 1;
    };
    int32_t cols = std::max<int32_t>(1, static_cast<int32_t>(xs.size()) - 1);
    int32_t rows = std::max<int32_t>(1, static_cast<int32_t>(ys.size()) - 1);

    std::vector<model::TableCell> cells;
    std::vector<std::vector<model::Paragraph>> lists;
    for (int32_t i = 0; i < cellCount; i++) {
        size_t o = static_cast<size_t>(i) * 27;
        const Geo& g = geo[static_cast<size_t>(i)];
        model::TableCell cell;
        cell.col = static_cast<int32_t>(std::lower_bound(xs.begin(), xs.end(), g.x0) - xs.begin());
        cell.row = static_cast<int32_t>(std::lower_bound(ys.begin(), ys.end(), g.y0) - ys.begin());
        cell.colSpan = std::max(1, edgeIndex(xs, g.x1, cell.col) - cell.col);
        cell.rowSpan = std::max(1, edgeIndex(ys, g.y1, cell.row) - cell.row);
        cell.width = g.x1 - g.x0;
        cell.height = g.y1 - g.y0;
        for (int32_t k = 0; k < 4; k++) cell.padding[k] = pad[k];
        int32_t va = cellData[o + 19];
        cell.vertAlign = va == 1 ? 1 : (va == 2 ? 2 : 0);
        model::BorderFill bf;
        bf.left = cellLine(cellData[o + 20]);
        bf.right = cellLine(cellData[o + 21]);
        bf.top = cellLine(cellData[o + 22]);
        bf.bottom = cellLine(cellData[o + 23]);
        int32_t shade = cellData[o + 24];
        if (shade > 0 && shade <= 100) {
            bf.fillType = 1;
            bf.backgroundColor = tint(paletteColor(u16At(cellData, o + 2)), shade);
        }
        int32_t diag = cellData[o + 25] & 3;
        if (diag != 0) {
            bf.diagonal.type = 1;
            bf.diagonal.width = 1;
            if (diag & 1) bf.attr |= 0x2 << 5;  // top-right to bottom-left
            if (diag & 2) bf.attr |= 0x2 << 2;  // top-left to bottom-right
        }
        cell.borderFillId = internBorderFill(bf);
        cells.push_back(cell);
        lists.push_back(readParagraphList(r, depth + 1));
    }
    std::vector<model::Paragraph> caption = readParagraphList(r, depth + 1);

    if (objType == 2) {
        auto eq = std::make_shared<model::EquationControl>();
        eq->placement = table->placement;
        if (!lists.empty()) {
            for (const model::Paragraph& p : lists[0]) {
                if (!eq->script.empty()) eq->script.push_back(u'\n');
                eq->script += p.text;
            }
        }
        eq->fontSize = 1200;
        int32_t base = u16At(info, 76) * 4;
        if (eq->placement.height > 0 && base <= eq->placement.height) {
            eq->baseline = (base * 100 + eq->placement.height / 2) / eq->placement.height;
        }
        return eq;
    }

    // Drop overlapping cells, clip spans to free grid space and fill the holes.
    std::vector<int32_t> order(cells.size());
    for (size_t k = 0; k < order.size(); k++) order[k] = static_cast<int32_t>(k);
    std::stable_sort(order.begin(), order.end(), [&cells](int32_t a, int32_t b) {
        const model::TableCell& ca = cells[static_cast<size_t>(a)];
        const model::TableCell& cb = cells[static_cast<size_t>(b)];
        return ca.row != cb.row ? ca.row < cb.row : ca.col < cb.col;
    });
    std::vector<bool> used(static_cast<size_t>(rows) * static_cast<size_t>(cols), false);
    auto at = [cols](int32_t rr, int32_t cc) { return static_cast<size_t>(rr) * static_cast<size_t>(cols) + static_cast<size_t>(cc); };
    for (int32_t k : order) {
        model::TableCell cell = cells[static_cast<size_t>(k)];
        if (cell.row >= rows || cell.col >= cols || used[at(cell.row, cell.col)]) continue;
        int32_t cs = std::min(cell.colSpan, cols - cell.col);
        for (int32_t c = 1; c < cs; c++) {
            if (used[at(cell.row, cell.col + c)]) {
                cs = c;
                break;
            }
        }
        int32_t rs = std::min(cell.rowSpan, rows - cell.row);
        for (int32_t rr = 1; rr < rs; rr++) {
            bool blocked = false;
            for (int32_t c = 0; c < cs; c++) blocked = blocked || used[at(cell.row + rr, cell.col + c)];
            if (blocked) {
                rs = rr;
                break;
            }
        }
        for (int32_t rr = 0; rr < rs; rr++) {
            for (int32_t c = 0; c < cs; c++) used[at(cell.row + rr, cell.col + c)] = true;
        }
        cell.colSpan = cs;
        cell.rowSpan = rs;
        cell.listIndex = static_cast<int32_t>(table->lists.size());
        table->lists.push_back(std::move(lists[static_cast<size_t>(k)]));
        table->cells.push_back(cell);
    }
    for (int32_t rr = 0; rr < rows; rr++) {
        for (int32_t c = 0; c < cols; c++) {
            if (used[at(rr, c)]) continue;
            model::TableCell filler;
            filler.row = rr;
            filler.col = c;
            filler.width = xs[static_cast<size_t>(c) + 1] - xs[static_cast<size_t>(c)];
            filler.height = ys[static_cast<size_t>(rr) + 1] - ys[static_cast<size_t>(rr)];
            filler.borderFillId = internBorderFill(model::BorderFill());
            filler.listIndex = static_cast<int32_t>(table->lists.size());
            table->lists.push_back(std::vector<model::Paragraph>(1));
            table->cells.push_back(filler);
        }
    }
    std::stable_sort(table->cells.begin(), table->cells.end(), [](const model::TableCell& a, const model::TableCell& b) {
        return a.row != b.row ? a.row < b.row : a.col < b.col;
    });
    table->rows = rows;
    table->cols = cols;
    attachCaption(*table, info, std::move(caption));
    return table;
}

// [한글] 그림 개체: 외부/내장 그림, 그리기 개체 묶음(readDrawing), 캡션.
std::shared_ptr<Control> Hwp3Parser::readPicture(io::ByteReader& r, int32_t depth) {
    std::vector<uint8_t> info = r.readBytes(348);
    int64_t extra = u32At(info, 0);
    if (extra < 0 || extra > r.remaining()) throw HwpException(ErrorCode::CorruptFile, "HWP 3.x picture data runs past the body");
    std::vector<uint8_t> extraData = r.readBytes(static_cast<int32_t>(extra));  // drawing objects or link info
    std::vector<model::Paragraph> caption = readParagraphList(r, depth + 1);
    int32_t type = info[74];              // 0 linked file, 1/2 embedded, 3 drawing
    if (type <= 2) {
        auto pic = std::make_shared<model::PictureControl>();
        readPlacement(info, true, pic->placement);
        std::u16string name = Johab::decodeKchar(info.data() + 83, 256);
        if (!name.empty()) pic->binDataId = pictureId(name);
        // [한글] 밝기, 명암 (-100..100), 효과 (1 회색조, 2 흑백).
        pic->brightness = percentAt(info, 339);
        pic->contrast = percentAt(info, 340);
        pic->effect = info[341] <= 2 ? info[341] : 0;
        attachCaption(*pic, info, std::move(caption));
        return pic;
    }
    auto shape = std::make_shared<model::GenericControl>(ControlKind::Shape, model::ctrlId('$', 'c', 'o', 'n'));
    shape->hasPlacement = true;
    readPlacement(info, true, shape->placement);
    shape->geometry.originalWidth = shape->placement.width;
    shape->geometry.originalHeight = shape->placement.height;
    try {
        readDrawing(extraData, depth, *shape);
    } catch (const HwpException&) {
        // Damaged drawing: keep the objects read so far.
    }
    attachCaption(*shape, info, std::move(caption));
    return shape;
}

// [한글] 그리기 개체 묶음: 머리 뒤에 개체들이 전위 순서로 온다 (묶음은 묶기만 함). 저장된 개수가 빠지는 경우가 있어 끝까지 읽는다.
void Hwp3Parser::readDrawing(const std::vector<uint8_t>& data, int32_t depth, model::GenericControl& frame) {
    // Frame header: length (24, or 645 with hypertext information), z-order, object count, extent.
    io::ByteReader r(data);
    int64_t headLength = r.readU32();
    if (headLength < 24 || headLength > r.remaining()) return;
    r.skip(4);
    int64_t count = r.readU32();
    r.skip(static_cast<int32_t>(headLength) - 8);  // the rest, with any hypertext information
    // Objects follow in preorder; containers only group, their members carry frame positions.
    // The stored count leaves out some members of nested groups, so objects are read to the end.
    (void)count;
    while (r.remaining() >= 48) {
        int64_t length = r.readU32();
        if (length < 44 || length > r.remaining()) return;
        std::vector<uint8_t> h = r.readBytes(static_cast<int32_t>(length));
        // Offsets below are those of the specification minus the 4-byte length.
        int32_t kind = u16At(h, 0);
        int32_t w = static_cast<int32_t>(u32At(h, 12)) * 4;
        int32_t hgt = static_cast<int32_t>(u32At(h, 16)) * 4;
        int32_t absX = static_cast<int32_t>(u32At(h, 20)) * 4;
        int32_t absY = static_cast<int32_t>(u32At(h, 24)) * 4;
        int64_t lineStyle = u32At(h, 44);
        int64_t endArrow = u32At(h, 48);
        int64_t startArrow = u32At(h, 52);
        int64_t lineColor = u32At(h, 56);
        int32_t lineWidth = static_cast<int32_t>(u32At(h, 60)) * 4;
        int64_t faceColor = u32At(h, 64);
        int64_t pattern = u32At(h, 68);  // bits 0-23 hatch kind, 24 hatched, 25 bitmap
        int32_t marginX = static_cast<int32_t>(u32At(h, 76)) * 4;
        int32_t marginY = static_cast<int32_t>(u32At(h, 80)) * 4;
        int64_t options = u32At(h, 84);
        // A shape made into a text box stores its paragraph list first, laid out like the
        // details of a text box (two lengths, the list in the second).
        std::vector<uint8_t> boxText;
        // [한글] 글상자 내용이 개체 머리 안에 들어 있는 문서도 있다: 기본 88바이트 뒤, 그러데이션(비트 16) 28바이트와
        // 그림 무늬(비트 17) 32바이트 다음에 두 길이와 문단 목록이 온다. 머리 길이가 그만큼 될 때만 거기서 읽는다.
        // Some writers keep the text list inside the object header, after the optional gradient and picture parts.
        const size_t gradientAt = 88 + ((options & (1LL << 17)) != 0 ? 32 : 0);
        const size_t bitmapAt = gradientAt + ((options & (1LL << 16)) != 0 ? 28 : 0);
        const size_t inside = bitmapAt + ((options & (1LL << 18)) != 0 ? 278 : 0) + ((options & (1LL << 20)) != 0 ? 3 : 0);
        const bool boxed = (options & (1LL << 19)) != 0;
        if (boxed && h.size() > inside + 8 &&
            static_cast<uint64_t>(u32At(h, inside)) + static_cast<uint64_t>(u32At(h, inside + 4)) + inside + 8 <= h.size()) {
            const size_t from = inside + 8 + static_cast<size_t>(u32At(h, inside));
            boxText.assign(h.begin() + static_cast<std::ptrdiff_t>(from),
                           h.begin() + static_cast<std::ptrdiff_t>(from + static_cast<size_t>(u32At(h, inside + 4))));
        } else if (boxed) {
            r.skip(static_cast<int32_t>(std::min<int64_t>(r.readU32(), r.remaining())));
            boxText = r.readBytes(static_cast<int32_t>(std::min<int64_t>(r.readU32(), r.remaining())));
        }
        std::vector<uint8_t> detail1 = r.readBytes(static_cast<int32_t>(std::min<int64_t>(r.readU32(), r.remaining())));
        std::vector<uint8_t> detail2 = r.readBytes(static_cast<int32_t>(std::min<int64_t>(r.readU32(), r.remaining())));
        if (kind == 0) continue;  // container
        // [한글] 확장된 곡선(종류 10)의 점마다 1바이트인 선 속성은 길이(np×8)에 들지 않은 채 뒤에 올 수 있다. 다음 개체 머리가
        // 그만큼 뒤에서 시작할 때만 읽는다.
        if (kind == 10 && detail1.size() >= 4 && detail2.size() == static_cast<uint64_t>(u32At(detail1, 0)) * 8) {
            const int32_t np = static_cast<int32_t>(u32At(detail1, 0));
            const int32_t here = r.position();
            auto headAt = [&r](int32_t at) {
                if (at + 4 > r.length()) return at == r.length();
                r.seek(at);
                int64_t next = r.readU32();
                return next >= 44 && next <= r.remaining();
            };
            const bool follow = np > 0 && np <= r.remaining() && !headAt(here) && headAt(here + np);
            r.seek(here);
            if (follow) {
                std::vector<uint8_t> kinds = r.readBytes(np);
                detail2.insert(detail2.end(), kinds.begin(), kinds.end());
            }
        }

        auto obj = std::make_shared<model::GenericControl>(ControlKind::Shape, model::ctrlId('$', 'd', 'r', 'w'));
        model::ShapeGeometry& g = obj->geometry;
        g.inGroup = true;
        g.originalWidth = std::max(1, w);
        g.originalHeight = std::max(1, hgt);
        g.matrix[2] = absX;
        g.matrix[5] = absY;
        // Colours with bit 28 set are "none". Outline style 0 solid, 1-4 dashed and dotted kinds.
        const int64_t NO_COLOR = 1LL << 28;
        g.lineType = (lineColor & NO_COLOR) != 0 ? 0 : lineStyle <= 4 ? static_cast<int32_t>(lineStyle) + 1 : 1;
        g.lineColor = static_cast<int32_t>(lineColor & 0xFFFFFF);
        g.lineWidth = std::max(lineWidth, g.lineType != 0 ? 1 : 0);
        // Fill: the face colour, with a hatch (bit 24) over it.
        if ((faceColor & NO_COLOR) == 0 && kind != 1) {
            g.fill.fillType = 1;
            g.fill.backgroundColor = static_cast<int32_t>(faceColor & 0xFFFFFF);
        }
        if ((pattern & (1LL << 24)) != 0 && (pattern & 0xFFFFFF) <= 5 && kind != 1) {
            g.fill.fillType = 1;
            g.fill.patternType = static_cast<int32_t>(pattern & 0xFFFFFF);
            g.fill.patternColor = static_cast<int32_t>(u32At(h, 72) & 0xFFFFFF);
        }
        // Line ends: 1 arrow, 3 square (seen in Hancom output); 2 and 4 taken as diamond and circle.
        static const int32_t ENDS[5] = {0, 1, 4, 6, 5};
        if (startArrow > 0 && startArrow < 5) {
            g.headStyle = ENDS[startArrow];
            g.headSize = 0;
        }
        if (endArrow > 0 && endArrow < 5) {
            g.tailStyle = ENDS[endArrow];
            g.tailSize = 0;
        }
        // Gradient attribute (bit 16) follows the rotation attribute (bit 17, 32 bytes).
        const size_t gradAt = gradientAt;
        if ((options & (1LL << 16)) != 0 && h.size() >= gradAt + 28 && kind != 1) {
            g.fill.fillType = 4;
            g.fill.gradientColors = {static_cast<int32_t>(u32At(h, gradAt) & 0xFFFFFF),
                                     static_cast<int32_t>(u32At(h, gradAt + 4) & 0xFFFFFF)};
            g.fill.gradientType = static_cast<int32_t>(std::max<int64_t>(1, std::min<int64_t>(4, u32At(h, gradAt + 8))));
            g.fill.gradientAngle = static_cast<int32_t>(u32At(h, gradAt + 12) % 360);
            g.fill.gradientCenterX = static_cast<int32_t>(std::min<int64_t>(100, u32At(h, gradAt + 16)));
            g.fill.gradientCenterY = static_cast<int32_t>(std::min<int64_t>(100, u32At(h, gradAt + 20)));
        }
        // [한글] 비트맵 무늬(비트 18, 278바이트): 16 부터 파일 이름 261바이트. 비트 3 이면 개체 크기에 맞춤, 아니면 바둑판.
        if ((options & (1LL << 18)) != 0 && h.size() >= bitmapAt + 278 && kind != 1) {
            std::u16string name = Johab::decodeKchar(h.data() + bitmapAt + 16, 261);
            if (!name.empty()) {
                g.fill.fillType |= 2;
                g.fill.imageBinDataId = pictureId(name);
                g.fill.imageMode = (options & 8) != 0 ? 5 : 0;
                if ((options & (1LL << 20)) != 0) {
                    g.fill.imageBrightness = percentAt(h, bitmapAt + 278);
                    g.fill.imageContrast = percentAt(h, bitmapAt + 279);
                    if (h.size() > bitmapAt + 280 && h[bitmapAt + 280] <= 2) g.fill.imageEffect = h[bitmapAt + 280];
                }
            }
        }
        // Rotation attribute: centre, then three corners of the turned box; ignored when it cannot belong to the object.
        double corner[6] = {0, 0, 0, 0, 0, 0};
        bool turned = (options & (1LL << 17)) != 0 && h.size() >= 120;
        for (size_t k = 0; k < 6 && turned; k++) {
            corner[k] = static_cast<double>(i32At(h, 96 + 4 * k)) * 4;
            const double side = k % 2 == 0 ? w : hgt;
            if (corner[k] < -side - 400 || corner[k] > 2 * side + 400) turned = false;
        }
        if (turned && std::abs((corner[2] - corner[0]) * (corner[5] - corner[3]) - (corner[3] - corner[1]) * (corner[4] - corner[2])) < 1) turned = false;
        int64_t flip = detail1.size() >= 4 ? u32At(detail1, 0) : 0;
        bool flipH = (flip & 1) != 0;
        bool flipV = (flip & 2) != 0;
        switch (kind) {
            case 1:  // line from corner to corner
                g.type = model::ShapeGeometry::LINE;
                g.points = {flipH ? g.originalWidth : 0, flipV ? g.originalHeight : 0,
                            flipH ? 0 : g.originalWidth, flipV ? 0 : g.originalHeight};
                break;
            case 2:
            case 6:
                g.type = model::ShapeGeometry::RECT;
                if ((options & 1) != 0) g.roundRate = 20;
                if ((options & 4) != 0) g.roundRate = 50;
                break;
            case 3:
            case 8: {
                g.type = model::ShapeGeometry::ELLIPSE;
                if (kind != 8) break;
                // Turned or cut ellipse: the first detail holds the two end points of the arc.
                double cx = w / 2.0, cy = hgt / 2.0, ux = cx, uy = 0, vx = 0, vy = cy;
                if (turned) {
                    cx = (corner[0] + corner[4]) / 2;
                    cy = (corner[1] + corner[5]) / 2;
                    ux = (corner[2] - corner[0]) / 2;
                    uy = (corner[3] - corner[1]) / 2;
                    vx = (corner[4] - corner[2]) / 2;
                    vy = (corner[5] - corner[3]) / 2;
                }
                const double det = ux * vy - uy * vx;
                double from = 0, sweep = 2 * PI;
                if (detail1.size() >= 16 && std::abs(det) > 1) {
                    double angle[2];
                    for (size_t k = 0; k < 2; k++) {
                        double px = i32At(detail1, 8 * k) * 4.0 - cx, py = i32At(detail1, 8 * k + 4) * 4.0 - cy;
                        angle[k] = std::atan2((ux * py - uy * px) / det, (px * vy - py * vx) / det);
                    }
                    const bool whole = i32At(detail1, 0) == i32At(detail1, 8) && i32At(detail1, 4) == i32At(detail1, 12);
                    if (!whole) {
                        from = angle[0];
                        sweep = angle[1] - angle[0];
                        while (sweep <= 0) sweep += 2 * PI;
                    }
                }
                const bool cut = sweep < 2 * PI - 1e-6;
                if (!cut && !turned) break;
                g.type = model::ShapeGeometry::POLYGON;
                g.points = arcPoints(cx, cy, ux, uy, vx, vy, from, sweep);
                if (cut && (options & 2) != 0) {  // pie
                    const int32_t x0 = g.points[0], y0 = g.points[1];
                    g.points.insert(g.points.end(), {static_cast<int32_t>(cx), static_cast<int32_t>(cy), x0, y0});
                } else if (cut) {
                    g.fill.fillType = 0;
                } else {
                    g.points[g.points.size() - 2] = g.points[0];
                    g.points[g.points.size() - 1] = g.points[1];
                }
                break;
            }
            case 4:
            case 9: {
                // Quarter ellipse from the top-left to the bottom-right corner, centred bottom-left.
                g.type = model::ShapeGeometry::ARC;
                g.arcType = (options & 2) != 0 ? 1 : 0;
                if (kind == 9 && turned) {
                    // Quarter arc from the first corner to the third, bulging towards the second.
                    const double ox = corner[0] + corner[4] - corner[2], oy = corner[1] + corner[5] - corner[3];
                    g.type = model::ShapeGeometry::POLYGON;
                    g.points = arcPoints(ox, oy, corner[0] - ox, corner[1] - oy, corner[4] - ox, corner[5] - oy, 0, PI / 2);
                    if (g.arcType == 1) {
                        const int32_t x0 = g.points[0], y0 = g.points[1];
                        g.points.insert(g.points.end(), {static_cast<int32_t>(ox), static_cast<int32_t>(oy), x0, y0});
                    } else {
                        g.fill.fillType = 0;
                    }
                    break;
                }
                int32_t cx = flipH ? g.originalWidth : 0;
                int32_t cy = flipV ? 0 : g.originalHeight;
                int32_t ax = cx;
                int32_t ay = flipV ? g.originalHeight : 0;
                int32_t bx = flipH ? 0 : g.originalWidth;
                int32_t by = cy;
                // The arc runs clockwise from the first axis point to the second.
                if (flipH != flipV) g.points = {cx, cy, bx, by, ax, ay};
                else g.points = {cx, cy, ax, ay, bx, by};
                break;
            }
            case 5:
            case 7:
            case 10: {
                g.type = kind == 5 ? model::ShapeGeometry::POLYGON : model::ShapeGeometry::CURVE;
                int64_t n = detail1.size() >= 4 ? u32At(detail1, 0) : 0;
                for (int64_t i = 0; i < n && static_cast<size_t>(i * 8 + 8) <= detail2.size(); i++) {
                    g.points.push_back(static_cast<int32_t>(static_cast<int32_t>(u32At(detail2, static_cast<size_t>(i * 8)))) * 4);
                    g.points.push_back(static_cast<int32_t>(static_cast<int32_t>(u32At(detail2, static_cast<size_t>(i * 8 + 4)))) * 4);
                }
                const size_t count = g.points.size() / 2;
                // Kind 7 is curved throughout; kind 10 has a byte for each point (0 = straight to the next).
                for (size_t k = 0; kind != 5 && k < count; k++) {
                    const size_t at = static_cast<size_t>(n) * 8 + k;
                    g.segmentTypes.push_back(kind == 7 || at >= detail2.size() || detail2[at] != 0 ? 1 : 0);
                }
                bool closed = (options & 32) != 0;
                if (closed && g.points.size() >= 4) {
                    g.points.push_back(g.points[0]);
                    g.points.push_back(g.points[1]);
                }
                if (kind != 5 && !closed) g.fill.fillType = 0;  // open curves are not filled
                break;
            }
            default:
                continue;
        }
        if ((kind == 6 || !boxText.empty()) && depth < MAX_DEPTH) {
            // Text box: the paragraph list is stored in the second detail.
            io::ByteReader lr(kind == 6 ? detail2 : boxText);
            obj->lists.push_back(readParagraphList(lr, depth + 1));
            obj->textMargin[0] = obj->textMargin[1] = marginX;
            obj->textMargin[2] = obj->textMargin[3] = marginY;
            if ((options & 16) != 0) obj->textVertAlign = 1;
        }
        frame.children.push_back(obj);
    }
}

// [한글] 선 개체 (시작·끝 점, 굵기, 종류).
std::shared_ptr<Control> Hwp3Parser::readLine(io::ByteReader& r) {
    std::vector<uint8_t> info = r.readBytes(84);
    auto line = std::make_shared<model::GenericControl>(ControlKind::Shape, model::ctrlId('$', 'l', 'i', 'n'));
    line->hasPlacement = true;
    readPlacement(info, true, line->placement);
    // Lines do not push text aside.
    if (!line->placement.treatAsChar()) line->placement.attr = (line->placement.attr & ~(7LL << 21)) | (3LL << 21);
    model::ShapeGeometry& g = line->geometry;
    g.type = model::ShapeGeometry::LINE;
    g.originalWidth = line->placement.width;
    g.originalHeight = line->placement.height;
    for (int32_t k = 0; k < 4; k++) g.points.push_back(i16At(info, static_cast<size_t>(70 + 2 * k)) * 4);
    int32_t thickness = u16At(info, 78);
    g.lineWidth = thickness * 4;
    g.lineType = 1;
    int32_t color = u16At(info, 82);
    g.lineColor = color < 8 ? paletteColor(color) : 0;
    return line;
}

} // namespace hwp3
} // namespace hwpimg
