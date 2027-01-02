// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/hwpx/HwpxParser.h"

#include "hwpimg/model/ShapeMath.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/io/ZipReader.h"
#include "hwpimg/crypto/OdfCrypto.h"


namespace hwpimg {
namespace hwpx {

using model::Control;
using model::ControlKind;
using xml::XmlElement;

namespace {

const char* LANG_NAMES[model::LANG_COUNT] = {"hangul", "latin", "hanja", "japanese", "other", "symbol", "user"};
const char* FONTFACE_LANGS[model::LANG_COUNT] = {"HANGUL", "LATIN", "HANJA", "JAPANESE", "OTHER", "SYMBOL", "USER"};
const double BORDER_WIDTHS_MM[16] = {0.1, 0.12, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5,
                                     0.6, 0.7,  1.0,  1.5, 2.0, 3.0, 4.0, 5.0};

/// "#RRGGBB" / "#AARRGGBB" -> HWP COLORREF 0x00BBGGRR; "none" -> -1.
// [한글] HWPX 파서 (ZIP 패키지 안의 XML: Contents/header.xml, section*.xml, BinData). '#RRGGBB' 색을 HWP 색 값으로 (없으면 fallback).
int32_t parseColor(const std::string& s, int32_t fallback) {
    if (s.empty()) return fallback;
    if (s == "none") return -1;
    if (s[0] != '#') return fallback;
    unsigned long v = std::strtoul(s.c_str() + 1, nullptr, 16);
    int32_t r;
    int32_t g;
    int32_t b;
    if (s.size() == 9) {
        if ((v >> 24) == 0xFF) return -1; // fully transparent
        r = static_cast<int32_t>((v >> 16) & 0xFF);
        g = static_cast<int32_t>((v >> 8) & 0xFF);
        b = static_cast<int32_t>(v & 0xFF);
    } else {
        r = static_cast<int32_t>((v >> 16) & 0xFF);
        g = static_cast<int32_t>((v >> 8) & 0xFF);
        b = static_cast<int32_t>(v & 0xFF);
    }
    return r | (g << 8) | (b << 16);
}

// [한글] 테두리 종류 이름(SOLID, DASH ...)을 번호로.
int32_t borderType(const std::string& s) {
    // HWPX 의 DOT 은 한글의 2번 선(긴 토막), DASH 는 3번 선(점)이다 (같은 문서의 HWP 와 HWPX 에서 확인).
    // HWPX writes line 2 (long strokes) as DOT and line 3 (dots) as DASH.
    static const char* names[] = {"NONE", "SOLID", "DOT", "DASH", "DASH_DOT", "DASH_DOT_DOT", "LONG_DASH", "CIRCLE",
                                  "DOUBLE_SLIM", "SLIM_THICK", "THICK_SLIM", "SLIM_THICK_SLIM", "WAVE", "DOUBLE_WAVE",
                                  "THICK_3D", "THICK_3D_REVERS", "3D", "3D_REVERS"};
    for (int32_t i = 0; i < 18; i++) {
        if (s == names[i]) return i;
    }
    return s.empty() ? 0 : 1;
}

// [한글] '0.12 mm' 같은 굵기를 굵기 번호로 (가장 가까운 값).
int32_t borderWidth(const std::string& s) {
    double mm = std::strtod(s.c_str(), nullptr);
    int32_t best = 0;
    double bestDiff = 1e9;
    for (int32_t i = 0; i < 16; i++) {
        double d = mm > BORDER_WIDTHS_MM[i] ? mm - BORDER_WIDTHS_MM[i] : BORDER_WIDTHS_MM[i] - mm;
        if (d < bestDiff) {
            bestDiff = d;
            best = i;
        }
    }
    return best;
}

// [한글] 이름 목록에서의 번호 (없으면 fallback).
int32_t indexOf(const std::string& v, const char* const* names, int32_t count, int32_t fallback) {
    for (int32_t i = 0; i < count; i++) {
        if (v == names[i]) return i;
    }
    return fallback;
}

// [한글] UTF-8 → UTF-16.
std::u16string toU16(const std::string& s) {
    return io::FileUtil::utf8ToUtf16(s);
}

// [한글] 경로의 폴더/확장자.
std::string dirOf(const std::string& path) {
    size_t slash = path.rfind('/');
    return slash == std::string::npos ? "" : path.substr(0, slash + 1);
}

std::string extensionOf(const std::string& path) {
    size_t dot = path.rfind('.');
    return dot == std::string::npos ? "" : path.substr(dot + 1);
}

template <typename T>
// [한글] 벡터의 index 자리에 넣는다 (필요하면 늘림; ID 순서가 뒤섞인 파일 대비).
void putAt(std::vector<T>& v, int32_t index, const T& item) {
    if (index < 0 || index > 100000) return;
    if (static_cast<int32_t>(v.size()) <= index) v.resize(static_cast<size_t>(index) + 1);
    v[index] = item;
}

// Number shapes in OWPML order (paraHead numFormat, pageNum formatType).
// [한글] 번호 모양 이름 (문단 번호 numFormat, 쪽 번호 formatType 공용).
const char* const NUMBER_FORMATS[17] = {"DIGIT", "CIRCLED_DIGIT", "ROMAN_CAPITAL", "ROMAN_SMALL", "LATIN_CAPITAL",
                                        "LATIN_SMALL", "CIRCLED_LATIN_CAPITAL", "CIRCLED_LATIN_SMALL",
                                        "HANGUL_SYLLABLE", "CIRCLED_HANGUL_SYLLABLE", "HANGUL_JAMO",
                                        "CIRCLED_HANGUL_JAMO", "HANGUL_PHONETIC", "IDEOGRAPH", "CIRCLED_IDEOGRAPH",
                                        "DECAGON_CIRCLE", "DECAGON_CIRCLE_HANJA"};

/// Number format by name; footnotes and endnotes also have 0x80 (four symbols in turn) and 0x81 (the user's character).
// [한글] 번호 모양 이름을 HWP 5.0 의 값(규격 표 134)으로.
int32_t numberFormat(const std::string& name) {
    if (name == "SYMBOL") return 0x80;
    if (name == "USER_CHAR") return 0x81;
    return indexOf(name, NUMBER_FORMATS, 17, 0);
}

// [한글] 테두리/글자 선 종류를 HWP 5.0 의 값(규격 표 25: 0 실선 ... 12 물결 이중선)으로.
int32_t lineShape(const std::string& name) {
    static const char* names[13] = {"SOLID", "DOT", "DASH", "DASH_DOT", "DASH_DOT_DOT", "LONG_DASH", "CIRCLE",
                                    "DOUBLE_SLIM", "SLIM_THICK", "THICK_SLIM", "SLIM_THICK_SLIM", "WAVE", "DOUBLEWAVE"};
    return indexOf(name, names, 13, 0);
}

// <hh:paraHead> of a numbering level or bullet.
// [한글] 번호/글머리표 수준 하나의 머리 정보.
void readParaHead(const XmlElement& h, model::ParaHead& head) {
    static const char* aligns[3] = {"LEFT", "CENTER", "RIGHT"};
    head.align = indexOf(h.attr("align"), aligns, 3, 0);
    head.useInstWidth = h.attr("useInstWidth") != "0";
    head.autoIndent = h.attr("autoIndent") != "0";
    head.widthAdjust = h.attrInt("widthAdjust", 0);
    head.textOffsetPercent = h.attr("textOffsetType") != "HWPUNIT";
    head.textOffset = h.attrInt("textOffset", 50);
    // [한글] 길이로 적은 간격은 HWPX 의 다른 옛 길이 값처럼 두 배로 적혀 있다 (g193 의 한컴 PDF: 1000 이 5pt).
    // A distance is written doubled, like the other old HWPX lengths.
    if (!head.textOffsetPercent) head.textOffset /= 2;
    int64_t cs = h.attrLong("charPrIDRef", -1);
    head.charShapeId = cs < 0 || cs >= 0xFFFFFFFFLL ? -1 : static_cast<int32_t>(cs);
    head.numberFormat = indexOf(h.attr("numFormat"), NUMBER_FORMATS, 17, 0);
    head.start = h.attrInt("start", 1);
}

} // namespace

// [한글] ZIP 이고 Contents/header.xml 이나 Contents/content.hpf 가 있는지.
bool HwpxParser::isHwpx(const std::vector<uint8_t>& data) {
    if (!io::ZipReader::isZip(data)) return false;
    try {
        io::ZipReader zip(data);
        return zip.has("Contents/header.xml") || zip.has("Contents/content.hpf");
    } catch (const HwpException&) {
        return false;
    }
}

// [한글] HWPX 를 공통 문서 모델로 읽는다: 매니페스트로 구역 순서를 정하고 header.xml(모양 표), 구역들, 그림을 읽는다.
// 암호 패키지는 암호로 부분을 복호화한다 (없으면 Encrypted, 틀리면 WrongPassword).
// 깨진 패키지는 읽은 데까지 쓰고 damaged 를 켠다. 구역이 없으면 CorruptFile.
std::unique_ptr<model::Document> HwpxParser::parse(const std::vector<uint8_t>& data, const std::string& password) {
    io::ZipReader zip(data);
    auto doc = std::unique_ptr<model::Document>(new model::Document());
    doc->format = model::SourceFormat::Hwpx;
    HwpxParser p(zip, *doc);

    // Password-protected packages list their encrypted parts in META-INF/manifest.xml.
    if (zip.has("META-INF/manifest.xml")) {
        std::vector<crypto::OdfCrypto::Entry> entries = crypto::OdfCrypto::readManifest(zip.read("META-INF/manifest.xml"));
        if (!entries.empty() && password.empty()) {
            throw HwpException(ErrorCode::Encrypted, "This HWPX document needs a password");
        }
        for (const crypto::OdfCrypto::Entry& e : entries) {
            if (!zip.has(e.path)) continue;
            zip.replace(e.path, crypto::OdfCrypto::decrypt(e, password, zip.read(e.path)));
        }
    }

    if (zip.has("version.xml")) {
        try {
            std::shared_ptr<XmlElement> v = p.readXml("version.xml");
            doc->version = v->attr("major") + "." + v->attr("minor") + "." + v->attr("micro") + "." + v->attr("buildNumber");
            const std::string xml = v->attr("xmlVersion");
            p.oldUnits_ = !xml.empty() && xml < "1.4";
        } catch (const HwpException&) {
            doc->damaged = true;
        }
    }

    std::vector<std::string> sections;
    try {
        sections = p.readManifest();
    } catch (const HwpException&) {
        doc->damaged = true;
    }
    if (sections.empty()) {
        // No usable manifest: take the section parts in order.
        for (int32_t i = 0; zip.has("Contents/section" + std::to_string(i) + ".xml"); i++) {
            sections.push_back("Contents/section" + std::to_string(i) + ".xml");
        }
    }
    if (!zip.has("Contents/header.xml")) {
        if (!zip.damaged()) throw HwpException(ErrorCode::CorruptFile, "HWPX header.xml missing");
        doc->damaged = true;  // render the text with default shapes
    } else {
        try {
            p.parseHeader(*p.readXml("Contents/header.xml"));
        } catch (const HwpException& e) {
            if (e.code() == ErrorCode::WrongPassword) throw;
            doc->damaged = true;
        }
    }
    for (const std::string& path : sections) {
        model::Section section;
        try {
            p.parseSection(*p.readXml(path), section);
        } catch (const HwpException& e) {
            if (e.code() == ErrorCode::WrongPassword) throw;
            doc->damaged = true;
            if (section.paragraphs.empty()) continue;
        }
        doc->sections.push_back(std::move(section));
    }
    if (zip.damaged()) doc->damaged = true;
    if (doc->sections.empty()) {
        throw HwpException(ErrorCode::CorruptFile, "HWPX has no sections");
    }
    model::finishSections(*doc);
    return doc;
}

// [한글] 패키지 안 XML 하나를 (필요하면 복호화해) 읽는다. 깨졌으면 복구 파싱.
std::shared_ptr<XmlElement> HwpxParser::readXml(const std::string& path) {
    bool complete = true;
    std::vector<uint8_t> bytes = zip_.readSalvage(path, complete);
    bool damaged = false;
    std::shared_ptr<XmlElement> root = xml::XmlParser::parseSalvage(bytes, damaged);
    if (!complete || damaged) doc_.damaged = true;
    return root;
}

// [한글] content.hpf 의 spine 순서로 구역 파일 경로들 (매니페스트의 그림 파일도 이때 읽음). 매니페스트가 없으면 구역 파일을 이름 순서로.
std::vector<std::string> HwpxParser::readManifest() {
    std::vector<std::string> sections;
    const std::string hpf = "Contents/content.hpf";
    if (zip_.has(hpf)) {
        std::shared_ptr<XmlElement> root = readXml(hpf);
        const XmlElement* manifest = root->find("manifest");
        const XmlElement* spine = root->find("spine");
        if (manifest != nullptr) {
            for (const XmlElement* item : manifest->childrenNamed("item")) {
                std::string id = item->attr("id");
                std::string href = item->attr("href");
                // Hrefs are relative to the package root in practice; fall back to the hpf folder.
                if (!zip_.has(href) && zip_.has(dirOf(hpf) + href)) href = dirOf(hpf) + href;
                manifest_[id] = href;
                if (href.compare(0, 8, "BinData/") == 0) {
                    model::BinDataItem b;
                    b.type = model::BinDataType::Embedding;
                    b.id = static_cast<int32_t>(doc_.docInfo.binData.size()) + 1;
                    b.extension = toU16(extensionOf(href));
                    if (zip_.has(href)) {
                        try {
                            b.data = zip_.read(href);
                        } catch (const HwpException&) {
                            doc_.damaged = true;  // a damaged picture is left out
                        }
                    }
                    binDataIds_[id] = b.id;
                    doc_.docInfo.binData.push_back(b);
                }
            }
        }
        if (spine != nullptr) {
            for (const XmlElement* ref : spine->childrenNamed("itemref")) {
                auto it = manifest_.find(ref->attr("idref"));
                if (it == manifest_.end()) continue;
                const std::string& href = it->second;
                size_t slash = href.rfind('/');
                std::string file = slash == std::string::npos ? href : href.substr(slash + 1);
                if (file.compare(0, 7, "section") == 0 && zip_.has(href)) sections.push_back(href);
            }
        }
    }
    if (sections.empty()) {
        for (int32_t i = 0;; i++) {
            std::string path = "Contents/section" + std::to_string(i) + ".xml";
            if (!zip_.has(path)) break;
            sections.push_back(path);
        }
    }
    return sections;
}

// ----------------------------------------------------------------- header

// [한글] header.xml: 글꼴, 테두리/배경, 글자 모양, 탭, 번호, 글머리표, 문단 모양, 스타일, 시작 번호.
void HwpxParser::parseHeader(const XmlElement& head) {
    if (const XmlElement* list = head.find("trackChanges")) {
        for (const XmlElement* t : list->childrenNamed("trackChange")) {
            if (t->attr("type") == "Delete" && t->attr("hide") == "1") hiddenChanges_.insert(t->attr("id"));
        }
    }
    model::DocInfo& info = doc_.docInfo;
    if (const XmlElement* begin = head.find("beginNum")) {
        static const char* names[6] = {"page", "footnote", "endnote", "pic", "tbl", "equation"};
        for (int32_t i = 0; i < 6; i++) info.beginNumbers[i] = begin->attrInt(names[i], 1);
    }
    const XmlElement* refList = head.find("refList");
    if (refList == nullptr) return;

    if (const XmlElement* faces = refList->child("fontfaces")) {
        for (const XmlElement* ff : faces->childrenNamed("fontface")) {
            int32_t lang = indexOf(ff->attr("lang"), FONTFACE_LANGS, model::LANG_COUNT, -1);
            if (lang < 0) continue;
            for (const XmlElement* f : ff->childrenNamed("font")) {
                model::FaceName fn;
                fn.name = toU16(f->attr("face"));
                fn.type = f->attr("type") == "HFT" ? 2 : f->attr("type") == "TTF" ? 1 : 0;
                if (const XmlElement* sub = f->child("substFont")) fn.substituteName = toU16(sub->attr("face"));
                putAt(info.faceNames[lang], f->attrInt("id", 0), fn);
            }
        }
    }

    if (const XmlElement* bfs = refList->child("borderFills")) {
        for (const XmlElement* b : bfs->childrenNamed("borderFill")) {
            model::BorderFill bf;
            const char* sides[4] = {"leftBorder", "rightBorder", "topBorder", "bottomBorder"};
            model::BorderLine* lines[4] = {&bf.left, &bf.right, &bf.top, &bf.bottom};
            for (int32_t i = 0; i < 4; i++) {
                if (const XmlElement* s = b->child(sides[i])) {
                    lines[i]->type = borderType(s->attr("type"));
                    lines[i]->width = borderWidth(s->attr("width"));
                    lines[i]->color = parseColor(s->attr("color"), 0);
                }
            }
            if (const XmlElement* sl = b->child("slash")) {
                if (!sl->attr("type").empty() && sl->attr("type") != "NONE") bf.attr |= 2 << 2;
            }
            if (const XmlElement* bs = b->child("backSlash")) {
                if (!bs->attr("type").empty() && bs->attr("type") != "NONE") bf.attr |= 2 << 5;
            }
            if (const XmlElement* d = b->child("diagonal")) {
                bf.diagonal.type = borderType(d->attr("type"));
                bf.diagonal.width = borderWidth(d->attr("width"));
                bf.diagonal.color = parseColor(d->attr("color"), 0);
            }
            int32_t alpha = 0;
            parseFill(*b, bf, alpha);
            // HWPX borderFill ids are 1-based like HWP references; store at id - 1.
            putAt(info.borderFills, b->attrInt("id", 1) - 1, bf);
        }
    }

    if (const XmlElement* tps = refList->child("tabProperties")) {
        static const char* tabTypes[4] = {"LEFT", "RIGHT", "CENTER", "DECIMAL"};
        for (const XmlElement* t : tps->childrenNamed("tabPr")) {
            model::TabDef td;
            td.autoTabLeft = t->attrInt("autoTabLeft", 0) != 0;
            td.autoTabRight = t->attrInt("autoTabRight", 0) != 0;
            for (const auto& c : t->children) {
                const XmlElement* item = nullptr;
                bool doubled = false;
                if (c->is("tabItem")) {
                    item = c.get();
                    doubled = item->attr("unit") != "HWPUNIT";
                } else if (c->is("switch")) {
                    // <hp:case> (HwpUnitChar) holds HWPUNIT, <hp:default> doubled values.
                    if (const XmlElement* cs = c->child("case")) item = cs->child("tabItem");
                    if (item == nullptr) {
                        if (const XmlElement* d = c->child("default")) item = d->child("tabItem");
                        doubled = true;
                    }
                }
                if (item == nullptr) continue;
                model::TabStop stop;
                stop.position = item->attrInt("pos", 0) / (doubled ? 2 : 1);
                stop.type = indexOf(item->attr("type"), tabTypes, 4, 0);
                std::string leader = item->attr("leader");
                stop.leader = leader.empty() ? 0 : borderType(leader);
                td.stops.push_back(stop);
            }
            putAt(info.tabDefs, t->attrInt("id", 0), td);
        }
    }

    if (const XmlElement* cps = refList->child("charProperties")) {
        for (const XmlElement* c : cps->childrenNamed("charPr")) {
            model::CharShape cs;
            cs.baseSize = c->attrInt("height", 1000);
            // [한글] 한컴의 글자 크기 상한(4096pt)을 넘는 값은 깨진 값이다. 그대로 쓰면 쪽이 수만 개로 늘어난다.
            // A size beyond the 4096 pt Hancom allows is a damaged value and would open thousands of pages.
            if (cs.baseSize > 409600) cs.baseSize = 1000;
            cs.textColor = parseColor(c->attr("textColor"), 0);
            cs.shadeColor = parseColor(c->attr("shadeColor"), -1);
            cs.borderFillId = c->attrInt("borderFillIDRef", 0);
            const char* tables[5] = {"fontRef", "ratio", "spacing", "relSz", "offset"};
            int32_t* targets[5] = {cs.faceIds, cs.ratios, cs.spacings, cs.relSizes, cs.offsets};
            int32_t defaults[5] = {0, 100, 0, 100, 0};
            for (int32_t t = 0; t < 5; t++) {
                const XmlElement* e = c->child(tables[t]);
                for (int32_t l = 0; l < model::LANG_COUNT; l++) {
                    targets[t][l] = e != nullptr ? e->attrInt(LANG_NAMES[l], defaults[t]) : defaults[t];
                }
            }
            int64_t attr = 0;
            if (c->child("italic") != nullptr) attr |= 0x1;
            if (c->child("bold") != nullptr) attr |= 0x2;
            if (const XmlElement* u = c->child("underline")) {
                std::string type = u->attr("type");
                if (type == "BOTTOM") attr |= 1LL << 2;
                else if (type == "CENTER") attr |= 2LL << 2;
                else if (type == "TOP") attr |= 3LL << 2;
                attr |= static_cast<int64_t>(lineShape(u->attr("shape"))) << 4;
                cs.underlineColor = parseColor(u->attr("color"), 0);
            }
            if (const XmlElement* s = c->child("strikeout")) {
                std::string shape = s->attr("shape");
                if (!shape.empty() && shape != "NONE" && shape != "3D") {
                    attr |= 1LL << 18;
                    attr |= static_cast<int64_t>(lineShape(shape)) << 26;
                }
                cs.strikeColor = parseColor(s->attr("color"), 0);
            }
            {
                // [한글] 강조점: HWP 글자 모양 비트 21-24 와 같은 번호로 넣는다.
                static const char* marks[13] = {"NONE", "DOT_ABOVE", "RING_ABOVE", "CARON", "TILDE", "SIDE", "COLON",
                                                "GRAVE_ACCENT", "ACUTE_ACCENT", "CIRCUMFLEX", "MACRON", "HOOK_ABOVE",
                                                "DOT_BELOW"};
                int64_t mark = indexOf(c->attr("symMark"), marks, 13, 0);
                attr |= mark << 21;
            }
            // [한글] 외곽선(8~10), 그림자(11~12), 양각(13), 음각(14)도 HWP 5.0 의 비트 자리에 둔다 (규격 표 35).
            if (const XmlElement* o = c->child("outline")) {
                static const char* kinds[7] = {"NONE", "SOLID", "DOT", "THICK", "DASH", "DASH_DOT", "DASH_DOT_DOT"};
                attr |= static_cast<int64_t>(indexOf(o->attr("type"), kinds, 7, 0)) << 8;
            }
            if (const XmlElement* sh = c->child("shadow")) {
                const std::string type = sh->attr("type");
                attr |= (type == "DROP" ? 1LL : type == "CONTINUOUS" || type == "CONT" ? 2LL : 0LL) << 11;
                cs.shadowColor = parseColor(sh->attr("color"), 0xB2B2B2);
                cs.shadowX = sh->attrInt("offsetX", 10);
                cs.shadowY = sh->attrInt("offsetY", 10);
            }
            if (c->child("emboss") != nullptr) attr |= 1LL << 13;
            if (c->child("engrave") != nullptr) attr |= 1LL << 14;
            if (c->child("supscript") != nullptr) attr |= 1LL << 15;
            if (c->child("subscript") != nullptr) attr |= 1LL << 16;
            // [한글] 글꼴에 어울리는 빈칸(HWP 글자 모양 비트 25)과 커닝(비트 30)도 같은 비트에 둔다.
            if (c->attr("useFontSpace") == "1") attr |= 1LL << 25;
            if (c->attr("useKerning") == "1") attr |= 1LL << 30;
            cs.attr = attr;
            putAt(info.charShapes, c->attrInt("id", 0), cs);
        }
    }

    if (const XmlElement* pps = refList->child("paraProperties")) {
        int32_t baseSize = 1000;  // 바탕글 글자 크기
        if (const XmlElement* styles = refList->child("styles")) {
            for (const XmlElement* st : styles->childrenNamed("style")) {
                if (st->attrInt("id", -1) != 0) continue;
                const size_t id = static_cast<size_t>(std::max(0, st->attrInt("charPrIDRef", 0)));
                if (id < info.charShapes.size()) baseSize = info.charShapes[id].baseSize;
            }
        }
        static const char* aligns[6] = {"JUSTIFY", "LEFT", "RIGHT", "CENTER", "DISTRIBUTE", "DISTRIBUTE_SPACE"};
        static const char* spacingTypes[4] = {"PERCENT", "FIXED", "BETWEEN_LINES", "AT_LEAST"};
        for (const XmlElement* p : pps->childrenNamed("paraPr")) {
            model::ParaShape ps;
            int32_t align = 0;
            if (const XmlElement* a = p->child("align")) align = indexOf(a->attr("horizontal"), aligns, 6, 0);
            ps.attr1 = static_cast<int64_t>(align) << 2;
            // [한글] 문단 세로 정렬(글꼴 기준·위·가운데·아래)도 HWP 5.0 의 비트 20-21 에 둔다.
            // Vertical alignment of the characters in a line, at its HWP 5.0 bits.
            static const char* vertical[4] = {"BASELINE", "TOP", "CENTER", "BOTTOM"};
            if (const XmlElement* a = p->child("align")) ps.attr1 |= static_cast<int64_t>(indexOf(a->attr("vertical"), vertical, 4, 0)) << 20;
            ps.tabDefId = p->attrInt("tabPrIDRef", 0);
            // [한글] 줄 나눔 기준과 공백 최소값을 HWP 5.0 의 속성 비트와 같은 자리에 넣는다.
            // 같은 문서를 HWP 와 HWPX 로 저장한 쌍(공개 표본 1만여 문단)에서 확인한 대응:
            //  - 라틴 문자(breakLatinWord): KEEP_WORD 0, HYPHENATION 1, BREAK_WORD 2 (비트 5-6)
            //  - 그 밖의 문자(breakNonLatinWord): KEEP_WORD 1, BREAK_WORD 0 (비트 7)
            //  - condense(공백 최소값 %): 비트 9-15
            // Line-break units and the minimum space, at the bits HWP 5.0 uses for them (mapping
            // checked on documents saved in both formats).
            if (const XmlElement* b = p->child("breakSetting")) {
                std::string latin = b->attr("breakLatinWord");
                int64_t latinUnit = latin == "HYPHENATION" ? 1 : latin == "BREAK_WORD" ? 2 : 0;
                int64_t otherUnit = b->attr("breakNonLatinWord") == "BREAK_WORD" ? 0 : 1;
                ps.attr1 |= (latinUnit << 5) | (otherUnit << 7);
                // [한글] 쪽 나눔 설정은 HWP 5.0 과 같은 비트에 둔다: 외톨이줄 보호 16, 다음 문단과 함께 17,
                // 문단 보호 18, 문단 앞에서 항상 쪽 나눔 19. Page-break settings at their HWP 5.0 bits.
                if (b->attr("widowOrphan") == "1") ps.attr1 |= 1LL << 16;
                if (b->attr("keepWithNext") == "1") ps.attr1 |= 1LL << 17;
                if (b->attr("keepLines") == "1") ps.attr1 |= 1LL << 18;
                if (b->attr("pageBreakBefore") == "1") ps.attr1 |= 1LL << 19;
                // [한글] 한 줄로 입력: 속성2 비트 0-1 (표 45). Keep on one line: bits 0-1 of attribute 2.
                if (b->attr("lineWrap") == "SQUEEZE") ps.attr2 |= 1;
            }
            ps.attr1 |= static_cast<int64_t>(std::max(0, std::min(127, p->attrInt("condense", 0)))) << 9;
            // [한글] 편집 용지의 줄 격자 사용: HWP 5.0 의 8번 비트. Snap to the line grid (bit 8).
            if (p->attr("snapToGrid") == "1") ps.attr1 |= 1LL << 8;
            // The first <margin>/<lineSpacing> found is the <hp:case> branch (HWPUNIT values).
            // [한글] 여백과 줄 간격은 <hp:switch> 안의 HwpUnitChar 값이 HWPUNIT 이고, switch 없이 바로 적힌 값은 옛 형식
            // (xmlVersion 1.4 미만)에서만 HWP 5 처럼 두 배 값이다 (저장된 줄 너비와 한컴 PDF로 확인, n014 문서). 1.4 부터는
            // 적힌 그대로다 (한컴 2020 PDF로 확인).
            // Values written directly in <hh:paraPr>, outside <hp:switch>, are doubled as in HWP 5 in files
            // older than xmlVersion 1.4 only.
            // [한글] 옛 형식에서 switch 안의 두 값이 어긋나면 한컴은 기본 분기(두 배 값)를 읽는다 (issue8474의 한컴 2020 PDF).
            // In those old files Hancom reads the default branch (doubled values) of a switch.
            const XmlElement* branches = p->child("switch");
            const XmlElement* fallback = oldUnits_ && branches != nullptr ? branches->child("default") : nullptr;
            const bool doubled = oldUnits_ && (p->child("margin") != nullptr || (fallback != nullptr && fallback->child("margin") != nullptr));
            const int32_t marginScale = doubled ? 2 : 1;
            const XmlElement* margins = fallback != nullptr && fallback->child("margin") != nullptr ? fallback->child("margin") : p->find("margin");
            // [한글] 단위가 CHAR(글자)인 값은 1/100 글자이고, 한 글자는 바탕글(첫 스타일) 글자 크기의 반이다 (issue7816의 한컴 2020 PDF:
            // 바탕글 10pt에서 500은 25pt, 20pt에서는 50pt).
            // Values in CHAR units are hundredths of a character half as wide as the size of the first style.
            auto length = [&](const XmlElement& e) {
                const int32_t v = e.attrInt("value", 0);
                if (e.attr("unit") != "CHAR") return v;
                return static_cast<int32_t>(static_cast<int64_t>(v) * baseSize / 200);
            };
            if (const XmlElement* m = margins) {
                if (const XmlElement* e = m->child("intent")) ps.indent = length(*e);
                if (const XmlElement* e = m->child("left")) ps.leftMargin = length(*e);
                if (const XmlElement* e = m->child("right")) ps.rightMargin = length(*e);
                if (const XmlElement* e = m->child("prev")) ps.spacingBefore = length(*e);
                if (const XmlElement* e = m->child("next")) ps.spacingAfter = length(*e);
                ps.indent /= marginScale;
                ps.leftMargin /= marginScale;
                ps.rightMargin /= marginScale;
                ps.spacingBefore /= marginScale;
                ps.spacingAfter /= marginScale;
            }
            if (const XmlElement* ls = p->find("lineSpacing")) {
                std::string type = ls->attr("type");
                if (type == "SPACE_ONLY" || type == "SPACEONLY") type = "BETWEEN_LINES";
                ps.lineSpacingType = static_cast<model::LineSpacingType>(indexOf(type, spacingTypes, 4, 0));
                ps.lineSpacing = ls->attrInt("value", 160);
                if (ps.lineSpacingType != model::LineSpacingType::Percent && oldUnits_ && p->child("lineSpacing") != nullptr) ps.lineSpacing /= 2;
            }
            if (const XmlElement* b = p->child("border")) {
                ps.borderFillId = b->attrInt("borderFillIDRef", 0);
                ps.borderSpacing[0] = b->attrInt("offsetLeft", 0);
                ps.borderSpacing[1] = b->attrInt("offsetRight", 0);
                ps.borderSpacing[2] = b->attrInt("offsetTop", 0);
                ps.borderSpacing[3] = b->attrInt("offsetBottom", 0);
            }
            if (const XmlElement* h = p->child("heading")) {
                static const char* headings[4] = {"NONE", "OUTLINE", "NUMBER", "BULLET"};
                int64_t type = indexOf(h->attr("type"), headings, 4, 0);
                int64_t level = std::max(0, std::min(7, h->attrInt("level", 0)));
                ps.attr1 |= (type << 23) | (level << 25);
                ps.numberingId = h->attrInt("idRef", 0);
            }
            putAt(info.paraShapes, p->attrInt("id", 0), ps);
        }
    }

    if (const XmlElement* nbs = refList->child("numberings")) {
        for (const XmlElement* n : nbs->childrenNamed("numbering")) {
            model::Numbering nb;
            for (const XmlElement* h : n->childrenNamed("paraHead")) {
                int32_t level = h->attrInt("level", 1) - 1;
                if (level < 0 || level >= model::Numbering::LEVELS) continue;
                readParaHead(*h, nb.levels[level]);
                nb.levels[level].format = toU16(h->allText());
            }
            putAt(info.numberings, n->attrInt("id", 1) - 1, nb);
        }
    }
    if (const XmlElement* bls = refList->child("bullets")) {
        for (const XmlElement* b : bls->childrenNamed("bullet")) {
            model::Bullet bl;
            if (const XmlElement* h = b->child("paraHead")) readParaHead(*h, bl.head);
            std::u16string ch = toU16(b->attr("char"));
            if (!ch.empty()) bl.bulletChar = ch[0];
            putAt(info.bullets, b->attrInt("id", 1) - 1, bl);
        }
    }

    if (const XmlElement* styles = refList->child("styles")) {
        for (const XmlElement* s : styles->childrenNamed("style")) {
            model::Style st;
            st.name = toU16(s->attr("name"));
            st.englishName = toU16(s->attr("engName"));
            st.type = s->attr("type") == "CHAR" ? 1 : 0;
            st.paraShapeId = s->attrInt("paraPrIDRef", 0);
            st.charShapeId = s->attrInt("charPrIDRef", 0);
            putAt(info.styles, s->attrInt("id", 0), st);
        }
    }
}

// ---------------------------------------------------------------- section

// [한글] 구역 XML 의 문단들.
void HwpxParser::parseSection(const XmlElement& sec, model::Section& section) {
    section.paragraphs = parseParagraphs(sec);
    for (const model::Paragraph& p : section.paragraphs) {
        for (const auto& c : p.controls) {
            if (c->kind() == ControlKind::SectionDef) {
                section.pageDef = static_cast<const model::SectionDefControl&>(*c).pageDef;
                section.hideFirstEmptyLine = static_cast<const model::SectionDefControl&>(*c).hideFirstEmptyLine;
                section.outlineNumberingId = static_cast<const model::SectionDefControl&>(*c).outlineNumberingId;
                section.sectionDef = std::static_pointer_cast<const model::SectionDefControl>(c);
                section.pageBorder = static_cast<const model::SectionDefControl&>(*c).pageBorder;
                section.endnoteShape = static_cast<const model::SectionDefControl&>(*c).endnoteShape;
                section.footnoteShape = static_cast<const model::SectionDefControl&>(*c).footnoteShape;
                return;
            }
        }
    }
}

// [한글] 요소 아래의 hp:p 문단들.
std::vector<model::Paragraph> HwpxParser::parseParagraphs(const XmlElement& container) {
    std::vector<model::Paragraph> out;
    if (nesting_ >= MAX_NESTING) {
        doc_.damaged = true;  // objects nested deeper than any real document: bounds the stack
        return out;
    }
    nesting_++;
    for (const XmlElement* p : container.childrenNamed("p")) {
        try {
            model::Paragraph para = parseParagraph(*p);
            // [한글] 감춘 삭제가 문단 끝까지 덮어 남은 것이 없는 문단은 줄도 차지하지 않는다 (한컴 PDF로 확인).
            // A paragraph deleted whole, its end included, takes no line.
            if (deletedParagraph_ && (!out.empty() || p != container.childrenNamed("p").back())) continue;
            out.push_back(std::move(para));
        } catch (...) {
            nesting_--;
            throw;
        }
    }
    nesting_--;
    return out;
}

// [한글] 문단 하나: run 마다 글자 모양과 텍스트·탭·줄바꿈·컨트롤을 이어 HWP 5 와 같은 문단 텍스트(제어 문자 포함)로 만들고,
// linesegarray 가 있으면 줄 정보로 읽는다.
model::Paragraph HwpxParser::parseParagraph(const XmlElement& p) {
    model::Paragraph para;
    para.paraShapeId = p.attrInt("paraPrIDRef", 0);
    para.styleId = p.attrInt("styleIDRef", 0);
    if (p.attr("pageBreak") == "1") para.breakType |= 0x4;
    if (p.attr("columnBreak") == "1") para.breakType |= 0x8;

    std::vector<int32_t> rawPos; // same position units as HWP 5.0 (controls take 8)
    int32_t raw = 0;
    // 안내문뿐인 누름틀(CLICK_HERE, dirty="0")의 id 들: 그 안의 글자는 인쇄되지 않으므로 넣지 않는다.
    // raw 위치는 계속 세어 줄 정보(textpos)와의 대응은 유지한다.
    std::vector<std::string> guideIds;
    // [한글] 감춘 것으로 저장된 지운 글자(hide="1")도 인쇄되지 않으므로 넣지 않는다 (한컴 PDF로 확인).
    // Deleted text recorded as hidden is not printed either.
    bool hiddenDelete = false;
    bool endDeleted = false;  // 감춘 삭제가 문단 끝까지 덮는다
    auto put = [&para, &rawPos, &raw, &guideIds, &hiddenDelete](char16_t ch, int32_t width) {
        if (!guideIds.empty() || hiddenDelete) {
            para.reflow = true;
            raw += width;
            return;
        }
        para.text.push_back(ch);
        rawPos.push_back(raw);
        raw += width;
    };

    // Highlighter pen: <hp:markpenBegin color="#RRGGBB"/> ... <hp:markpenEnd/>.
    int32_t penStart = -1;
    int32_t penColor = 0;
    auto markpen = [&para, &penStart, &penColor](const XmlElement& el) {
        penStart = static_cast<int32_t>(para.text.size());
        penColor = parseColor(el.attr("color"), 0);
    };
    auto markpenEnd = [&para, &penStart, &penColor]() {
        int32_t end = static_cast<int32_t>(para.text.size());
        if (penStart >= 0 && end > penStart) para.highlights.push_back({penStart, end, penColor});
        penStart = -1;
    };

    // [한글] 변경 추적: <hp:insertBegin/> ... <hp:insertEnd/>, <hp:deleteBegin/> ... <hp:deleteEnd/>.
    // 끝 표시가 이 문단에 없으면 문단 끝까지, 시작 표시 없이 끝만 있으면 문단 처음부터로 본다.
    int32_t changeStart[3] = {-1, -1, -1};
    auto changeMark = [this, &para, &changeStart, &hiddenDelete, &endDeleted](const XmlElement& el) -> bool {
        int32_t type = 0;
        bool begin = false;
        if (el.is("insertBegin")) type = 1, begin = true;
        else if (el.is("insertEnd")) type = 1;
        else if (el.is("deleteBegin")) type = 2, begin = true;
        else if (el.is("deleteEnd")) type = 2;
        if (type == 0) return false;
        if (type == 2 && hiddenChanges_.count(el.attr("TcId")) != 0) {
            hiddenDelete = begin;
            if (!begin) endDeleted = el.attr("paraend") == "1";
            return true;
        }
        int32_t at = static_cast<int32_t>(para.text.size());
        if (begin) {
            changeStart[type] = at;
        } else {
            int32_t start = changeStart[type] >= 0 ? changeStart[type] : 0;
            if (at > start) para.trackChanges.push_back({start, at, type});
            changeStart[type] = -1;
        }
        return true;
    };

    for (const auto& runPtr : p.children) {
        const XmlElement& run = *runPtr;
        if (run.isText() || !run.is("run")) continue;
        model::CharShapeRun csr;
        csr.start = static_cast<int32_t>(para.text.size());
        csr.charShapeId = run.attrInt("charPrIDRef", 0);
        if (para.charShapeRuns.empty() || para.charShapeRuns.back().charShapeId != csr.charShapeId) {
            if (!para.charShapeRuns.empty() && para.charShapeRuns.back().start == csr.start) {
                para.charShapeRuns.back().charShapeId = csr.charShapeId;
            } else {
                para.charShapeRuns.push_back(csr);
            }
        }

        for (const auto& itemPtr : run.children) {
            const XmlElement& item = *itemPtr;
            if (item.isText()) continue;
            if (changeMark(item)) {
                // 변경 추적 표시 (위에서 범위로 기록)
            } else if (item.is("markpenBegin")) {
                markpen(item);
            } else if (item.is("markpenEnd")) {
                markpenEnd();
            } else if (item.is("t")) {
                for (const auto& tPtr : item.children) {
                    const XmlElement& t = *tPtr;
                    if (t.isText()) {
                        for (char16_t ch : toU16(t.text)) put(ch, 1);
                    } else if (t.is("tab")) {
                        put(u'\t', 8);
                    } else if (t.is("lineBreak")) {
                        put(u'\n', 1);
                    } else if (t.is("nbSpace")) {
                        put(0x00A0, 1);
                    } else if (t.is("fwSpace")) {
                        put(0x2007, 1);
                    } else if (t.is("hypen") || t.is("hyphen")) {
                        // [한글] 하이픈 (한컴은 hypen 으로 씀): 글자 자리 하나를 차지하고, 줄 끝에서만 '-' 로 보인다.
                        put(model::SOFT_HYPHEN, 1);
                    } else if (changeMark(t)) {
                        // 변경 추적 표시
                    } else if (t.is("markpenBegin")) {
                        markpen(t);
                    } else if (t.is("markpenEnd")) {
                        markpenEnd();
                    } else {
                        // markpen, insertBegin, titleMark, ... : keep their text, if any
                        for (char16_t ch : toU16(t.allText())) put(ch, 1);
                    }
                }
            } else if (item.is("dutmal")) {
                // 덧말: 본문 글자는 문단 글자로 (HWP 처럼 컨트롤 한 개 = 8 위치), 덧말은 범위로.
                model::Paragraph::Ruby ruby;
                ruby.start = static_cast<int32_t>(para.text.size());
                const XmlElement* mainEl = item.child("mainText");
                const XmlElement* subEl = item.child("subText");
                if (mainEl != nullptr) {
                    for (char16_t ch : toU16(mainEl->allText())) {
                        if (ch >= 32) put(ch, 0);
                    }
                }
                raw += 8;
                ruby.end = static_cast<int32_t>(para.text.size());
                if (subEl != nullptr) {
                    for (char16_t ch : toU16(subEl->allText())) {
                        if (ch >= 32) ruby.text.push_back(ch);
                    }
                }
                ruby.position = item.attr("posType") == "BOTTOM" ? 1 : 0;
                ruby.sizeRatio = item.attrInt("szRatio", 0);
                static const char* aligns[4] = {"JUSTIFY", "LEFT", "RIGHT", "CENTER"};
                ruby.align = indexOf(item.attr("align"), aligns, 4, 3);
                if (!ruby.text.empty() && ruby.end > ruby.start) para.rubies.push_back(ruby);
            } else if (item.is("compose")) {
                // Overlapping characters, drawn in one character cell.
                auto c = std::make_shared<model::GenericControl>(ControlKind::Compose, 0);
                for (char16_t ch : toU16(item.attr("composeText"))) {
                    if (ch >= 32) c->composeText.push_back(ch);
                }
                static const char* frames[5] = {"CHAR", "SHAPE_CIRCLE", "SHAPE_REVERSAL_CIRCLE", "SHAPE_RECTANGLE",
                                                "SHAPE_REVERSAL_RECTANGLE"};
                c->composeFrame = indexOf(item.attr("circleType"), frames, 5, 0);
                c->composeSpread = item.attr("composeType") == "SPREAD";
                para.controls.push_back(c);
                put(model::FIELD_CHAR, 8);
            } else if (item.is("secPr") || item.is("ctrl")) {
                std::shared_ptr<Control> c = parseCtrl(item);
                if (c) {
                    para.controls.push_back(c);
                    raw += 8;
                }
                if (item.is("ctrl")) {
                    for (const auto& sub : item.children) {
                        if (sub->isText()) continue;
                        if (sub->is("fieldBegin")) {
                            if (!guideIds.empty() || (sub->attr("type") == "CLICK_HERE" && sub->attr("dirty") == "0")) {
                                guideIds.push_back(sub->attr("id"));
                            }
                        } else if (sub->is("fieldEnd") && !guideIds.empty()) {
                            std::string ref = sub->attr("beginIDRef");
                            for (size_t k = guideIds.size(); k-- > 0;) {
                                if (guideIds[k] == ref) {
                                    guideIds.resize(k);
                                    break;
                                }
                            }
                        }
                        std::shared_ptr<Control> c2 = parseCtrl(*sub);
                        if (c2) {
                            para.controls.push_back(c2);
                            if (model::isFieldControl(c2->kind())) {
                                put(model::FIELD_CHAR, 8);
                            } else {
                                raw += 8;
                            }
                        } else {
                            // [한글] 필드 시작/끝, 책갈피, 찾아보기 표시처럼 그리지 않는 컨트롤도 줄 위치(textpos)에서는 8 자리다
                            // (보도자료 틀의 누름틀 첫 줄, 한컴 2022/2024 PDF).
                            // Controls we do not draw (field begin/end, bookmark, index mark) still take 8 text positions.
                            raw += 8;
                        }
                    }
                }
            } else {
                // <hp:switch>: newer objects (hp:chart) in <hp:case> with a fallback in <hp:default>.
                // The fallback (an OLE object with its preview) is the one we can draw.
                const XmlElement* target = &item;
                if (item.is("switch")) {
                    const XmlElement* branch = item.child("default");
                    if (branch == nullptr) branch = item.child("case");
                    target = nullptr;
                    if (branch != nullptr) {
                        for (const auto& c : branch->children) {
                            if (!c->isText()) {
                                target = c.get();
                                break;
                            }
                        }
                    }
                    if (target == nullptr) continue;
                }
                std::shared_ptr<Control> obj = parseObject(*target);
                if (hiddenDelete) {
                    raw += 8;  // 지운 것으로 감춘 개체는 그리지 않는다
                    para.reflow = true;
                    continue;
                }
                if (obj && item.is("switch") && obj->kind() == model::ControlKind::Picture) {
                    // 대체 OLE 에 미리보기가 없을 때를 위해 hp:case 의 OOXML 차트도 붙여 둔다.
                    auto* pic = static_cast<model::PictureControl*>(obj.get());
                    const XmlElement* cs = item.child("case");
                    const XmlElement* ch = cs != nullptr ? cs->child("chart") : nullptr;
                    if (!pic->chartXml && ch != nullptr) {
                        std::string ref = ch->attr("chartIDRef");
                        if (!ref.empty() && zip_.has(ref)) {
                            bool complete = true;
                            std::vector<uint8_t> bytes = zip_.readSalvage(ref, complete);
                            if (!bytes.empty()) pic->chartXml = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
                        }
                    }
                }
                if (obj) {
                    para.controls.push_back(obj);
                    put(model::OBJECT_CHAR, 8);
                }
            }
        }
    }
    for (int32_t type = 1; type <= 2; type++) {
        int32_t end = static_cast<int32_t>(para.text.size());
        if (changeStart[type] >= 0 && end > changeStart[type]) para.trackChanges.push_back({changeStart[type], end, type});
    }

    auto toIndex = [&rawPos](int64_t r) -> int32_t {
        int32_t i = 0;
        while (i < static_cast<int32_t>(rawPos.size()) && rawPos[i] < r) i++;
        return i;
    };
    if (const XmlElement* segs = p.child("linesegarray")) {
        for (const XmlElement* s : segs->childrenNamed("lineseg")) {
            model::LineSeg ls;
            ls.textStart = toIndex(s->attrLong("textpos", 0));
            ls.vertPos = s->attrInt("vertpos", 0);
            ls.lineHeight = s->attrInt("vertsize", 0);
            ls.textHeight = s->attrInt("textheight", 0);
            ls.baselineGap = s->attrInt("baseline", 0);
            ls.lineSpacing = s->attrInt("spacing", 0);
            ls.columnStart = s->attrInt("horzpos", 0);
            ls.segmentWidth = s->attrInt("horzsize", 0);
            ls.flags = s->attrLong("flags", 0);
            para.lineSegs.push_back(ls);
        }
    }
    // [한글] HWPX에는 '다단 나누기' 표시가 따로 없어, 단 나누기 문단이 자기 단 정의를 품으면 다단 나누기다
    // (지금까지의 내용 아래에서 새 단 구역을 시작, m068의 한컴 2024 PDF).
    // HWPX has no mark of its own for a column-region break: a column break whose paragraph defines columns is one.
    if ((para.breakType & 0xC) == 0x8) {
        for (const auto& c : para.controls) {
            if (c->kind() == ControlKind::ColumnDef) para.breakType = (para.breakType & ~0x8) | 0x2;
        }
    }
    deletedParagraph_ = endDeleted && para.text.empty() && para.controls.empty();
    return para;
}

// [한글] hp:ctrl 안의 컨트롤: 단 정의, 머리말/꼬리말, 각주/미주, 자동 번호, 새 번호, 쪽 감추기, 필드 등.
std::shared_ptr<Control> HwpxParser::parseCtrl(const XmlElement& el) {
    if (el.is("secPr")) {
        auto sec = std::make_shared<model::SectionDefControl>();
        sec->columnGap = el.attrInt("spaceColumns", 0);
        if (const XmlElement* g = el.child("grid")) sec->lineGrid = g->attrInt("lineGrid", 0);
        {
            const std::string dir = el.attr("textDirection");
            sec->textDirection = dir == "VERTICAL" ? 1 : dir == "VERTICALALL" ? 2 : 0;
        }
        if (const XmlElement* vis = el.child("visibility")) {
            sec->hideFirstEmptyLine = vis->attr("hideFirstEmptyLine") == "1";
            if (vis->attr("hideFirstHeader") == "1") sec->firstPageHide |= 1;
            if (vis->attr("hideFirstFooter") == "1") sec->firstPageHide |= 2;
            if (vis->attr("hideFirstMasterPage") == "1") sec->firstPageHide |= 4;
            if (vis->attr("border") == "HIDE_FIRST") sec->firstPageHide |= 8;
            if (vis->attr("fill") == "HIDE_FIRST") sec->firstPageHide |= 16;
            if (vis->attr("border") == "SHOW_FIRST") sec->firstPageOnly |= 8;
            if (vis->attr("fill") == "SHOW_FIRST") sec->firstPageOnly |= 16;
            if (vis->attr("hideFirstPageNum") == "1") sec->firstPageHide |= 32;
        }
        sec->outlineNumberingId = el.attrInt("outlineShapeIDRef", 0);
        if (const XmlElement* start = el.child("startNum")) {
            static const char* names[4] = {"page", "pic", "tbl", "equation"};
            for (int32_t i = 0; i < 4; i++) sec->startNumbers[i] = start->attrInt(names[i], 0);
        }
        // Master pages live in their own parts (Contents/masterpageN.xml).
        for (const XmlElement* mp : el.childrenNamed("masterPage")) {
            std::string id = mp->attr("idRef");
            auto it = manifest_.find(id);
            std::string path = it != manifest_.end() ? it->second : "Contents/" + id + ".xml";
            if (!zip_.has(path)) continue;
            std::shared_ptr<XmlElement> root = xml::XmlParser::parse(zip_.read(path));
            static const char* types[5] = {"BOTH", "EVEN", "ODD", "LAST_PAGE", "OPTIONAL_PAGE"};
            const XmlElement* list = root->is("subList") ? root.get() : root->find("subList");
            if (list == nullptr) continue;
            sec->masterPageTypes.push_back(indexOf(root->attr("type"), types, 5, 0));
            // [한글] 임의 쪽의 쪽 번째(pageNumber)와 '겹치게 하기'(pageDuplicate).
            sec->masterPageNumbers.push_back(root->attrInt("pageNumber", 0));
            sec->masterPageDuplicate.push_back(root->attr("pageDuplicate") == "1" ? 1 : 0);
            sec->lists.push_back(parseParagraphs(*list));
        }
        if (const XmlElement* pp = el.child("pagePr")) {
            model::PageDef& pd = sec->pageDef;
            pd.width = pp->attrInt("width", pd.width);
            pd.height = pp->attrInt("height", pd.height);
            pd.attr = pp->attr("landscape") == "NARROWLY" ? 1 : 0;
            // [한글] 제본 방법은 HWP 5.0 의 비트 1-2 와 같은 자리에 둔다. Binding at the bits HWP 5.0 uses.
            const std::string gutter = pp->attr("gutterType");
            if (gutter == "LEFT_RIGHT") pd.attr |= 1 << 1;
            else if (gutter == "TOP_BOTTOM") pd.attr |= 2 << 1;
            if (const XmlElement* m = pp->child("margin")) {
                pd.marginLeft = m->attrInt("left", pd.marginLeft);
                pd.marginRight = m->attrInt("right", pd.marginRight);
                pd.marginTop = m->attrInt("top", pd.marginTop);
                pd.marginBottom = m->attrInt("bottom", pd.marginBottom);
                pd.marginHeader = m->attrInt("header", pd.marginHeader);
                pd.marginFooter = m->attrInt("footer", pd.marginFooter);
                pd.marginGutter = m->attrInt("gutter", pd.marginGutter);
            }
        }
        auto noteShape = [&](const XmlElement* pr, model::NoteShape& ns) {
            if (pr == nullptr) return;
            if (const XmlElement* af = pr->child("autoNumFormat")) {
                std::u16string pre = toU16(af->attr("prefixChar"));
                std::u16string suf = toU16(af->attr("suffixChar"));
                ns.prefix = pre.empty() ? 0 : pre[0];
                ns.suffix = suf.empty() ? 0 : suf[0];
                const std::u16string user = toU16(af->attr("userChar"));
                ns.userChar = user.empty() ? 0 : user[0];
                ns.numberFormat = numberFormat(af->attr("type"));
            }
            if (const XmlElement* nb = pr->child("numbering")) {
                const std::string type = nb->attr("type");
                ns.numbering = type == "ON_SECTION" ? 1 : type == "ON_PAGE" ? 2 : 0;
                ns.startNumber = nb->attrInt("newNum", 1);
            }
            if (const XmlElement* nl = pr->child("noteLine")) {
                ns.lineLength = nl->attrInt("length", ns.lineLength);
                ns.lineType = borderType(nl->attr("type"));
                ns.lineWidth = borderWidth(nl->attr("width"));
                ns.lineColor = parseColor(nl->attr("color"), 0);
            }
            if (const XmlElement* sp = pr->child("noteSpacing")) {
                ns.betweenNotes = sp->attrInt("betweenNotes", ns.betweenNotes);
                ns.belowLine = sp->attrInt("belowLine", ns.belowLine);
                ns.aboveLine = sp->attrInt("aboveLine", ns.aboveLine);
            }
            if (const XmlElement* pl = pr->child("placement")) {
                std::string place = pl->attr("place");
                ns.placement = place == "END_OF_SECTION" || place == "MERGED_COLUMN" ? 1 : (place == "RIGHT_MOST_COLUMN" ? 2 : 0);
            }
        };
        for (const auto& pbf : el.children) {
            if (pbf->localName() != "pageBorderFill") continue;
            std::string type = pbf->attr("type");
            if (type != "BOTH" && type != "ODD") continue;
            model::PageBorder& pb = sec->pageBorder;
            pb.borderFillId = pbf->attrInt("borderFillIDRef", 0);
            pb.paper = pbf->attr("textBorder") != "PAPER";  // "PAPER" places it from the body, see HwpParser
            pb.headerInside = pbf->attr("headerInside") == "1";
            pb.footerInside = pbf->attr("footerInside") == "1";
            const std::string area = pbf->attr("fillArea");
            pb.fillArea = area == "PAPER" ? 0 : area == "PAGE" ? 1 : 2;
            if (const XmlElement* o = pbf->child("offset")) {
                pb.offset[0] = o->attrInt("left", 0);
                pb.offset[1] = o->attrInt("right", 0);
                pb.offset[2] = o->attrInt("top", 0);
                pb.offset[3] = o->attrInt("bottom", 0);
            }
            if (type == "BOTH") break;
        }
        noteShape(el.child("footNotePr"), sec->footnoteShape);
        noteShape(el.child("endNotePr"), sec->endnoteShape);
        return sec;
    }
    ControlKind kind;
    if (el.is("colPr")) kind = ControlKind::ColumnDef;
    else if (el.is("header")) kind = ControlKind::Header;
    else if (el.is("footer")) kind = ControlKind::Footer;
    else if (el.is("footNote")) kind = ControlKind::Footnote;
    else if (el.is("endNote")) kind = ControlKind::Endnote;
    else if (el.is("autoNum")) kind = ControlKind::AutoNumber;
    else if (el.is("pageNum")) kind = ControlKind::PageNumberPos;
    else if (el.is("pageHiding")) kind = ControlKind::PageHide;
    else if (el.is("newNum")) kind = ControlKind::NewNumber;
    else return nullptr; // <hp:ctrl> wrapper itself and controls we ignore
    auto c = std::make_shared<model::GenericControl>(kind, 0);
    if (kind == ControlKind::Header || kind == ControlKind::Footer) {
        static const char* apply[3] = {"BOTH", "EVEN", "ODD"};
        c->applyPage = indexOf(el.attr("applyPageType"), apply, 3, 0);
    } else if (kind == ControlKind::AutoNumber) {
        static const char* types[7] = {"PAGE", "FOOTNOTE", "ENDNOTE", "PICTURE", "TABLE", "EQUATION", "TOTAL_PAGE"};
        c->numberType = indexOf(el.attr("numType"), types, 7, 0);
    } else if (kind == ControlKind::ColumnDef) {
        c->columnCount = el.attrInt("colCount", 1);
        if (c->columnCount < 1) c->columnCount = 1;
        c->columnGap = el.attrInt("sameGap", 0);
        static const char* columnTypes[3] = {"NEWSPAPER", "BALANCED_NEWSPAPER", "PARALLEL"};
        c->columnType = indexOf(el.attr("type"), columnTypes, 3, 0);
        if (el.attrInt("sameSz", 1) == 0) {
            for (const auto& ch : el.children) {
                if (ch->isText() || !ch->is("colSz")) continue;
                c->columnWidths.push_back(ch->attrInt("width", 0));
                c->columnGaps.push_back(ch->attrInt("gap", 0));
            }
            if (static_cast<int32_t>(c->columnWidths.size()) != c->columnCount) {
                c->columnWidths.clear();
                c->columnGaps.clear();
            } else {
                c->columnGap = c->columnGaps[0];
            }
        }
        // [한글] 단 구분선.
        if (const XmlElement* line = el.child("colLine")) {
            c->columnLineType = borderType(line->attr("type"));
            c->columnLineWidth = borderWidth(line->attr("width"));
            c->columnLineColor = parseColor(line->attr("color"), 0);
        }
    } else if (kind == ControlKind::PageHide) {
        static const char* flags[6] = {"hideHeader", "hideFooter", "hideMasterPage", "hideBorder", "hideFill",
                                       "hidePageNum"};
        for (int32_t i = 0; i < 6; i++) {
            if (el.attrInt(flags[i], 0) != 0) c->hideFlags |= 1 << i;
        }
    } else if (kind == ControlKind::NewNumber) {
        static const char* types[7] = {"PAGE", "FOOTNOTE", "ENDNOTE", "PICTURE", "TABLE", "EQUATION", "TOTAL_PAGE"};
        c->numberType = indexOf(el.attr("numType"), types, 7, 0);
        c->newNumber = el.attrInt("num", 1);
    } else if (kind == ControlKind::PageNumberPos) {
        static const char* pos[11] = {"NONE", "TOP_LEFT", "TOP_CENTER", "TOP_RIGHT", "BOTTOM_LEFT", "BOTTOM_CENTER",
                                      "BOTTOM_RIGHT", "OUTSIDE_TOP", "OUTSIDE_BOTTOM", "INSIDE_TOP", "INSIDE_BOTTOM"};
        c->pageNumberPosition = indexOf(el.attr("pos"), pos, 11, 0);
        c->numberFormat = indexOf(el.attr("formatType"), NUMBER_FORMATS, 17, 0);  // [한글] 쪽 번호 모양 (로마 숫자 등)
        std::u16string side = toU16(el.attr("sideChar"));
        if (!side.empty()) c->sideChar = side[0];
    }
    collectSubLists(el, *c, 0);
    return c;
}

// [한글] 채우기 (단색·무늬, 그러데이션, 그림, 투명도).
void HwpxParser::parseFill(const XmlElement& el, model::BorderFill& bf, int32_t& alpha) {
    if (const XmlElement* brush = el.find("winBrush")) {
        bf.backgroundColor = parseColor(brush->attr("faceColor"), -1);
        bf.patternColor = parseColor(brush->attr("hatchColor"), 0);
        static const char* hatches[6] = {"HORIZONTAL", "VERTICAL", "BACK_SLASH", "SLASH", "CROSS", "CROSS_DIAGONAL"};
        std::string hatch = brush->attr("hatchStyle");
        bf.patternType = hatch.empty() || hatch == "NONE" ? -1 : indexOf(hatch, hatches, 6, -1);
        if (bf.backgroundColor != -1 || bf.patternType >= 0) bf.fillType |= 0x1;
        alpha = brush->attrInt("alpha", 0);
        bf.alpha = alpha;
    }
    if (const XmlElement* grad = el.find("gradation")) {
        static const char* types[4] = {"LINEAR", "RADIAL", "CONICAL", "SQUARE"};
        bf.gradientType = indexOf(grad->attr("type"), types, 4, 0) + 1;
        bf.gradientAngle = grad->attrInt("angle", 0);
        bf.gradientCenterX = grad->attrInt("centerX", 0);
        bf.gradientCenterY = grad->attrInt("centerY", 0);
        for (const XmlElement* c : grad->childrenNamed("color")) {
            bf.gradientColors.push_back(parseColor(c->attr("value"), 0));
        }
        if (bf.gradientColors.size() >= 2) bf.fillType |= 0x4;
    }
    if (const XmlElement* img = el.find("imgBrush")) {
        static const char* modes[16] = {"TILE", "TILE_HORZ_TOP", "TILE_HORZ_BOTTOM", "TILE_VERT_LEFT",
                                        "TILE_VERT_RIGHT", "TOTAL", "CENTER", "CENTER_TOP", "CENTER_BOTTOM",
                                        "LEFT_CENTER", "LEFT_TOP", "LEFT_BOTTOM", "RIGHT_CENTER", "RIGHT_TOP",
                                        "RIGHT_BOTTOM", "ZOOM"};
        bf.imageMode = indexOf(img->attr("mode"), modes, 16, 5);
        if (const XmlElement* i = img->find("img")) {
            bf.imageBrightness = i->attrInt("bright", 0);
            bf.imageContrast = i->attrInt("contrast", 0);
            static const char* effects[3] = {"REAL_PIC", "GRAY_SCALE", "BLACK_WHITE"};
            bf.imageEffect = indexOf(i->attr("effect"), effects, 3, 0);
            auto it = binDataIds_.find(i->attr("binaryItemIDRef"));
            if (it != binDataIds_.end()) {
                bf.imageBinDataId = it->second;
                bf.fillType |= 0x2;
            }
        }
    }
}

namespace {
// [한글] 실수 속성.
double attrDouble(const XmlElement& el, const char* name, double fallback) {
    std::string v = el.attr(name);
    if (v.empty()) return fallback;
    return std::strtod(v.c_str(), nullptr);
}

// [한글] 변환 행렬 요소 (e1~e6).
void readMatrix(const XmlElement& el, double* m) {
    static const char* names[6] = {"e1", "e2", "e3", "e4", "e5", "e6"};
    static const double identity[6] = {1, 0, 0, 0, 1, 0};
    for (int32_t k = 0; k < 6; k++) m[k] = attrDouble(el, names[k], identity[k]);
}

// [한글] 도형 점 하나를 덧붙인다.
void addPoint(model::ShapeGeometry& g, const XmlElement* pt) {
    g.points.push_back(pt != nullptr ? pt->attrInt("x", 0) : 0);
    g.points.push_back(pt != nullptr ? pt->attrInt("y", 0) : 0);
}
}

// [한글] 그리기 개체의 모양: 크기, 변환 행렬들, 선, 채우기, 그림자, 종류별 점·속성.
void HwpxParser::parseShape(const XmlElement& el, model::ShapeGeometry& g) {
    g.inGroup = el.attrInt("groupLevel", 0) > 0;
    if (const XmlElement* sz = el.child("orgSz")) {
        g.originalWidth = sz->attrInt("width", 0);
        g.originalHeight = sz->attrInt("height", 0);
    }
    if (const XmlElement* sz = el.child("curSz")) {
        g.currentWidth = sz->attrInt("width", 0);
        g.currentHeight = sz->attrInt("height", 0);
    }
    if (const XmlElement* ri = el.child("renderingInfo")) {
        // A translation, then (scale, rotation) pairs, composed in order.
        double m[6] = {1, 0, 0, 0, 1, 0};
        double scale[6] = {1, 0, 0, 0, 1, 0};
        bool haveScale = false;
        for (const auto& c : ri->children) {
            if (c->isText()) continue;
            if (c->is("transMatrix")) {
                readMatrix(*c, m);
            } else if (c->is("scaMatrix")) {
                readMatrix(*c, scale);
                haveScale = true;
            } else if (c->is("rotMatrix")) {
                double rot[6];
                readMatrix(*c, rot);
                model::ShapeMath::compose(m, rot);
                if (haveScale) model::ShapeMath::compose(m, scale);
                haveScale = false;
            }
        }
        for (int32_t k = 0; k < 6; k++) g.matrix[k] = m[k];
    }
    if (const XmlElement* ls = el.child("lineShape")) {
        g.lineColor = parseColor(ls->attr("color"), 0);
        g.lineWidth = ls->attrInt("width", 0);
        g.lineType = borderType(ls->attr("style"));
        if (g.lineColor == -1) g.lineType = 0;
        static const char* ends[7] = {"NORMAL", "ARROW", "SPEAR", "CONCAVE_ARROW", "DIAMOND", "CIRCLE", "BOX"};
        static const char* sizes[9] = {"SMALL_SMALL", "SMALL_MEDIUM", "SMALL_LARGE", "MEDIUM_SMALL", "MEDIUM_MEDIUM",
                                       "MEDIUM_LARGE", "LARGE_SMALL", "LARGE_MEDIUM", "LARGE_LARGE"};
        auto endStyle = [&](const std::string& v, bool& fill) {
            std::string name = v;
            if (name.compare(0, 7, "FILLED_") == 0) {
                name = name.substr(7);
                fill = true;
            } else if (name.compare(0, 6, "EMPTY_") == 0) {
                name = name.substr(6);
            }
            return indexOf(name, ends, 7, 0);
        };
        auto endSize = [&](std::string v) {
            size_t b = v.find("BIG");
            while (b != std::string::npos) {
                v.replace(b, 3, "LARGE");
                b = v.find("BIG");
            }
            return indexOf(v, sizes, 9, 0);
        };
        g.headFill = ls->attr("headfill") == "1";
        g.tailFill = ls->attr("tailfill") == "1";
        g.headStyle = endStyle(ls->attr("headStyle"), g.headFill);
        g.tailStyle = endStyle(ls->attr("tailStyle"), g.tailFill);
        g.headSize = endSize(ls->attr("headSz"));
        g.tailSize = endSize(ls->attr("tailSz"));
    }
    if (const XmlElement* fb = el.child("fillBrush")) parseFill(*fb, g.fill, g.fillAlpha);
    if (const XmlElement* sh = el.child("shadow")) {
        static const char* types[15] = {"NONE", "PARELLEL_LEFTTOP", "PARELLEL_RIGHTTOP", "PARELLEL_LEFTBOTTOM",
                                        "PARELLEL_RIGHTBOTTOM", "SHEAR_LEFTTOP", "SHEAR_RIGHTTOP", "SHEAR_LEFTBOTTOM",
                                        "SHEAR_RIGHTBOTTOM", "PERS_LEFTTOP", "PERS_RIGHTTOP", "PERS_LEFTBOTTOM",
                                        "PERS_RIGHTBOTTOM", "SCALE_NARROW", "SCALE_ENLARGE"};
        g.shadowType = indexOf(sh->attr("type"), types, 15, 0);
        g.shadowColor = parseColor(sh->attr("color"), 0xB2B2B2);
        g.shadowOffsetX = sh->attrInt("offsetX", 0);
        g.shadowOffsetY = sh->attrInt("offsetY", 0);
        double a = std::atof(sh->attr("alpha", "0").c_str());
        g.shadowAlpha = static_cast<int32_t>(a <= 1.0 && a > 0 ? a * 255 : std::max(0.0, std::min(255.0, a)));
    }

    if (el.is("rect")) {
        g.type = model::ShapeGeometry::RECT;
        g.roundRate = el.attrInt("ratio", 0);
    } else if (el.is("ellipse")) {
        g.type = model::ShapeGeometry::ELLIPSE;
    } else if (el.is("arc")) {
        static const char* arcTypes[3] = {"NORMAL", "PIE", "CHORD"};
        g.type = model::ShapeGeometry::ARC;
        g.arcType = indexOf(el.attr("type"), arcTypes, 3, 0);
        addPoint(g, el.child("center"));
        addPoint(g, el.child("ax1"));
        addPoint(g, el.child("ax2"));
    } else if (el.is("line") || el.is("connectLine")) {
        g.type = model::ShapeGeometry::LINE;
        addPoint(g, el.child("startPt"));
        addPoint(g, el.child("endPt"));
        const XmlElement* passed = el.is("connectLine") ? el.child("controlPoints") : nullptr;
        if (passed != nullptr) {
            const std::string kind = el.attr("type");
            std::vector<int32_t> inner;
            for (const XmlElement* pt : passed->childrenNamed("point")) {
                if (pt->attrInt("type", 0) != 2) continue;  // 양 끝 점은 3과 26
                inner.push_back(pt->attrInt("x", 0));
                inner.push_back(pt->attrInt("y", 0));
            }
            g.setConnector(kind.compare(0, 6, "STROKE") == 0 ? 1 : (kind.compare(0, 3, "ARC") == 0 ? 2 : 0), inner);
        }
    } else if (el.is("polygon")) {
        g.type = model::ShapeGeometry::POLYGON;
        for (const XmlElement* pt : el.childrenNamed("pt")) addPoint(g, pt);
    } else if (el.is("curve")) {
        g.type = model::ShapeGeometry::CURVE;
        bool first = true;
        for (const XmlElement* seg : el.childrenNamed("seg")) {
            if (first) {
                g.points.push_back(seg->attrInt("x1", 0));
                g.points.push_back(seg->attrInt("y1", 0));
                first = false;
            }
            g.points.push_back(seg->attrInt("x2", 0));
            g.points.push_back(seg->attrInt("y2", 0));
            g.segmentTypes.push_back(seg->attr("type") == "CURVE" ? 1 : 0);
        }
    }
}

// [한글] 개체 배치: 크기, 위치(기준, 정렬, 오프셋), 감싸기, 글자처럼, 바깥 여백, z 순서.
void HwpxParser::parsePlacement(const XmlElement& el, model::ObjectPlacement& p) {
    static const char* vertRel[3] = {"PAPER", "PAGE", "PARA"};
    static const char* horzRel[4] = {"PAPER", "PAGE", "COLUMN", "PARA"};
    static const char* vAlign[5] = {"TOP", "CENTER", "BOTTOM", "INSIDE", "OUTSIDE"};
    static const char* hAlign[5] = {"LEFT", "CENTER", "RIGHT", "INSIDE", "OUTSIDE"};
    // Same numbering as HWP 5.0 (ObjectPlacement::textWrap).
    static const char* wraps[4] = {"SQUARE", "TOP_AND_BOTTOM", "BEHIND_TEXT", "IN_FRONT_OF_TEXT"};
    int64_t attr = 0;
    if (const XmlElement* sz = el.child("sz")) {
        p.width = sz->attrInt("width", 0);
        p.height = sz->attrInt("height", 0);
        if (sz->attr("protect") == "1") attr |= 1LL << 20;  // 크기 고정
        static const char* widthRel[5] = {"PAPER", "PAGE", "COLUMN", "PARA", "ABSOLUTE"};
        static const char* heightRel[3] = {"PAPER", "PAGE", "ABSOLUTE"};
        p.widthRelTo = indexOf(sz->attr("widthRelTo"), widthRel, 5, 4);
        p.heightRelTo = indexOf(sz->attr("heightRelTo"), heightRel, 3, 2);
    }
    if (const XmlElement* pos = el.child("pos")) {
        if (pos->attr("treatAsChar") == "1") attr |= 0x1;
        if (pos->attr("affectLSpacing") == "1") attr |= 0x4;
        if (pos->attr("flowWithText") == "1") attr |= 1LL << 13;
        if (pos->attr("allowOverlap") == "1") attr |= 1LL << 14;
        attr |= static_cast<int64_t>(indexOf(pos->attr("vertRelTo"), vertRel, 3, 2)) << 3;
        attr |= static_cast<int64_t>(indexOf(pos->attr("vertAlign"), vAlign, 5, 0)) << 5;
        attr |= static_cast<int64_t>(indexOf(pos->attr("horzRelTo"), horzRel, 4, 2)) << 8;
        attr |= static_cast<int64_t>(indexOf(pos->attr("horzAlign"), hAlign, 5, 0)) << 10;
        p.vertOffset = pos->attrInt("vertOffset", 0);
        p.horzOffset = pos->attrInt("horzOffset", 0);
    }
    attr |= static_cast<int64_t>(indexOf(el.attr("textWrap"), wraps, 4, 0)) << 21;
    p.attr = attr;
    p.zOrder = el.attrInt("zOrder", 0);
    if (const XmlElement* m = el.child("outMargin")) {
        p.outerMargin[0] = m->attrInt("left", 0);
        p.outerMargin[1] = m->attrInt("right", 0);
        p.outerMargin[2] = m->attrInt("top", 0);
        p.outerMargin[3] = m->attrInt("bottom", 0);
    }
}

// [한글] 캡션 (위치, 너비, 간격, 문단 목록).
void HwpxParser::readCaption(const XmlElement& cap, Control& control) {
    static const char* sides[4] = {"LEFT", "RIGHT", "TOP", "BOTTOM"};
    control.caption.list = static_cast<int32_t>(control.lists.size());
    control.caption.side = indexOf(cap.attr("side"), sides, 4, 3);
    control.caption.width = cap.attrInt("width", 0);
    control.caption.gap = cap.attrInt("gap", 850);
    if (const XmlElement* list = cap.child("subList")) {
        const std::string va = list->attr("vertAlign");
        control.caption.vertAlign = va == "CENTER" ? 1 : va == "BOTTOM" ? 2 : 0;
    }
}

// [한글] 개체 아래의 문단 목록(subList)들을 모은다.
void HwpxParser::collectSubLists(const XmlElement& el, Control& control, int32_t depth) {
    if (depth > 8) return;
    for (const auto& c : el.children) {
        if (c->isText()) continue;
        if (c->is("subList")) {
            // [한글] 머리말·꼬리말은 영역 안 세로 정렬(vertAlign)을 쓴다.
            if ((control.kind() == ControlKind::Header || control.kind() == ControlKind::Footer) && control.lists.empty()) {
                static const char* aligns[3] = {"TOP", "CENTER", "BOTTOM"};
                static_cast<model::GenericControl&>(control).textVertAlign = indexOf(c->attr("vertAlign"), aligns, 3, 0);
            }
            control.lists.push_back(parseParagraphs(*c));
        } else if (!c->is("p")) {
            // [한글] 그림, 도형, 수식의 캡션. 글상자의 글 다음 목록이 캡션이다.
            // The caption of a picture, shape or equation: the list after the text box's own.
            if (depth == 0 && c->is("caption") && c->child("subList") != nullptr) readCaption(*c, control);
            collectSubLists(*c, control, depth + 1); // drawText, caption, nested containers
        }
    }
}

// [한글] 개체 요소: 표, 그림, 선, 사각형, 타원, 호, 다각형, 곡선, 묶음, OLE, 수식, 차트, 글상자.
std::shared_ptr<Control> HwpxParser::parseObject(const XmlElement& el) {
    if (el.is("tbl")) {
        auto t = std::make_shared<model::TableControl>();
        parsePlacement(el, t->placement);
        parseTable(el, *t);
        return t;
    }
    if (el.is("pic")) {
        auto p = std::make_shared<model::PictureControl>();
        parsePlacement(el, p->placement);
        if (const XmlElement* img = el.find("img")) {
            auto it = binDataIds_.find(img->attr("binaryItemIDRef"));
            if (it != binDataIds_.end()) p->binDataId = it->second;
            p->brightness = img->attrInt("bright", 0);
            p->contrast = img->attrInt("contrast", 0);
            static const char* effects[3] = {"REAL_PIC", "GRAY_SCALE", "BLACK_WHITE"};
            p->effect = indexOf(img->attr("effect"), effects, 3, 0);
        }
        if (const XmlElement* clip = el.child("imgClip")) {
            p->cropLeft = clip->attrInt("left", 0);
            p->cropTop = clip->attrInt("top", 0);
            p->cropRight = clip->attrInt("right", 0);
            p->cropBottom = clip->attrInt("bottom", 0);
        }
        if (const XmlElement* dim = el.child("imgDim")) {
            p->originalWidth = dim->attrInt("dimwidth", 0);
            p->originalHeight = dim->attrInt("dimheight", 0);
        }
        parseShape(el, p->geometry);
        model::useCurrentSize(p->placement, p->geometry);
        collectSubLists(el, *p, 0); // caption
        return p;
    }
    // [한글] 동영상: 미리보기 그림(imageIDRef)을 그림처럼 그리고 그 위에 재생 표시를 얹는다 (한컴 2024).
    // A video: its preview picture with a play mark over it.
    if (el.is("video")) {
        auto p = std::make_shared<model::PictureControl>();
        parsePlacement(el, p->placement);
        auto it = binDataIds_.find(el.attr("imageIDRef"));
        if (it != binDataIds_.end()) p->binDataId = it->second;
        p->video = true;
        parseShape(el, p->geometry);
        model::useCurrentSize(p->placement, p->geometry);
        return p;
    }
    if (el.is("container")) {
        auto g = std::make_shared<model::GenericControl>(ControlKind::Shape, 0);
        parsePlacement(el, g->placement);
        g->hasPlacement = true;
        parseShape(el, g->geometry);
        model::useCurrentSize(g->placement, g->geometry);
        for (const auto& c : el.children) {
            if (c->isText()) continue;
            std::shared_ptr<Control> member = parseObject(*c);
            if (member) g->children.push_back(member);
        }
        if (const XmlElement* cap = el.child("caption")) {
            if (const XmlElement* list = cap->child("subList")) {
                readCaption(*cap, *g);
                g->lists.push_back(parseParagraphs(*list));
            }
        }
        return g;
    }
    if (el.is("equation")) {
        auto eq = std::make_shared<model::EquationControl>();
        parsePlacement(el, eq->placement);
        if (const XmlElement* sc = el.child("script")) eq->script = toU16(sc->allText());
        eq->fontSize = el.attrInt("baseUnit", 1000);
        eq->color = parseColor(el.attr("textColor"), 0);
        eq->baseline = el.attrInt("baseLine", 0);
        eq->fontName = toU16(el.attr("font"));
        collectSubLists(el, *eq, 0);
        return eq;
    }
    if (el.is("ole")) {
        // Embedded object: drawn from the preview kept in its BinData.
        auto p = std::make_shared<model::PictureControl>();
        p->ole = true;
        parsePlacement(el, p->placement);
        auto it = binDataIds_.find(el.attr("binaryItemIDRef"));
        if (it != binDataIds_.end()) p->binDataId = it->second;
        parseShape(el, p->geometry);
        model::useCurrentSize(p->placement, p->geometry);
        collectSubLists(el, *p, 0);
        return p;
    }
    if (el.is("chart")) {
        // OOXML 차트 (미리보기 OLE 없이 hp:chart 만 있는 문서): 차트 부분을 읽어 두고 그릴 때 차트로 만든다.
        auto p = std::make_shared<model::PictureControl>();
        parsePlacement(el, p->placement);
        parseShape(el, p->geometry);
        model::useCurrentSize(p->placement, p->geometry);
        std::string ref = el.attr("chartIDRef");
        if (!ref.empty() && zip_.has(ref)) {
            bool complete = true;
            std::vector<uint8_t> bytes = zip_.readSalvage(ref, complete);
            if (!bytes.empty()) p->chartXml = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
        }
        collectSubLists(el, *p, 0);
        return p;
    }
    // [한글] 양식 개체(선택 상자·라디오 단추·명령 단추·입력 상자·콤보 상자·목록 상자·스크롤 막대)는 크기와 위치를
    // 가진 개체로 읽고, 테두리(drawFrame)와 배경(backStyle OPAQUE)을 가진 사각형(라디오 단추는 타원)으로 그린다.
    // 글자처럼 취급되면 줄에서 제 폭을 차지한다 (한컴 2024는 빈 네모 등으로 인쇄한다).
    // Form objects are read as sized objects and drawn as a framed box (a circle for radio buttons);
    // set in the line, they take their width there.
    // [한글] 양식 개체: 크기·위치, 이름(caption), 선택 여부, 글자 모양, 틀·배경 색 (model::makeFormBox).
    static const char* forms[] = {"checkBtn", "radioBtn", "btn", "edit", "comboBox", "listBox", "scrollBar"};
    for (int32_t f = 0; f < 7; f++) {
        if (el.is(forms[f])) {
            auto g = std::make_shared<model::GenericControl>(ControlKind::Shape, 0);
            parsePlacement(el, g->placement);
            int32_t fore = parseColor(el.attr("foreColor"), 0);
            if (fore == -1) fore = 0;
            int32_t back = parseColor(el.attr("backColor"), 0xFFFFFF);
            int32_t charShape = 0;
            if (const XmlElement* cp = el.child("formCharPr")) charShape = cp->attrInt("charPrIDRef", 0);
            std::u16string caption = toU16(el.attr("caption"));
            if (el.is("edit")) {
                if (const XmlElement* t = el.child("text")) caption = toU16(t->allText());
            }
            const std::vector<model::CharShape>& shapes = doc_.docInfo.charShapes;
            int32_t size = charShape >= 0 && charShape < static_cast<int32_t>(shapes.size())
                               ? shapes[static_cast<size_t>(charShape)].baseSize : 1000;
            model::makeFormBox(*g, f + 1, caption, el.attr("value") == "CHECKED", charShape, size,
                               el.attr("drawFrame", "1") != "0", fore, back == -1 ? 0xFFFFFF : back,
                               el.attr("backStyle") == "OPAQUE");
            return g;
        }
    }
    static const char* shapes[] = {"rect", "ellipse", "arc", "polygon", "curve", "line", "connectLine",
                                   "textart", "equation"};
    for (const char* s : shapes) {
        if (el.is(s)) {
            auto g = std::make_shared<model::GenericControl>(ControlKind::Shape, 0);
            parsePlacement(el, g->placement);
            g->hasPlacement = true;
            parseShape(el, g->geometry);
            model::useCurrentSize(g->placement, g->geometry);
            if (const XmlElement* dt = el.child("drawText")) {
                static const char* vAligns[3] = {"TOP", "CENTER", "BOTTOM"};
                if (const XmlElement* sub = dt->child("subList")) {
                    g->textVertAlign = indexOf(sub->attr("vertAlign"), vAligns, 3, 0);
                    const std::string dir = sub->attr("textDirection");
                    g->textDirection = dir == "VERTICAL" ? 1 : dir == "VERTICALALL" ? 2 : 0;
                }
                if (const XmlElement* tm = dt->child("textMargin")) {
                    g->textMargin[0] = tm->attrInt("left", 283);
                    g->textMargin[1] = tm->attrInt("right", 283);
                    g->textMargin[2] = tm->attrInt("top", 283);
                    g->textMargin[3] = tm->attrInt("bottom", 283);
                }
            }
            if (el.is("textart")) {
                // 글맵시: text 속성의 줄 구분은 ␍␊ (U+240D U+240A) 로 저장된다.
                for (char16_t ch : toU16(el.attr("text"))) {
                    if (ch == 0x240A || ch == u'\n') g->textArt.push_back(u'\n');
                    else if (ch >= 32 && ch != 0x240D) g->textArt.push_back(ch);
                }
                if (const XmlElement* pr = el.child("textartPr")) {
                    g->textArtFont = toU16(pr->attr("fontName"));
                    g->textArtBold = pr->attr("fontStyle").find("\xEC\xA7\x84\xED\x95\x98\xEA\xB2\x8C") != std::string::npos;  // "진하게"
                    g->textArtLineSpacing = pr->attrInt("lineSpacing", 120);
                    static const char* aligns[3] = {"LEFT", "CENTER", "RIGHT"};
                    g->textArtAlign = indexOf(pr->attr("align"), aligns, 3, 1);
                }
            }
            collectSubLists(el, *g, 0);
            // [한글] 다른 프로그램이 만든 문서에는 글상자 안 줄 위치를 상자가 아니라 종이에서 잰 값으로 적은 것이 있다.
            // 첫 줄이 상자보다 아래에 있고 상자의 종이 기준 위치와 같으면 상자 기준으로 되돌린다.
            // Some generators store the lines of a text box in paper coordinates: a first line below
            // the box, at the box's own paper position, is moved back into it.
            if (!g->lists.empty() && !g->lists[0].empty() && !g->lists[0][0].lineSegs.empty() && g->placement.vertRelTo() == 0) {
                const model::LineSeg first = g->lists[0][0].lineSegs[0];
                if (first.vertPos >= g->placement.height && first.vertPos == g->placement.vertOffset) {
                    const int32_t left = g->placement.horzRelTo() == 0 && first.columnStart == g->placement.horzOffset ? first.columnStart : 0;
                    for (model::Paragraph& q : g->lists[0]) {
                        for (model::LineSeg& seg : q.lineSegs) {
                            seg.vertPos -= first.vertPos;
                            seg.columnStart -= left;
                        }
                    }
                }
            }
            model::adoptCurrentSize(*g);
            return g;
        }
    }
    return nullptr;
}

// [한글] 표: 행/열 수, 쪽 나눔(NONE/TABLE/CELL), 칸 간격, 안쪽 여백, 칸마다 위치·병합·크기·테두리·문단 목록.
namespace {
// [한글] 다른 프로그램이 만든 문서에는 칸 속 줄 위치가 칸이 아니라 쪽에서 잰 값으로 든 것이 있다. 모든 칸의 첫 줄이 칸
// 높이보다 아래이고 왼쪽에서도 떨어져 있으면 그런 표이므로, 저장된 줄을 버리고 다시 나눈다 (한컴도 다시 잡는다).
// Some converters store the lines of cells in page coordinates: when the first line of every cell lies
// below its cell's height and off its left edge, the stored lines are dropped and laid out again.
void dropPageLines(model::TableControl& table) {
    for (const model::TableCell& cell : table.cells) {
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(cell.listIndex)];
        if (list.empty() || list[0].lineSegs.empty() || cell.height <= 0) return;
        const model::LineSeg& first = list[0].lineSegs[0];
        if (first.vertPos <= cell.height || first.columnStart <= 0) return;
    }
    for (const model::TableCell& cell : table.cells) {
        for (model::Paragraph& para : table.lists[static_cast<size_t>(cell.listIndex)]) para.lineSegs.clear();
    }
}
}  // namespace

void HwpxParser::parseTable(const XmlElement& tbl, model::TableControl& table) {
    table.rows = tbl.attrInt("rowCnt", 0);
    table.cols = tbl.attrInt("colCnt", 0);
    table.cellSpacing = tbl.attrInt("cellSpacing", 0);
    {
        std::string pb = tbl.attr("pageBreak");
        table.pageBreak = (pb == "CELL" || pb == "CELL_BREAK" || pb == "ROW" || pb == "ROW_BREAK") ? 2 : (pb == "NONE" ? 0 : 1);
    }
    table.borderFillId = tbl.attrInt("borderFillIDRef", 0);
    table.noAdjust = tbl.attr("noAdjust") == "1" || tbl.attr("noAdjust") == "true";
    table.repeatHeader = tbl.attr("repeatHeader") == "1" || tbl.attr("repeatHeader") == "true";
    if (const XmlElement* m = tbl.child("inMargin")) {
        table.padding[0] = m->attrInt("left", 0);
        table.padding[1] = m->attrInt("right", 0);
        table.padding[2] = m->attrInt("top", 0);
        table.padding[3] = m->attrInt("bottom", 0);
    }
    if (const XmlElement* cap = tbl.child("caption")) {
        readCaption(*cap, table);
        collectSubLists(*cap, table, 0);
    }
    if (const XmlElement* list = tbl.child("cellzoneList")) {
        for (const XmlElement* zone : list->childrenNamed("cellzone")) {
            model::TableControl::Zone z;
            z.row0 = zone->attrInt("startRowAddr", 0);
            z.col0 = zone->attrInt("startColAddr", 0);
            z.row1 = zone->attrInt("endRowAddr", 0);
            z.col1 = zone->attrInt("endColAddr", 0);
            z.borderFillId = zone->attrInt("borderFillIDRef", 0);
            table.zones.push_back(z);
        }
    }
    static const char* vAligns[3] = {"TOP", "CENTER", "BOTTOM"};
    for (const XmlElement* tr : tbl.childrenNamed("tr")) {
        for (const XmlElement* tc : tr->childrenNamed("tc")) {
            model::TableCell cell;
            cell.borderFillId = tc->attrInt("borderFillIDRef", 0);
            cell.header = tc->attr("header") == "1" || tc->attr("header") == "true";
            if (const XmlElement* a = tc->child("cellAddr")) {
                cell.col = a->attrInt("colAddr", 0);
                cell.row = a->attrInt("rowAddr", 0);
            }
            if (const XmlElement* s = tc->child("cellSpan")) {
                cell.colSpan = s->attrInt("colSpan", 1);
                cell.rowSpan = s->attrInt("rowSpan", 1);
                if (cell.colSpan < 1) cell.colSpan = 1;
                if (cell.rowSpan < 1) cell.rowSpan = 1;
            }
            if (const XmlElement* s = tc->child("cellSz")) {
                cell.width = s->attrInt("width", 0);
                cell.height = s->attrInt("height", 0);
            }
            if (const XmlElement* m = tc->child("cellMargin")) {
                cell.padding[0] = m->attrInt("left", 0);
                cell.padding[1] = m->attrInt("right", 0);
                cell.padding[2] = m->attrInt("top", 0);
                cell.padding[3] = m->attrInt("bottom", 0);
            }
            // Without hasMargin="1" the table's inner margins (inMargin) apply.
            if (tc->attr("hasMargin") == "0") model::applyTableMargins(cell, table);
            else if (tc->attr("hasMargin") == "1") cell.ownMargins = true;
            cell.listIndex = static_cast<int32_t>(table.lists.size());
            if (const XmlElement* sub = tc->child("subList")) {
                cell.vertAlign = indexOf(sub->attr("vertAlign"), vAligns, 3, 0);
                const std::string dir = sub->attr("textDirection");
                cell.textDirection = dir == "VERTICAL" ? 1 : dir == "VERTICALALL" ? 2 : 0;
                table.lists.push_back(parseParagraphs(*sub));
                if (sub->attr("lineWrap") == "SQUEEZE") {
                    for (model::Paragraph& p : table.lists.back()) p.oneLine = true;
                }
            } else {
                table.lists.push_back(std::vector<model::Paragraph>());
            }
            table.cells.push_back(cell);
        }
    }
    dropPageLines(table);
}

} // namespace hwpx
} // namespace hwpimg
