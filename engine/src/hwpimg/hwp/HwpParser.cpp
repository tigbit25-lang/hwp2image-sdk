// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/hwp/HwpParser.h"

#include "hwpimg/model/ShapeMath.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/CfbReader.h"
#include "hwpimg/io/Inflate.h"
#include "hwpimg/crypto/HwpCrypto.h"

#include <cstdio>
#include <cstring>

namespace hwpimg {
namespace hwp {

using io::ByteReader;
using model::Control;
using model::ControlKind;
using model::ctrlId;

namespace {

const char SIGNATURE[] = "HWP Document File";

// [한글] HWP 5.x 파서 (CFB 복합 파일 안의 FileHeader, DocInfo, BodyText/Section*, BinData 스트림). ASCII 소문자로.
std::string toLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

// [한글] UTF-16 을 ASCII 로 (스트림 이름 비교용).
std::string u16ToAscii(const std::u16string& s) {
    std::string out;
    for (char16_t c : s) out.push_back(c < 0x80 ? static_cast<char>(c) : '_');
    return out;
}

/// Character controls take one code unit; inline and extended controls take eight.
// [한글] 문단 텍스트의 제어 문자 갈래: 글자 컨트롤(1칸), 확장 컨트롤(8칸, 개체/필드를 가리킴).
bool isCharControl(int32_t ch) {
    return ch == 0 || ch == 10 || ch == 13 || (ch >= 24 && ch <= 31);
}

bool isExtendedControl(int32_t ch) {
    return ch == 1 || ch == 2 || ch == 3 || ch == 11 || ch == 12 || (ch >= 14 && ch <= 18) || (ch >= 21 && ch <= 23);
}

// [한글] 그림·표·도형처럼 배치 정보가 있는 개체인지.
bool isObjectControl(const Control& c) {
    return model::isObjectKind(c.kind());
}

} // namespace

// [한글] CFB 파일이고 FileHeader 스트림 서명이 'HWP Document File' 인지.
bool HwpParser::isHwp5(const std::vector<uint8_t>& data) {
    if (!io::CfbReader::isCfb(data)) return false;
    try {
        io::CfbReader cfb(data);
        return cfb.hasStream("FileHeader");
    } catch (const HwpException&) {
        return false;
    }
}

// [한글] HWP 5.x 문서를 공통 문서 모델로 읽는다: 파일 머리(버전, 압축, 암호) → DocInfo(모양 표) → BinData → 구역들.
// 구역 스트림이 중간에 깨졌으면 읽은 데까지 쓰고 damaged 를 켠다 (암호 오류는 그대로 던짐).
// 오류: HWP 5 가 아니면 UnsupportedFormat, 구역이 하나도 없으면 CorruptFile.
std::unique_ptr<model::Document> HwpParser::parse(const std::vector<uint8_t>& data, const std::string& password) {
    io::CfbReader cfb(data);
    auto doc = std::unique_ptr<model::Document>(new model::Document());
    doc->format = model::SourceFormat::Hwp5;
    HwpParser p(cfb, *doc);
    p.readFileHeader(password);
    p.parseDocInfo();
    p.parseBinDataStreams();
    for (int32_t i = 0;; i++) {
        // Distribution documents keep the visible text in ViewText; BodyText holds a stub.
        std::string name = std::string(p.distribution_ ? "ViewText" : "BodyText") + "/Section" + std::to_string(i);
        if (!cfb.hasStream(name)) break;
        model::Section section;
        try {
            p.parseSection(p.readStreamSalvage(name), section);
        } catch (const HwpException& e) {
            if (e.code() == ErrorCode::WrongPassword || e.code() == ErrorCode::Encrypted) throw;
            doc->damaged = true;  // keep the paragraphs read before the damage
        }
        if (section.paragraphs.empty() && doc->damaged) continue;
        doc->sections.push_back(std::move(section));
    }
    if (cfb.damaged()) doc->damaged = true;
    if (doc->sections.empty()) {
        throw HwpException(ErrorCode::CorruptFile, "No BodyText sections");
    }
    model::finishSections(*doc);
    return doc;
}

// [한글] FileHeader: 서명, 버전, 속성(압축, 암호, 배포용 등). 암호 문서인데 암호가 없으면 Encrypted,
// 암호로 연 첫 레코드가 맞지 않으면 WrongPassword.
// FileHeader 스트림은 있는데 서명이 깨져 있으면 형식 오류가 아니라 손상(CorruptFile)이다 (FileHeader 가
// 없을 때와 같다). 한글 문서의 CFB 구조 안에서 스트림 내용만 덮어써진 경우다.
// A FileHeader stream with a broken signature is a damaged document, like a missing one.
void HwpParser::readFileHeader(const std::string& password) {
    std::vector<uint8_t> h = cfb_.readStream("FileHeader");
    if (h.size() < 40 || std::memcmp(h.data(), SIGNATURE, sizeof(SIGNATURE) - 1) != 0) {
        throw HwpException(ErrorCode::CorruptFile, "Damaged HWP 5.0 file header");
    }
    ByteReader r(h);
    r.seek(32);
    int64_t version = r.readU32();
    int64_t flags = r.readU32();
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d.%d.%d.%d", static_cast<int32_t>((version >> 24) & 0xFF),
                  static_cast<int32_t>((version >> 16) & 0xFF), static_cast<int32_t>((version >> 8) & 0xFF),
                  static_cast<int32_t>(version & 0xFF));
    doc_.version = buf;
    oldPrivateUse_ = version < 0x05000106;
    compressed_ = (flags & 0x1) != 0;
    distribution_ = (flags & 0x4) != 0;
    if ((flags & 0x2) != 0) {
        r.readU32(); // license flags
        int64_t encryptVersion = r.readU32();
        if (encryptVersion != 4) {
            throw HwpException(ErrorCode::Unsupported,
                               "This HWP password scheme is not supported (EncryptVersion " +
                                   std::to_string(encryptVersion) + "; documents saved by Hangul 7.0 or later use 4)");
        }
        if (password.empty()) throw HwpException(ErrorCode::Encrypted, "This HWP document needs a password");
        passwordKey_ = crypto::HwpCrypto::hwp5PasswordKey(password);
    }
}

// [한글] 스트림을 읽고 필요하면 복호화·압축 해제한다.
std::vector<uint8_t> HwpParser::readStream(const std::string& path) {
    std::vector<uint8_t> raw = cfb_.readStream(path);
    if (!passwordKey_.empty()) {
        raw = crypto::HwpCrypto::decryptHwp5Stream(raw, passwordKey_);
        if (path == "DocInfo") {
            // A wrong key yields noise: DEFLATE fails or the first record is not DOCUMENT_PROPERTIES.
            std::vector<uint8_t> plain;
            try {
                plain = compressed_ ? io::Inflate::inflateRaw(raw) : raw;
            } catch (const HwpException&) {
                throw HwpException(ErrorCode::WrongPassword, "The password is not correct");
            }
            if (plain.size() < 4 || (plain[0] | ((plain[1] & 0x3) << 8)) != HwpTag::DOCUMENT_PROPERTIES) {
                throw HwpException(ErrorCode::WrongPassword, "The password is not correct");
            }
            return plain;
        }
    } else if (distribution_ && path.compare(0, 9, "ViewText/") == 0) {
        raw = crypto::HwpCrypto::decryptDistributionStream(raw);
    }
    if (!compressed_) return raw;
    return io::Inflate::inflateRaw(raw);
}

// [한글] 깨진 스트림도 풀 수 있는 데까지 돌려준다 (손상 문서 복구용).
std::vector<uint8_t> HwpParser::readStreamSalvage(const std::string& path) {
    if (!passwordKey_.empty()) return readStream(path);
    if (!cfb_.hasStream(path)) {
        doc_.damaged = true;
        return {};
    }
    try {
        return readStream(path);
    } catch (const HwpException&) {
        doc_.damaged = true;
    }
    bool complete = true;
    std::vector<uint8_t> raw = cfb_.readStreamSalvage(path, complete);
    if (distribution_ && path.compare(0, 9, "ViewText/") == 0) {
        try {
            raw = crypto::HwpCrypto::decryptDistributionStream(raw);
        } catch (const HwpException&) {
            return {};
        }
    }
    if (!compressed_) return raw;
    return io::Inflate::inflateRawSalvage(raw, complete);
}

// ---------------------------------------------------------------- DocInfo

namespace {
// Paragraph head of a numbering level or bullet: attribute, width adjustment, gap, char shape.
// [한글] 번호/글머리표 수준 하나의 머리 정보 (속성, 너비 보정, 간격, 글자 모양).
void readParaHead(ByteReader& r, model::ParaHead& h) {
    int64_t attr = r.readU32();
    h.align = static_cast<int32_t>(attr & 0x3);
    h.useInstWidth = (attr & 0x4) != 0;
    h.autoIndent = (attr & 0x8) != 0;
    h.textOffsetPercent = (attr & 0x10) == 0;
    h.numberFormat = static_cast<int32_t>((attr >> 5) & 0xF);
    h.widthAdjust = r.readI16();
    h.textOffset = r.readU16();
    int64_t cs = r.readU32();
    h.charShapeId = cs == 0xFFFFFFFFLL ? -1 : static_cast<int32_t>(cs);
}
} // namespace

// [한글] DocInfo: 문서 속성(시작 번호), 글꼴 이름(언어별), 테두리/배경, 글자 모양, 탭, 번호, 글머리표, 문단 모양, 스타일, BinData 목록 등을 표로 읽는다.
void HwpParser::parseDocInfo() {
    buf_ = readStreamSalvage("DocInfo");
    // DocInfo nests most tables under ID_MAPPINGS; walk the tree depth-first in file order.
    std::vector<std::shared_ptr<Record>> records;
    std::vector<std::shared_ptr<Record>> pending = Record::readTree(buf_);
    std::vector<std::shared_ptr<Record>> stack(pending.rbegin(), pending.rend());
    while (!stack.empty()) {
        std::shared_ptr<Record> rec = stack.back();
        stack.pop_back();
        records.push_back(rec);
        for (auto it = rec->children.rbegin(); it != rec->children.rend(); ++it) stack.push_back(*it);
    }
    int32_t faceCounts[model::LANG_COUNT] = {0, 0, 0, 0, 0, 0, 0};
    bool haveMappings = false;
    int32_t faceIndex = 0;
    model::DocInfo& info = doc_.docInfo;

    for (const auto& rec : records) {
        ByteReader r(buf_, rec->offset, rec->size);
        switch (rec->tag) {
        case HwpTag::TRACK_CHANGE: {
            // [한글] 종류(16 넣음, 17 지움, 18·19 모양 바꿈) 2바이트, 날짜 등 20바이트, 그다음 감춤 여부.
            // Type (17 is a deletion), 20 bytes of date and author, then whether it is hidden.
            const int32_t type = r.readU16();
            bool hidden = false;
            if (type == 17 && r.remaining() >= 24) {
                r.skip(20);
                hidden = r.readU32() == 1;
            }
            hiddenChanges_.push_back(hidden);
            break;
        }
        case HwpTag::DOCUMENT_PROPERTIES: {
            // [한글] 구역 수 다음에 문서의 시작 번호 여섯 개 (규격 표 14): 쪽, 각주, 미주, 그림, 표, 수식.
            if (r.remaining() >= 14) {
                r.readU16();
                for (int32_t& n : info.beginNumbers) n = r.readU16();
            }
            break;
        }
        case HwpTag::ID_MAPPINGS: {
            r.readI32(); // bin data count
            for (int32_t i = 0; i < model::LANG_COUNT; i++) {
                faceCounts[i] = r.readI32();
            }
            haveMappings = true;
            break;
        }
        case HwpTag::BIN_DATA: {
            model::BinDataItem b;
            // Pictures refer to the record order; the stored number names the stream.
            b.id = static_cast<int32_t>(info.binData.size()) + 1;
            try {
                int32_t attr = r.readU16();
                b.type = static_cast<model::BinDataType>(attr & 0xF);
                b.compression = (attr >> 4) & 0x3;
                if (b.type == model::BinDataType::Link) {
                    b.linkPath = r.readHwpString();
                    r.readHwpString();
                } else {
                    b.storageId = r.readU16();
                    b.extension = r.readHwpString();
                }
            } catch (const HwpException&) {
                // Truncated record: keep defaults so later ids stay aligned.
            }
            info.binData.push_back(b);
            break;
        }
        case HwpTag::FACE_NAME: {
            model::FaceName f;
            try {
                int32_t attr = r.readU8();
                f.name = r.readHwpString();
                f.type = attr & 0x03;
                if ((attr & 0x80) != 0 && r.hasRemaining()) {
                    f.substituteType = r.readU8();
                    f.substituteName = r.readHwpString();
                }
            } catch (const HwpException&) {
                // Truncated record: keep defaults so later ids stay aligned.
            }
            // Distribute faces over the 7 language tables using the ID_MAPPINGS counts.
            int32_t lang = 0;
            int32_t acc = 0;
            if (haveMappings) {
                while (lang < model::LANG_COUNT - 1 && faceIndex >= acc + faceCounts[lang]) {
                    acc += faceCounts[lang];
                    lang++;
                }
            }
            info.faceNames[lang].push_back(f);
            faceIndex++;
            break;
        }
        case HwpTag::BORDER_FILL: {
            model::BorderFill bf;
            try {
                bf.attr = r.readU16();
                model::BorderLine* lines[4] = {&bf.left, &bf.right, &bf.top, &bf.bottom};
                for (int32_t i = 0; i < 4; i++) {
                    lines[i]->type = r.readU8();
                    lines[i]->width = r.readU8();
                    lines[i]->color = static_cast<int32_t>(r.readU32());
                }
                bf.diagonal.type = r.readU8();
                bf.diagonal.width = r.readU8();
                bf.diagonal.color = static_cast<int32_t>(r.readU32());
                if (r.remaining() >= 4) {
                    int32_t alpha = 0;
                    readFill(r, bf, alpha);
                    bf.alpha = alpha;
                }
            } catch (const HwpException&) {
                // Truncated record: keep defaults so later ids stay aligned.
            }
            info.borderFills.push_back(bf);
            break;
        }
        case HwpTag::TAB_DEF: {
            model::TabDef td;
            try {
                int32_t attr = static_cast<int32_t>(r.readU32());
                td.autoTabLeft = (attr & 1) != 0;
                td.autoTabRight = (attr & 2) != 0;
                int64_t count = r.readU32();
                for (int64_t i = 0; i < count && r.remaining() >= 8; i++) {
                    model::TabStop t;
                    t.position = static_cast<int32_t>(r.readU32()) / 2;  // stored doubled like ParaShape margins
                    t.type = r.readU8();
                    t.leader = r.readU8();
                    r.readU16();
                    td.stops.push_back(t);
                }
            } catch (const HwpException&) {
                // keep what was read
            }
            info.tabDefs.push_back(td);
            break;
        }
        case HwpTag::CHAR_SHAPE: {
            model::CharShape cs;
            try {
                for (int32_t i = 0; i < model::LANG_COUNT; i++) cs.faceIds[i] = r.readU16();
                for (int32_t i = 0; i < model::LANG_COUNT; i++) cs.ratios[i] = r.readU8();
                for (int32_t i = 0; i < model::LANG_COUNT; i++) cs.spacings[i] = r.readI8();
                for (int32_t i = 0; i < model::LANG_COUNT; i++) cs.relSizes[i] = r.readU8();
                for (int32_t i = 0; i < model::LANG_COUNT; i++) cs.offsets[i] = r.readI8();
                cs.baseSize = r.readI32();
                if (cs.baseSize > 409600) cs.baseSize = 1000;  // 4096pt 를 넘는 깨진 값. A damaged value.
                cs.attr = r.readU32();
                cs.shadowX = r.readI8();
                cs.shadowY = r.readI8();
                cs.textColor = static_cast<int32_t>(r.readU32());
                cs.underlineColor = static_cast<int32_t>(r.readU32());
                cs.shadeColor = static_cast<int32_t>(r.readU32());
                cs.shadowColor = static_cast<int32_t>(r.readU32());
                if (r.remaining() >= 2) cs.borderFillId = r.readU16();
                if (r.remaining() >= 4) cs.strikeColor = static_cast<int32_t>(r.readU32());
            } catch (const HwpException&) {
                // Truncated record: keep defaults so later ids stay aligned.
            }
            info.charShapes.push_back(cs);
            break;
        }
        case HwpTag::PARA_SHAPE: {
            model::ParaShape ps;
            try {
                ps.attr1 = r.readU32();
                ps.leftMargin = r.readI32();
                ps.rightMargin = r.readI32();
                ps.indent = r.readI32();
                ps.spacingBefore = r.readI32();
                ps.spacingAfter = r.readI32();
                ps.lineSpacing = r.readI32();
                ps.lineSpacingType = static_cast<model::LineSpacingType>(ps.attr1 & 0x3);
                ps.tabDefId = r.readU16();
                ps.numberingId = r.readU16();
                ps.borderFillId = r.readU16();
                for (int32_t i = 0; i < 4; i++) ps.borderSpacing[i] = r.readI16();
                if (r.remaining() >= 4) ps.attr2 = r.readU32();
                if (r.remaining() >= 8) {
                    ps.attr3 = r.readU32();
                    ps.lineSpacing = static_cast<int32_t>(r.readU32());
                    ps.lineSpacingType = static_cast<model::LineSpacingType>(ps.attr3 & 0x1F);
                }
            } catch (const HwpException&) {
                // Truncated record: keep defaults so later ids stay aligned.
            }
            // HWP 5.0 stores paragraph margins, indent and spacing at twice their HWPUNIT
            // value (HWPX keeps both: the HwpUnitChar <hp:case> branch holds the real values).
            ps.leftMargin /= 2;
            ps.rightMargin /= 2;
            ps.indent /= 2;
            ps.spacingBefore /= 2;
            ps.spacingAfter /= 2;
            if (ps.lineSpacingType != model::LineSpacingType::Percent) ps.lineSpacing /= 2;
            info.paraShapes.push_back(ps);
            break;
        }
        case HwpTag::NUMBERING: {
            model::Numbering nb;
            try {
                for (int32_t i = 0; i < 7; i++) {
                    readParaHead(r, nb.levels[i]);
                    int32_t len = r.readU16();
                    for (int32_t k = 0; k < len; k++) nb.levels[i].format.push_back(static_cast<char16_t>(r.readU16()));
                }
                r.readU16();  // start number of the whole numbering
                for (int32_t i = 0; i < 7 && r.remaining() >= 4; i++) nb.levels[i].start = static_cast<int32_t>(r.readU32());
                // HWP 2018+: levels 8-10 follow with their start numbers.
                for (int32_t i = 7; i < model::Numbering::LEVELS && r.remaining() >= 14; i++) {
                    readParaHead(r, nb.levels[i]);
                    int32_t len = r.readU16();
                    for (int32_t k = 0; k < len && r.remaining() >= 2; k++) {
                        nb.levels[i].format.push_back(static_cast<char16_t>(r.readU16()));
                    }
                }
                for (int32_t i = 7; i < model::Numbering::LEVELS && r.remaining() >= 4; i++) {
                    nb.levels[i].start = static_cast<int32_t>(r.readU32());
                }
            } catch (const HwpException&) {
                // keep what was read
            }
            info.numberings.push_back(nb);
            break;
        }
        case HwpTag::BULLET: {
            model::Bullet b;
            try {
                readParaHead(r, b.head);
                b.bulletChar = static_cast<char16_t>(r.readU16());
            } catch (const HwpException&) {
                // keep what was read
            }
            info.bullets.push_back(b);
            break;
        }
        case HwpTag::STYLE: {
            model::Style st;
            try {
                st.name = r.readHwpString();
                st.englishName = r.readHwpString();
                st.type = r.readU8();
                r.readU8();  // next style
                r.readI16(); // language
                st.paraShapeId = r.readU16();
                st.charShapeId = r.readU16();
            } catch (const HwpException&) {
                // Truncated record: keep defaults so later ids stay aligned.
            }
            info.styles.push_back(st);
            break;
        }
        default:
            break;
        }
    }
}

// [한글] BinData 스트림(BIN0001.jpg 등)을 읽는다. 압축 표시가 있어도 실제로는 압축하지 않은 경우가 있어 그대로 둔다.
void HwpParser::parseBinDataStreams() {
    std::vector<std::string> paths = cfb_.streamPaths();
    for (model::BinDataItem& b : doc_.docInfo.binData) {
        if (b.type == model::BinDataType::Link) continue;
        char name[32];
        std::snprintf(name, sizeof(name), "BIN%04X.", b.storageId);
        std::string wanted = toLowerAscii(std::string("BinData/") + name + u16ToAscii(b.extension));
        std::string found;
        for (const std::string& p : paths) {
            if (toLowerAscii(p) == wanted) {
                found = p;
                break;
            }
        }
        if (found.empty()) {
            // 확장자가 없거나 다른 이름: 같은 번호의 스트림 (BIN0001, BIN0001.xxx).
            std::snprintf(name, sizeof(name), "BIN%04X", b.storageId);
            std::string stem = toLowerAscii(std::string("BinData/") + name);
            for (const std::string& p : paths) {
                std::string lp = toLowerAscii(p);
                if (lp == stem || (lp.size() > stem.size() && lp.compare(0, stem.size(), stem) == 0 && lp[stem.size()] == '.')) {
                    found = p;
                    break;
                }
            }
        }
        if (found.empty()) continue;
        std::vector<uint8_t> raw = cfb_.readStream(found);
        if (!passwordKey_.empty()) raw = crypto::HwpCrypto::decryptHwp5Stream(raw, passwordKey_);
        bool comp = b.compression == 1 || (b.compression == 0 && compressed_);
        if (comp) {
            try {
                b.data = io::Inflate::inflateRaw(raw);
            } catch (const HwpException&) {
                b.data = raw; // some writers store uncompressed data despite the flag
            }
        } else {
            b.data = raw;
        }
    }
}

// ---------------------------------------------------------------- BodyText

// [한글] 구역 스트림의 레코드 트리를 읽어 문단 목록으로. 첫 구역 정의가 이 구역의 용지 크기를 정한다.
void HwpParser::parseSection(const std::vector<uint8_t>& stream, model::Section& section) {
    buf_ = stream;
    std::vector<std::shared_ptr<Record>> records = Record::readTree(buf_);
    size_t index = 0;
    section.paragraphs = parseParagraphRun(records, index, -1);
    // [한글] 마지막 쪽·임의 쪽 바탕쪽(한글 2010 이후)은 구역 정의 아래가 아니라 구역 문단의 머리 아래에
    // LIST_HEADER + 문단들로 저장된다. LIST_HEADER 의 바탕쪽 정보(쪽 크기 뒤 18번째 바이트의 u16)는
    // 3 이면 마지막 쪽, 4 이상이면 임의 쪽(그 값 - 3 번째 쪽)이고, 22번째 바이트의 0번 비트가 '겹치게 하기'다.
    // Last-page and optional master pages are stored as a LIST_HEADER and paragraphs under a
    // paragraph header of the section: the u16 at byte 18 is 3 for the last page and 3 + n for
    // the optional page n; bit 0 of byte 22 draws it over the usual master page.
    model::SectionDefControl* secDef = nullptr;
    for (model::Paragraph& p : section.paragraphs) {
        for (auto& c : p.controls) {
            if (secDef == nullptr && c->kind() == ControlKind::SectionDef) {
                secDef = static_cast<model::SectionDefControl*>(c.get());
            }
        }
    }
    for (size_t r = 0; r < records.size() && secDef != nullptr; r++) {
        if (records[r]->tag != HwpTag::PARA_HEADER) continue;
        const std::vector<std::shared_ptr<Record>>& ch = records[r]->children;
        for (size_t i = 0; i < ch.size();) {
            const Record& lh = *ch[i];
            i++;
            if (lh.tag != HwpTag::LIST_HEADER || lh.size < 24) continue;
            ByteReader br(buf_, lh.offset, lh.size);
            int32_t count = br.readU16();
            br.skip(16);  // attr, (u16), text width, text height, text/number references
            int32_t kind = br.readU16();
            br.skip(2);
            int32_t flags = br.readU8();
            int32_t type = kind >= 4 ? 4 : kind;
            secDef->lists.push_back(parseParagraphRun(ch, i, count > 0 ? count : -1));
            // 이름 없이 덧붙은 목록이 있으면 종류 표를 목록 수에 맞춘 뒤 이 바탕쪽을 넣는다.
            while (secDef->masterPageTypes.size() + 1 < secDef->lists.size()) secDef->masterPageTypes.push_back(4);
            while (secDef->masterPageNumbers.size() + 1 < secDef->lists.size()) secDef->masterPageNumbers.push_back(0);
            while (secDef->masterPageDuplicate.size() + 1 < secDef->lists.size()) secDef->masterPageDuplicate.push_back(0);
            secDef->masterPageTypes.push_back(type);
            secDef->masterPageNumbers.push_back(kind >= 4 ? kind - 3 : 0);
            secDef->masterPageDuplicate.push_back((flags & 1) != 0 ? 1 : 0);
        }
    }
    // The first section definition sets the page size of this section.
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

// [한글] 같은 수준의 문단 레코드들을 문단으로 읽는다. 깨진 문단은 빼고 나머지를 쓴다. 비정상적으로 깊은 중첩은 건너뛴다.
std::vector<model::Paragraph> HwpParser::parseParagraphRun(const std::vector<std::shared_ptr<Record>>& siblings,
                                                           size_t& index, int32_t maxCount) {
    std::vector<model::Paragraph> out;
    int32_t taken = 0;
    std::vector<model::LineSeg> handed;  // 지운 문단이 남긴 줄
    nesting_++;
    while (index < siblings.size() && siblings[index]->tag == HwpTag::PARA_HEADER) {
        if (maxCount >= 0 && taken >= maxCount) break;
        taken++;
        // Objects nested deeper than any real document are left out: this bounds the stack.
        if (nesting_ > MAX_NESTING) {
            doc_.damaged = true;
            index++;
            continue;
        }
        try {
            model::Paragraph para = parseParagraph(*siblings[index]);
            // [한글] 끝까지 지워져 감춰진 문단은 줄도 차지하지 않는다. 다음 문단과 한 줄로 이어졌으면 저장된 줄은 지운 문단에
            // 있으므로 넘겨준다 (한컴 PDF로 확인).
            // A paragraph deleted whole takes no line. Joined to the next one, it may hold the stored line of both.
            const bool gone = deletedParagraph_ && index + 1 < siblings.size() && siblings[index + 1]->tag == HwpTag::PARA_HEADER
                && (maxCount < 0 || taken < maxCount);
            if (!handed.empty() && para.lineSegs.empty()) para.lineSegs = handed;
            handed.clear();
            if (gone) {
                if (para.lineSegs.size() == 1) handed = para.lineSegs;
            } else {
                out.push_back(std::move(para));
            }
        } catch (const HwpException&) {
            doc_.damaged = true;  // a damaged paragraph is left out, the rest is kept
        }
        index++;
    }
    nesting_--;
    return out;
}

// [한글] 문단 하나: 머리(모양, 스타일, 나눔), 텍스트, 글자 모양 바뀌는 곳, 줄 정보(LineSeg), 컨트롤들.
model::Paragraph HwpParser::parseParagraph(const Record& header) {
    model::Paragraph para;
    if (header.size >= 12) {
        ByteReader r(buf_, header.offset, header.size);
        r.readU32(); // char count
        r.readU32(); // control mask
        para.paraShapeId = r.readU16();
        para.styleId = r.readU8();
        para.breakType = r.readU8();
    }

    // Controls first: the k-th extended control character in the text maps to the k-th CTRL_HEADER.
    std::vector<std::shared_ptr<Control>> ctrls;
    for (const auto& child : header.children) {
        if (child->tag == HwpTag::CTRL_HEADER) {
            try {
                ctrls.push_back(parseControl(*child));
            } catch (const HwpException&) {
                // Damaged control: keep a placeholder so text/control pairing stays in step.
                ctrls.push_back(std::make_shared<model::GenericControl>(ControlKind::Other, 0));
            }
        }
    }

    // [한글] 변경 추적에서 지운 글자 가운데 감추기로 저장된 것은 인쇄되지 않으므로 넣지 않는다 (HWPX의 hide="1"과 같음).
    // 저장된 줄 정보는 이미 감춘 모습의 것이다.
    // Deleted text recorded as hidden is not printed; the stored lines already leave it out.
    std::vector<int64_t> deleted;  // 시작, 끝 쌍
    for (const auto& child : header.children) {
        if (child->tag != HwpTag::PARA_RANGE_TAG) continue;
        ByteReader r(buf_, child->offset, child->size);
        while (r.remaining() >= 12) {
            const int64_t a = r.readU32();
            const int64_t b = r.readU32();
            const int64_t tag = r.readU32();
            const size_t id = static_cast<size_t>(tag & 0xFFFFFF);
            if (((tag >> 24) & 0xFF) != 17 || id >= hiddenChanges_.size() || !hiddenChanges_[id]) continue;
            deleted.push_back(a);
            deleted.push_back(b);
        }
    }
    auto isDeleted = [&deleted](int64_t at) {
        for (size_t i = 0; i < deleted.size(); i += 2) {
            if (at >= deleted[i] && at < deleted[i + 1]) return true;
        }
        return false;
    };
    bool endDeleted = false;

    std::vector<int32_t> rawPos; // raw code-unit position of each text character
    size_t nextCtrl = 0;
    // 안내문뿐인 누름틀 안 (필드 시작 3 ~ 필드 끝 4): 글자를 넣지 않는다 (인쇄되지 않음).
    // 위치(pos)는 그대로 세어 글자 모양/줄 정보의 위치 대응은 유지된다.
    int32_t guideDepth = 0;
    for (const auto& child : header.children) {
        if (child->tag != HwpTag::PARA_TEXT) continue;
        ByteReader r(buf_, child->offset, child->size);
        int32_t units = child->size / 2;
        int32_t pos = 0;
        while (pos < units) {
            int32_t ch = r.readU16();
            if (guideDepth > 0 && ch >= 32) {
                para.reflow = true;
                pos++;
                continue;
            }
            if (!deleted.empty() && isDeleted(pos)) {
                if (ch == 13) endDeleted = true;
                if (ch >= 32 || isCharControl(ch)) {
                    pos++;
                    if (ch == 13) break;
                    continue;
                }
                // 지운 개체는 그리지 않는다. 필드와 구역 정의 등은 그대로 읽는다. / A deleted object is not drawn.
                if (ch == 9 || (isExtendedControl(ch) && nextCtrl < ctrls.size() && isObjectControl(*ctrls[nextCtrl]))) {
                    if (ch != 9) ctrls.erase(ctrls.begin() + static_cast<std::ptrdiff_t>(nextCtrl));
                    const int32_t skip = units - pos < 8 ? units - pos : 8;
                    r.skip((skip - 1) * 2);
                    pos += skip;
                    continue;
                }
            }
            if (ch >= 32) {
                if (oldPrivateUse_ && ch >= 0xA000 && ch <= 0xA8FF) {
                    // [한글] 5.0.1.5 까지의 문서는 한컴 사용자 영역 글자(U+F0000~)를 U+A000~ 로 적었다.
                    // Documents up to 5.0.1.5 stored Hancom's private-use characters (U+F0000..) at U+A000..
                    int32_t v = 0xF0000 + (ch - 0xA000) - 0x10000;
                    para.text.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
                    para.text.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
                    rawPos.push_back(pos);
                    rawPos.push_back(pos);
                    pos++;
                    continue;
                }
                para.text.push_back(static_cast<char16_t>(ch));
                rawPos.push_back(pos);
                pos++;
                continue;
            }
            if (isCharControl(ch)) {
                char16_t mapped = 0;
                if (ch == 10) mapped = u'\n';
                else if (ch == 24) mapped = u'-';  // [한글] 하이픈: 줄 가운데서도 보인다 (목차 점선 "-----" 등)
                else if (ch == 30) mapped = 0x00A0;
                else if (ch == 31) mapped = 0x2007;
                if (mapped != 0 && guideDepth == 0) {
                    para.text.push_back(mapped);
                    rawPos.push_back(pos);
                }
                pos++;
                if (ch == 13) break; // paragraph end
                continue;
            }
            // Inline or extended control: 8 code units.
            if (ch == 9) {
                if (guideDepth == 0) {
                    para.text.push_back(u'\t');
                    rawPos.push_back(pos);
                }
            } else if (ch == 4) {
                if (guideDepth > 0) guideDepth--;  // 필드 끝
            } else if (isExtendedControl(ch) && nextCtrl < ctrls.size()) {
                const std::shared_ptr<Control>& c = ctrls[nextCtrl++];
                if (ch == 3) {
                    // 필드 시작: 안내문 누름틀이면 끝까지 글자를 뺀다. 다른 필드도 깊이를 맞춰 센다.
                    const auto* g = dynamic_cast<const model::GenericControl*>(c.get());
                    if (guideDepth > 0 || (g != nullptr && g->guideField)) guideDepth++;
                }
                const auto* dut = dynamic_cast<const model::GenericControl*>(c.get());
                if (dut != nullptr && guideDepth == 0 && !dut->dutMain.empty()) {
                    // 덧말: 본문 글자는 문단 글자로 넣고 (같은 위치), 덧말은 그 범위에 붙여 둔다.
                    model::Paragraph::Ruby ruby = dut->dutRuby;
                    ruby.start = static_cast<int32_t>(para.text.size());
                    for (char16_t m : dut->dutMain) {
                        para.text.push_back(m);
                        rawPos.push_back(pos);
                    }
                    ruby.end = static_cast<int32_t>(para.text.size());
                    if (!ruby.text.empty()) para.rubies.push_back(ruby);
                } else if (isObjectControl(*c)) {
                    para.text.push_back(model::OBJECT_CHAR);
                    rawPos.push_back(pos);
                } else if (model::isFieldControl(c->kind())) {
                    para.text.push_back(model::FIELD_CHAR);
                    rawPos.push_back(pos);
                }
            }
            int32_t skip = units - pos < 8 ? units - pos : 8;
            r.skip((skip - 1) * 2);
            pos += skip;
        }
    }
    para.controls = ctrls;
    deletedParagraph_ = endDeleted && para.text.empty() && para.controls.empty();

    auto toIndex = [&rawPos](int64_t raw) -> int32_t {
        int32_t i = 0;
        while (i < static_cast<int32_t>(rawPos.size()) && rawPos[i] < raw) i++;
        return i;
    };

    for (const auto& child : header.children) {
        ByteReader r(buf_, child->offset, child->size);
        if (child->tag == HwpTag::PARA_CHAR_SHAPE) {
            while (r.remaining() >= 8) {
                model::CharShapeRun run;
                run.start = toIndex(r.readU32());
                run.charShapeId = static_cast<int32_t>(r.readU32());
                para.charShapeRuns.push_back(run);
            }
        } else if (child->tag == HwpTag::PARA_RANGE_TAG) {
            // Range tags: start, end, then a type (high byte; 2 is the highlighter pen) and its colour.
            while (r.remaining() >= 12) {
                int64_t a = r.readU32();
                int64_t b = r.readU32();
                int64_t tag = r.readU32();
                if (((tag >> 24) & 0xFF) != 2) continue;
                model::Paragraph::Highlight h;
                h.start = toIndex(a);
                h.end = toIndex(b);
                h.color = static_cast<int32_t>(tag & 0xFFFFFF);
                if (h.end > h.start) para.highlights.push_back(h);
            }
        } else if (child->tag == HwpTag::PARA_LINE_SEG) {
            while (r.remaining() >= 36) {
                model::LineSeg ls;
                ls.textStart = toIndex(r.readU32());
                ls.vertPos = r.readI32();
                ls.lineHeight = r.readI32();
                ls.textHeight = r.readI32();
                ls.baselineGap = r.readI32();
                ls.lineSpacing = r.readI32();
                ls.columnStart = r.readI32();
                ls.segmentWidth = r.readI32();
                ls.flags = r.readU32();
                para.lineSegs.push_back(ls);
            }
        }
    }
    return para;
}

// [한글] 개체 공통 머리: 속성(글자처럼, 기준, 감싸기, 쪽 나눔 등), 위치, 크기, z 순서, 바깥 여백.
void HwpParser::parsePlacement(const Record& ctrl, model::ObjectPlacement& p) {
    ByteReader r(buf_, ctrl.offset, ctrl.size);
    if (r.remaining() < 4 + 24) return;
    r.readU32(); // ctrl id
    p.attr = r.readU32();
    p.vertOffset = r.readI32();
    p.horzOffset = r.readI32();
    p.width = static_cast<int32_t>(r.readU32());
    p.height = static_cast<int32_t>(r.readU32());
    p.zOrder = r.readI32();
    if (r.remaining() >= 8) {
        for (int32_t i = 0; i < 4; i++) p.outerMargin[i] = r.readI16();
    }
    p.widthRelTo = std::min<int32_t>(4, static_cast<int32_t>((p.attr >> 15) & 0x7));
    p.heightRelTo = std::min<int32_t>(2, static_cast<int32_t>((p.attr >> 18) & 0x3));
}

// [한글] 컨트롤 하나를 ID 로 나눠 읽는다: 구역/단 정의, 표, 그리기 개체, 머리말/꼬리말, 각주/미주, 번호, 쪽 감추기, 필드 등.
std::shared_ptr<Control> HwpParser::parseControl(const Record& ctrl) {
    int64_t id = 0;
    {
        ByteReader r(buf_, ctrl.offset, ctrl.size);
        if (r.remaining() >= 4) id = r.readU32();
    }

    if (id == ctrlId('s', 'e', 'c', 'd')) {
        auto sec = std::make_shared<model::SectionDefControl>();
        {
            ByteReader r(buf_, ctrl.offset, ctrl.size);
            r.skip(4);
            if (r.remaining() >= 6) {
                int64_t attr = r.readU32();
                sec->hideFirstEmptyLine = (attr & (1LL << 19)) != 0;
                // [한글] 16-18번 비트: 본문 글자 방향 (0 가로, 1·2 세로).
                sec->textDirection = static_cast<int32_t>((attr >> 16) & 0x7);
                sec->firstPageHide = static_cast<int32_t>(attr & 0x3F);
                // [한글] 8번 비트: 첫 쪽에만 테두리, 9번 비트: 첫 쪽에만 배경.
                if ((attr & (1LL << 8)) != 0) sec->firstPageOnly |= 8;
                if ((attr & (1LL << 9)) != 0) sec->firstPageOnly |= 16;
                // Master pages present, stored in this order: every page, even, odd.
                for (int32_t t = 0; t < 3; t++) {
                    if ((attr & (1LL << (29 + t))) != 0) sec->masterPageTypes.push_back(t);
                }
                sec->columnGap = r.readI16();
                if (r.remaining() >= 10) {
                    // [한글] 세로 줄맞춤(줄 격자) 간격, 가로 줄맞춤 간격, 기본 탭 간격.
                    sec->lineGrid = r.readU16();
                    r.skip(6);  // character grid, default tab
                    sec->outlineNumberingId = r.readU16();
                    // [한글] 구역의 시작 번호 (규격 표 129): 쪽, 그림, 표, 수식. 0 이면 앞 구역에 이어서 센다.
                    if (r.remaining() >= 8) {
                        for (int32_t& n : sec->startNumbers) n = r.readU16();
                    }
                }
            }
        }
        int32_t noteShapes = 0;
        bool pageBorderRead = false;
        for (const auto& c : ctrl.children) {
            if (c->tag == HwpTag::FOOTNOTE_SHAPE && c->size >= 26 && noteShapes < 2) {
                // attr, user symbol, prefix, suffix, start number, separator length (i32),
                // above, below, between (u16), line type, line width (u8), colour.
                model::NoteShape& ns = noteShapes == 0 ? sec->footnoteShape : sec->endnoteShape;
                noteShapes++;
                ByteReader r(buf_, c->offset, c->size);
                int64_t attr = r.readU32();
                ns.placement = static_cast<int32_t>((attr >> 8) & 0x3);
                ns.numberFormat = static_cast<int32_t>(attr & 0xFF);
                ns.userChar = static_cast<char16_t>(r.readU16());
                ns.prefix = static_cast<char16_t>(r.readU16());
                ns.suffix = static_cast<char16_t>(r.readU16());
                ns.startNumber = r.readU16();
                ns.numbering = static_cast<int32_t>((attr >> 10) & 0x3);
                ns.lineLength = r.readI32();
                ns.aboveLine = r.readU16();
                ns.belowLine = r.readU16();
                ns.betweenNotes = r.readU16();
                ns.lineType = r.readU8();
                ns.lineWidth = r.readU8();
                ns.lineColor = static_cast<int32_t>(r.readU32() & 0xFFFFFF);
            }
            if (c->tag == HwpTag::PAGE_BORDER_FILL && c->size >= 14 && !pageBorderRead) {
                // The first record holds both pages: attr (bit 0 reference, 1/2 header/footer
                // inside), offsets left, right, top, bottom, border fill id. Hancom measures the
                // offsets from the body when bit 0 is set (HWPX textBorder="PAPER") and from the
                // paper edge when it is clear, as its own output shows.
                pageBorderRead = true;
                ByteReader r(buf_, c->offset, c->size);
                int64_t attr = r.readU32();
                model::PageBorder& pb = sec->pageBorder;
                pb.paper = (attr & 1) == 0;
                pb.headerInside = (attr & 2) != 0;
                pb.footerInside = (attr & 4) != 0;
                // [한글] 3~4번 비트: 배경을 채울 영역 (0 종이, 1 쪽, 2 테두리).
                pb.fillArea = static_cast<int32_t>((attr >> 3) & 0x3);
                for (int32_t k = 0; k < 4; k++) pb.offset[k] = r.readI16();
                pb.borderFillId = r.readU16();
            }
            if (c->tag == HwpTag::PAGE_DEF && c->size >= 40) {
                ByteReader r(buf_, c->offset, c->size);
                model::PageDef& pd = sec->pageDef;
                pd.width = static_cast<int32_t>(r.readU32());
                pd.height = static_cast<int32_t>(r.readU32());
                pd.marginLeft = static_cast<int32_t>(r.readU32());
                pd.marginRight = static_cast<int32_t>(r.readU32());
                pd.marginTop = static_cast<int32_t>(r.readU32());
                pd.marginBottom = static_cast<int32_t>(r.readU32());
                pd.marginHeader = static_cast<int32_t>(r.readU32());
                pd.marginFooter = static_cast<int32_t>(r.readU32());
                pd.marginGutter = static_cast<int32_t>(r.readU32());
                pd.attr = r.readU32();
            }
        }
        collectLists(ctrl.children, *sec); // master pages
        // Lists the attribute does not name (later Hancom versions: last page, optional page).
        while (sec->masterPageTypes.size() < sec->lists.size()) sec->masterPageTypes.push_back(4);
        return sec;
    }

    if (id == ctrlId('t', 'b', 'l', ' ')) {
        auto table = std::make_shared<model::TableControl>();
        parsePlacement(ctrl, table->placement);
        parseTable(ctrl, *table);
        return table;
    }

    if (id == ctrlId('g', 's', 'o', ' ')) {
        std::shared_ptr<Control> shape;
        for (const auto& c : ctrl.children) {
            if (c->tag == HwpTag::SHAPE_COMPONENT) {
                shape = parseShapeComponent(*c, 0);
                break;
            }
        }
        if (!shape) shape = std::make_shared<model::GenericControl>(ControlKind::Shape, id);
        // Caption: LIST_HEADER + paragraphs directly under the CTRL_HEADER.
        const std::vector<std::shared_ptr<Record>>& ch = ctrl.children;
        for (size_t i = 0; i < ch.size();) {
            if (ch[i]->tag == HwpTag::LIST_HEADER) {
                readCaption(*ch[i], *shape, static_cast<int32_t>(shape->lists.size()));
                i++;
                shape->lists.push_back(parseParagraphRun(ch, i, -1));
            } else {
                i++;
            }
        }
        // The object placement (position on the page) lives in the CTRL_HEADER.
        if (shape->kind() == ControlKind::Picture) {
            auto& pic = static_cast<model::PictureControl&>(*shape);
            parsePlacement(ctrl, pic.placement);
            model::useCurrentSize(pic.placement, pic.geometry);
        } else {
            auto& g = static_cast<model::GenericControl&>(*shape);
            parsePlacement(ctrl, g.placement);
            g.hasPlacement = true;
            model::useCurrentSize(g.placement, g.geometry);
            model::adoptCurrentSize(g);
        }
        return shape;
    }

    if (id == ctrlId('f', 'o', 'r', 'm')) {
        // [한글] 양식 개체: 위치·크기는 CTRL_HEADER, 속성은 FORM_OBJECT 레코드의 글자열
        // ("CommonSet:set:..:Name:wstring:9:CheckBox1 ForeColor:int:0 ... Caption:wstring:5:..."). 앞 4바이트가
        // 종류 ("tbc+" 선택 상자, "tbr+" 라디오 단추, "tde+" 입력 상자, "bmc+" 콤보 상자 등).
        // A form object: placement in the CTRL_HEADER, properties as text in the FORM_OBJECT record.
        auto g = std::make_shared<model::GenericControl>(ControlKind::Shape, id);
        parsePlacement(ctrl, g->placement);
        std::string type;
        std::u16string props;
        for (const auto& c : ctrl.children) {
            if (c->tag != HwpTag::FORM_OBJECT || c->size < 14) continue;
            for (int32_t k = 0; k < 4; k++) type.push_back(static_cast<char>(buf_[static_cast<size_t>(c->offset + k)]));
            ByteReader r(buf_, c->offset + 8, c->size - 8);
            r.readU32();  // property text length
            while (r.remaining() >= 2) {
                char16_t ch = static_cast<char16_t>(r.readU16());
                if (ch != 0) props.push_back(ch);
            }
            break;
        }
        // 속성 값: "이름:형식:값" (wstring 은 "이름:wstring:글자수:글자").
        auto value = [&props](const std::u16string& key) -> std::u16string {
            size_t at = props.find(key + u":");
            if (at == std::u16string::npos) return std::u16string();
            size_t typeEnd = props.find(u':', at + key.size() + 1);
            if (typeEnd == std::u16string::npos) return std::u16string();
            std::u16string kind = props.substr(at + key.size() + 1, typeEnd - at - key.size() - 1);
            size_t from = typeEnd + 1;
            if (kind == u"wstring") {
                size_t lenEnd = props.find(u':', from);
                if (lenEnd == std::u16string::npos) return std::u16string();
                size_t len = 0;
                for (size_t i = from; i < lenEnd; i++) {
                    if (props[i] < u'0' || props[i] > u'9') return std::u16string();
                    len = len * 10 + static_cast<size_t>(props[i] - u'0');
                }
                return props.substr(lenEnd + 1, len);
            }
            size_t end = props.find(u' ', from);
            return props.substr(from, end == std::u16string::npos ? std::u16string::npos : end - from);
        };
        auto number = [&value](const std::u16string& key, int64_t fallback) -> int64_t {
            std::u16string v = value(key);
            if (v.empty()) return fallback;
            int64_t n = 0;
            for (char16_t ch : v) {
                if (ch < u'0' || ch > u'9') return fallback;
                n = n * 10 + (ch - u'0');
            }
            return n;
        };
        int32_t kind = model::FORM_BUTTON;
        if (type == "tbc+") kind = model::FORM_CHECK;
        else if (type == "tbr+") kind = model::FORM_RADIO;
        else if (type == "tde+") kind = model::FORM_EDIT;
        else if (type == "bmc+") kind = model::FORM_COMBO;
        else if (type == "tsl+") kind = model::FORM_LIST;
        else if (type == "rbs+") kind = model::FORM_SCROLL;
        std::u16string caption = value(kind == model::FORM_EDIT ? u"Text" : u"Caption");
        int32_t charShape = static_cast<int32_t>(number(u"CharShapeID", 0));
        const std::vector<model::CharShape>& shapes = doc_.docInfo.charShapes;
        int32_t size = charShape >= 0 && charShape < static_cast<int32_t>(shapes.size())
                           ? shapes[static_cast<size_t>(charShape)].baseSize : 1000;
        // 색은 모델과 같은 COLORREF(0x00BBGGRR) 정수.
        model::makeFormBox(*g, kind, caption, number(u"Value", 0) == 1, charShape, size,
                           value(u"DrawFrame") != u"0", static_cast<int32_t>(number(u"ForeColor", 0)),
                           static_cast<int32_t>(number(u"BackColor", 0xFFFFFF)), number(u"BackStyle", 1) == 1);
        return g;
    }

    if (id == ctrlId('e', 'q', 'e', 'd')) {
        auto eq = std::make_shared<model::EquationControl>();
        parsePlacement(ctrl, eq->placement);
        for (const auto& c : ctrl.children) {
            if (c->tag != HwpTag::EQEDIT) continue;
            try {
                ByteReader r(buf_, c->offset, c->size);
                r.readU32();  // attributes
                eq->script = r.readHwpString();
                eq->fontSize = static_cast<int32_t>(r.readU32());
                eq->color = static_cast<int32_t>(r.readU32());
                eq->baseline = r.readI16();
                if (r.remaining() >= 4) {
                    r.readU16();
                    r.readHwpString();  // version
                    if (r.remaining() >= 2) eq->fontName = r.readHwpString();
                }
            } catch (const HwpException&) {
                // keep what was read
            }
        }
        collectLists(ctrl.children, *eq);  // caption
        return eq;
    }

    ControlKind kind = ControlKind::Other;
    if (id == ctrlId('c', 'o', 'l', 'd')) kind = ControlKind::ColumnDef;
    else if (id == ctrlId('h', 'e', 'a', 'd')) kind = ControlKind::Header;
    else if (id == ctrlId('f', 'o', 'o', 't')) kind = ControlKind::Footer;
    else if (id == ctrlId('f', 'n', ' ', ' ')) kind = ControlKind::Footnote;
    else if (id == ctrlId('e', 'n', ' ', ' ')) kind = ControlKind::Endnote;
    else if (id == ctrlId('a', 't', 'n', 'o')) kind = ControlKind::AutoNumber;
    else if (id == ctrlId('p', 'g', 'n', 'p')) kind = ControlKind::PageNumberPos;
    else if (id == ctrlId('p', 'g', 'h', 'd')) kind = ControlKind::PageHide;
    else if (id == ctrlId('n', 'w', 'n', 'o')) kind = ControlKind::NewNumber;
    else if (id == ctrlId('t', 'c', 'p', 's')) kind = ControlKind::Compose;
    auto generic = std::make_shared<model::GenericControl>(kind, id);
    try {
        ByteReader r(buf_, ctrl.offset, ctrl.size);
        r.skip(4);
        if (id == ctrlId('t', 'd', 'u', 't')) {
            // 덧말: 본문 [u16 길이][글자], 덧말 [u16 길이][글자], 위치, 크기 비율, 선택 사항, 스타일, 정렬 (각 u32).
            auto readStr = [&r](std::u16string& s) {
                int32_t len = r.remaining() >= 2 ? r.readU16() : 0;
                for (int32_t i = 0; i < len && r.remaining() >= 2; i++) {
                    char16_t ch = static_cast<char16_t>(r.readU16());
                    if (ch >= 32) s.push_back(ch);
                }
            };
            readStr(generic->dutMain);
            readStr(generic->dutRuby.text);
            if (r.remaining() >= 4) generic->dutRuby.position = static_cast<int32_t>(r.readU32());
            if (r.remaining() >= 4) generic->dutRuby.sizeRatio = static_cast<int32_t>(r.readU32());
            if (r.remaining() >= 8) r.skip(8);
            if (r.remaining() >= 4) generic->dutRuby.align = static_cast<int32_t>(r.readU32());
        } else if (id == ctrlId('%', 'c', 'l', 'k')) {
            // 누름틀: 속성 bit 15 는 "필드 내용이 수정됨". 0 이면 안의 글자는 안내문이다.
            if (r.remaining() >= 4) generic->guideField = (r.readU32() & 0x8000) == 0;
        } else if (kind == ControlKind::Compose) {
            // Length, the characters, then the frame type.
            int32_t len = r.remaining() >= 2 ? r.readU16() : 0;
            for (int32_t i = 0; i < len && r.remaining() >= 2; i++) {
                char16_t ch = static_cast<char16_t>(r.readU16());
                if (ch >= 32) generic->composeText.push_back(ch);
            }
            if (r.remaining() >= 1) generic->composeFrame = r.readU8();
            // Inner character size, then how the characters stand: 0 side by side, 1 overlapping.
            if (r.remaining() >= 2) {
                r.skip(1);
                generic->composeSpread = r.readU8() == 0;
            }
        } else if (kind == ControlKind::Header || kind == ControlKind::Footer) {
            if (r.remaining() >= 4) generic->applyPage = static_cast<int32_t>(r.readU32() & 0x3);
        } else if (kind == ControlKind::AutoNumber) {
            if (r.remaining() >= 4) {
                int64_t attr = r.readU32();
                generic->numberType = static_cast<int32_t>(attr & 0xF);
                generic->numberFormat = static_cast<int32_t>((attr >> 4) & 0xFF);
            }
        } else if (kind == ControlKind::ColumnDef) {
            if (r.remaining() >= 4) {
                int32_t attr = r.readU16();
                generic->columnType = attr & 0x3;
                generic->columnCount = (attr >> 2) & 0xFF;
                if (generic->columnCount < 1) generic->columnCount = 1;
                bool sameWidth = (attr & 0x1000) != 0;
                generic->columnGap = r.readI16();
                if (!sameWidth && generic->columnCount > 1 &&
                    r.remaining() >= static_cast<size_t>(4 * generic->columnCount)) {
                    // Columns of different widths: each column's width and the gap after it, as
                    // shares of 32768 (the body width).
                    for (int32_t k = 0; k < generic->columnCount; k++) {
                        generic->columnWidths.push_back(r.readU16());
                        generic->columnGaps.push_back(r.readU16());
                    }
                }
                // [한글] 이어서 속성 2(u16), 단 구분선 종류(u8)·굵기(u8)·색(u32).
                // Then a second attribute word and the separator line's type, width and colour.
                if (r.remaining() >= 8) {
                    r.readU16();
                    generic->columnLineType = r.readU8();
                    generic->columnLineWidth = r.readU8();
                    generic->columnLineColor = static_cast<int32_t>(r.readU32() & 0xFFFFFF);
                }
            }
        } else if (kind == ControlKind::PageHide) {
            if (r.remaining() >= 4) generic->hideFlags = static_cast<int32_t>(r.readU32() & 0x3F);
        } else if (kind == ControlKind::NewNumber) {
            if (r.remaining() >= 6) {
                generic->numberType = static_cast<int32_t>(r.readU32() & 0xF);
                generic->newNumber = r.readU16();
            }
        } else if (kind == ControlKind::PageNumberPos) {
            if (r.remaining() >= 12) {
                int64_t attr = r.readU32();
                generic->numberFormat = static_cast<int32_t>(attr & 0xFF);
                generic->pageNumberPosition = static_cast<int32_t>((attr >> 8) & 0xF);
                r.readU16();                         // user symbol
                r.readU16();                         // prefix
                r.readU16();                         // suffix
                if (r.remaining() >= 2) generic->sideChar = static_cast<char16_t>(r.readU16());
            }
        }
    } catch (const HwpException&) {
        // Short record: keep defaults.
    }
    collectLists(ctrl.children, *generic);
    return generic;
}

// [한글] 그리기 개체 (그림, 선, 사각형, 타원, 호, 다각형, 곡선, 글상자, 묶음, OLE, 수식, 차트). 묶음은 재귀.
std::shared_ptr<Control> HwpParser::parseShapeComponent(const Record& component, int32_t depth) {
    for (const auto& c : component.children) {
        if (c->tag == HwpTag::SHAPE_COMPONENT_PICTURE) {
            auto p = std::make_shared<model::PictureControl>();
            parseShapeHeader(component, p->geometry, depth);
            ByteReader r(buf_, c->offset, c->size);
            if (r.remaining() >= 12) {
                p->geometry.lineColor = static_cast<int32_t>(r.readU32());
                p->geometry.lineWidth = r.readI32();
                p->geometry.lineType = static_cast<int32_t>(r.readU32() & 0x3F);
                r.seek(0);
            }
            if (r.remaining() >= 73) {
                r.seek(44);
                p->cropLeft = r.readI32();
                p->cropTop = r.readI32();
                p->cropRight = r.readI32();
                p->cropBottom = r.readI32();
                // Image adjustments, contrast first as Hancom writes them (see the fill reader).
                r.seek(68);
                p->contrast = static_cast<int8_t>(r.readU8());
                p->brightness = static_cast<int8_t>(r.readU8());
                p->effect = r.readU8();
                p->binDataId = r.readU16();
                // [한글] 이어서 테두리 투명도(u8), 개체 번호(u32), 그림 효과 플래그(u32), 효과가 없으면 바로
                // 그림 원본 크기(너비·높이, HWPUNIT). 자르기 값은 이 원본 크기 기준이다 (96dpi 가 아닌 그림).
                // Original image size follows when the picture has no effects; crop values refer to it.
                if (r.remaining() >= 17) {
                    r.seek(78);
                    uint32_t effects = r.readU32();
                    int32_t ow = r.readI32();
                    int32_t oh = r.readI32();
                    if (effects == 0 && ow >= p->cropRight && oh >= p->cropBottom && ow > 0 && oh > 0) {
                        p->originalWidth = ow;
                        p->originalHeight = oh;
                    }
                }
            }
            return p;
        }
        // [한글] 동영상: 종류(u32, 0 로컬·1 웹), 로컬이면 동영상 BinData 번호(u16), 웹이면 태그 글(길이 u16 + 글자),
        // 그다음 미리보기 그림 BinData 번호(u16). 미리보기 그림에 재생 표시를 얹어 그린다.
        // A video: its preview picture with a play mark.
        if (c->tag == HwpTag::VIDEO_DATA) {
            auto p = std::make_shared<model::PictureControl>();
            p->video = true;
            parseShapeHeader(component, p->geometry, depth);
            ByteReader r(buf_, c->offset, c->size);
            if (r.remaining() >= 6) {
                uint32_t type = r.readU32();
                if (type == 0) {
                    r.readU16();
                } else {
                    int32_t len = r.readU16();
                    if (r.remaining() >= len * 2) r.skip(len * 2);
                }
                if (r.remaining() >= 2) p->binDataId = r.readU16();
            }
            return p;
        }
        if (c->tag == HwpTag::SHAPE_COMPONENT_OLE) {
            // Embedded object (chart, spreadsheet ...): drawn from the preview kept in its BinData.
            auto p = std::make_shared<model::PictureControl>();
            p->ole = true;
            parseShapeHeader(component, p->geometry, depth);
            ByteReader r(buf_, c->offset, c->size);
            if (c->size == 24) {
                // 속성을 2바이트로 쓴 변형 (일부 편집기가 만든 파일): 속성, 크기 x/y, BinData 번호, 테두리.
                r.readU16();
                r.readI32();
                r.readI32();
                p->binDataId = r.readU16();
                p->geometry.lineColor = static_cast<int32_t>(r.readU32());
                p->geometry.lineWidth = r.readI32();
                p->geometry.lineType = static_cast<int32_t>(r.readU32() & 0x3F);
            } else if (r.remaining() >= 14) {
                r.readU32();  // property
                r.readI32();  // extent x
                r.readI32();  // extent y
                if (c->size == 26) {
                    p->binDataId = r.readU16();
                    p->geometry.lineColor = static_cast<int32_t>(r.readU32());
                    p->geometry.lineWidth = r.readI32();
                    p->geometry.lineType = static_cast<int32_t>(r.readU32() & 0x3F);
                } else if (r.remaining() >= 4) {
                    p->binDataId = static_cast<int32_t>(r.readU32() & 0xFFFF);
                } else {
                    p->binDataId = r.readU16();
                }
            }
            return p;
        }
    }
    auto shape = std::make_shared<model::GenericControl>(ControlKind::Shape, 0);
    parseShapeHeader(component, shape->geometry, depth);
    size_t i = 0;
    const std::vector<std::shared_ptr<Record>>& ch = component.children;
    while (i < ch.size()) {
        const Record& rec = *ch[i];
        if (rec.tag == HwpTag::SHAPE_COMPONENT) {
            if (depth < 32) shape->children.push_back(parseShapeComponent(rec, depth + 1)); // grouped member
            i++;
        } else if (rec.tag == HwpTag::LIST_HEADER) {
            ByteReader r(buf_, rec.offset, rec.size);
            int32_t count = r.remaining() >= 2 ? r.readU16() : -1;
            if (r.remaining() >= 14) {
                r.seek(4);
                uint32_t listAttr = r.readU32();
                shape->textVertAlign = static_cast<int32_t>((listAttr >> 5) & 0x3);
                // [한글] 0~2번 비트: 글자 방향 (0 가로, 1 세로, 2 세로(모든 글자)).
                shape->textDirection = static_cast<int32_t>(listAttr & 0x7);
                for (int32_t k = 0; k < 4; k++) shape->textMargin[k] = r.readI16();
            }
            i++;
            shape->lists.push_back(parseParagraphRun(ch, i, count > 0 ? count : -1)); // text box
        } else {
            if (rec.tag >= HwpTag::SHAPE_COMPONENT_LINE && rec.tag <= HwpTag::SHAPE_COMPONENT_CURVE) {
                parseShapeData(rec, shape->geometry);
            }
            i++;
        }
    }
    return shape;
}

// [한글] 그리기 개체의 공통 머리: 원래 크기, 현재 크기, 대칭, 회전, 변환 행렬(이동·크기·회전 행렬들의 곱).
void HwpParser::parseShapeHeader(const Record& component, model::ShapeGeometry& g, int32_t depth) {
    g.inGroup = depth > 0;
    try {
        ByteReader r(buf_, component.offset, component.size);
        if (r.remaining() < 8) return;
        int64_t id1 = r.readU32();
        int64_t id2 = r.readU32();
        if (id1 != id2) r.seek(4);  // group members carry the id once
        r.readI32();                // offset x within the group
        r.readI32();                // offset y
        r.readU16();                // group level
        r.readU16();                // local version
        g.originalWidth = static_cast<int32_t>(r.readU32());
        g.originalHeight = static_cast<int32_t>(r.readU32());
        g.currentWidth = static_cast<int32_t>(r.readU32());
        g.currentHeight = static_cast<int32_t>(r.readU32());
        r.readU32();                // flip
        r.readI16();                // rotation angle
        r.readI32();                // rotation centre
        r.readI32();
        // Rendering matrices: a translation, then (scale, rotation) pairs; composed in order.
        int32_t count = r.readU16();
        double m[6];
        for (int32_t k = 0; k < 6; k++) m[k] = r.readF64();
        for (int32_t n = 0; n < count && n < 64; n++) {
            double scale[6];
            double rot[6];
            for (int32_t k = 0; k < 6; k++) scale[k] = r.readF64();
            for (int32_t k = 0; k < 6; k++) rot[k] = r.readF64();
            model::ShapeMath::compose(m, rot);
            model::ShapeMath::compose(m, scale);
        }
        for (int32_t k = 0; k < 6; k++) g.matrix[k] = m[k];
        if (id1 == model::ctrlId('$', 'c', 'o', 'n')) return;  // groups have no outline or fill
        if (r.remaining() >= 13) {
            g.lineColor = static_cast<int32_t>(r.readU32());
            g.lineWidth = r.readI32();
            int64_t lineAttr = r.readU32();
            g.lineType = static_cast<int32_t>(lineAttr & 0x3F);
            g.setLineEnds(lineAttr);
            r.readU8();  // outline style
        }
        if (r.remaining() >= 4) readFill(r, g.fill, g.fillAlpha);
        if (r.remaining() >= 16) {
            g.shadowType = static_cast<int32_t>(r.readU32() & 0xFF);
            g.shadowColor = static_cast<int32_t>(r.readU32() & 0xFFFFFF);
            g.shadowOffsetX = r.readI32();
            g.shadowOffsetY = r.readI32();
            if (r.remaining() >= 6) {
                r.readU32();  // instance id
                r.readU8();   // outline alpha
                g.shadowAlpha = r.readU8();
            }
        }
    } catch (const HwpException&) {
        // Short record: keep what was read.
    }
}

// [한글] 개체 종류별 모양 데이터 (점 좌표, 둥근 정도, 호 종류 등).
void HwpParser::parseShapeData(const Record& data, model::ShapeGeometry& g) {
    try {
        ByteReader r(buf_, data.offset, data.size);
        switch (data.tag) {
            case HwpTag::SHAPE_COMPONENT_LINE:
                g.type = model::ShapeGeometry::LINE;
                for (int32_t k = 0; k < 4; k++) g.points.push_back(r.readI32());
                // [한글] 연결선은 뒤에 종류(0~2 직선, 3~5 꺾임, 6~8 곡선), 이어진 개체와 자리 네 값, 점 목록(x, y, 점 종류)이 온다.
                // A connector goes on with its kind, the two objects it joins and the points it passes.
                // (직선은 끝에 2바이트 속성만 있다. / A plain line ends with two bytes of flags.)
                if (r.remaining() >= 24) {
                    const int64_t kind = r.readU32();
                    for (int32_t k = 0; k < 4; k++) r.readU32();
                    const int32_t count = static_cast<int32_t>(std::min<int64_t>(r.readU32(), r.remaining() / 10));
                    std::vector<int32_t> inner;
                    for (int32_t k = 0; k < count; k++) {
                        const int32_t x = r.readI32();
                        const int32_t y = r.readI32();
                        r.readU16();  // 점 종류 (첫 점 3, 안쪽 2, 마지막 26)
                        inner.push_back(x);
                        inner.push_back(y);
                    }
                    g.setConnector(static_cast<int32_t>(std::min<int64_t>(kind, 9) / 3), inner);
                }
                break;
            case HwpTag::SHAPE_COMPONENT_RECTANGLE:
                g.type = model::ShapeGeometry::RECT;
                g.roundRate = r.readU8();
                break;
            case HwpTag::SHAPE_COMPONENT_ELLIPSE:
                g.type = model::ShapeGeometry::ELLIPSE;
                break;
            case HwpTag::SHAPE_COMPONENT_ARC:
                g.type = model::ShapeGeometry::ARC;
                g.arcType = r.readU8();
                for (int32_t k = 0; k < 6; k++) g.points.push_back(r.readI32());
                break;
            case HwpTag::SHAPE_COMPONENT_POLYGON:
            case HwpTag::SHAPE_COMPONENT_CURVE: {
                g.type = data.tag == HwpTag::SHAPE_COMPONENT_POLYGON ? model::ShapeGeometry::POLYGON
                                                                     : model::ShapeGeometry::CURVE;
                int32_t count = r.readI32();
                if (count < 0) count = 0;
                count = std::min(count, r.remaining() / 8);
                for (int32_t k = 0; k < count; k++) {
                    g.points.push_back(r.readI32());
                    g.points.push_back(r.readI32());
                }
                if (g.type == model::ShapeGeometry::CURVE) {
                    for (int32_t k = 0; k + 1 < count && r.remaining() > 0; k++) g.segmentTypes.push_back(r.readU8());
                }
                break;
            }
            default:
                break;
        }
    } catch (const HwpException&) {
        // keep what was read
    }
}

// [한글] 채우기 정보: 단색·무늬, 그러데이션, 그림 채우기, 투명도.
void HwpParser::readFill(ByteReader& r, model::BorderFill& fill, int32_t& alpha) {
    fill.fillType = r.readU32();
    if (fill.fillType == 0) return;
    if ((fill.fillType & 0x1) != 0 && r.remaining() >= 12) {
        // A colour whose top byte is 0xFF is no colour (Hancom leaves such a fill transparent).
        auto colour = [](int64_t c) { return (c >> 24) == 0xFF ? -1 : static_cast<int32_t>(c); };
        fill.backgroundColor = colour(r.readU32());
        fill.patternColor = colour(r.readU32());
        fill.patternType = r.readI32();
    }
    if ((fill.fillType & 0x4) != 0 && r.remaining() >= 21) {
        // The specification lists INT16 fields; files use a byte and UINT32s.
        fill.gradientType = r.readU8();
        fill.gradientAngle = static_cast<int16_t>(r.readU32() & 0xFFFF);
        fill.gradientCenterX = static_cast<int16_t>(r.readU32() & 0xFFFF);
        fill.gradientCenterY = static_cast<int16_t>(r.readU32() & 0xFFFF);
        r.readU32();  // blur
        int64_t count = std::min<int64_t>(r.readU32(), 64);
        if (count > 2) {
            for (int64_t i = 0; i < count && r.remaining() >= 4; i++) r.readI32();  // stop positions
        }
        for (int64_t i = 0; i < count && r.remaining() >= 4; i++) {
            fill.gradientColors.push_back(static_cast<int32_t>(r.readU32()));
        }
    }
    if ((fill.fillType & 0x2) != 0 && r.remaining() >= 6) {
        fill.imageMode = r.readU8();
        // The specification lists brightness before contrast; Hancom writes contrast first
        // (its watermark preset, brightness 70 and contrast -50, is stored as CE 46).
        fill.imageContrast = static_cast<int8_t>(r.readU8());
        fill.imageBrightness = static_cast<int8_t>(r.readU8());
        fill.imageEffect = r.readU8();
        fill.imageBinDataId = r.readU16();
    }
    if (r.remaining() < 4) return;
    int64_t extra = r.readU32();  // additional properties (gradient blur centre)
    if (extra > 0) r.skip(static_cast<int32_t>(std::min<int64_t>(extra, r.remaining())));
    if (r.remaining() >= 1) alpha = r.readU8();
}

// [한글] 캡션 목록 머리 (위치, 너비, 간격).
void HwpParser::readCaption(const Record& header, Control& control, int32_t listIndex) {
    // Caption list header: paragraph count, list attributes, then (from byte 8) the caption
    // attributes (bits 0-1 side), width, gap and the longest line width.
    if (header.size < 18) return;
    ByteReader r(buf_, header.offset, header.size);
    r.seek(4);
    control.caption.vertAlign = static_cast<int32_t>((r.readU32() >> 5) & 0x3);
    int64_t attr = r.readU32();
    control.caption.list = listIndex;
    control.caption.side = static_cast<int32_t>(attr & 0x3);
    control.caption.width = static_cast<int32_t>(r.readU32());
    control.caption.gap = r.readI16();
}

// [한글] 컨트롤 아래의 문단 목록들(글상자 내용, 칸 내용 등)을 모은다.
void HwpParser::collectLists(const std::vector<std::shared_ptr<Record>>& children, Control& control) {
    size_t i = 0;
    while (i < children.size()) {
        const Record& rec = *children[i];
        if (rec.tag == HwpTag::LIST_HEADER) {
            ByteReader r(buf_, rec.offset, rec.size);
            int32_t count = r.remaining() >= 2 ? r.readU16() : -1;
            // [한글] 머리말·꼬리말 목록 속성의 5~6번 비트는 영역 안 세로 정렬 (0 위, 1 가운데, 2 아래).
            // Header/footer list: bits 5-6 of the attribute place the text in the area.
            if ((control.kind() == ControlKind::Header || control.kind() == ControlKind::Footer) &&
                control.lists.empty() && rec.size >= 8) {
                r.seek(4);
                static_cast<model::GenericControl&>(control).textVertAlign = static_cast<int32_t>((r.readU32() >> 5) & 0x3);
            }
            i++;
            control.lists.push_back(parseParagraphRun(children, i, count > 0 ? count : -1));
            continue;
        }
        i++;
    }
}

namespace {
/// 저장된 칸 높이보다 큰 여백을 가진 칸과 그 여백 (left, right, top, bottom).
/// A cell whose own margins are taller than its stored height, with those margins.
struct DoubtfulMargins {
    size_t cell;
    int32_t padding[4];
};

/// [한글] 칸 높이를 최소값(282)으로만 적은 표가 있다. 칸마다 자기 위아래 여백과 저장된 줄 높이를 더해 행 높이를 잡았을 때
/// 저장된 표 높이와 맞으면 그 여백은 진짜이므로 되살린다 (한컴 2024). 맞지 않으면 표 여백을 쓴 채로 둔다.
/// Some tables store only a token cell height. When rows made of the cells' own margins and stored
/// lines add up to the stored table height, those margins are real and are kept.
void keepCountedMargins(model::TableControl& table, const std::vector<DoubtfulMargins>& doubtful) {
    if (doubtful.empty() || table.rows <= 0) return;
    std::vector<int32_t> rows(static_cast<size_t>(table.rows), 0);
    size_t next = 0;
    for (size_t i = 0; i < table.cells.size(); i++) {
        const model::TableCell& cell = table.cells[i];
        // 여백이 의심스럽지 않은 칸은 저장 높이와 내용 높이 가운데 큰 값을 센다 (m043 답안표의 빈 행 두 개).
        // Cells whose margins are not in doubt count with the larger of their stored and content heights.
        const bool sure = next >= doubtful.size() || doubtful[next].cell != i;
        const int32_t* pad = sure ? cell.padding : doubtful[next].padding;
        if (!sure) next++;
        if (cell.rowSpan != 1 || cell.row < 0 || cell.row >= table.rows) continue;
        int32_t text = 0;
        for (const model::Paragraph& p : table.lists[static_cast<size_t>(cell.listIndex)]) {
            if (!p.lineSegs.empty()) text = std::max(text, p.lineSegs.back().vertPos + p.lineSegs.back().lineHeight);
        }
        int32_t& row = rows[static_cast<size_t>(cell.row)];
        row = std::max(row, std::max(text + pad[2] + pad[3], sure ? cell.height : 0));
    }
    int64_t total = 0;
    for (int32_t row : rows) total += row;
    if (std::llabs(total - table.placement.height) > table.rows) return;
    for (const DoubtfulMargins& d : doubtful) {
        model::TableCell& cell = table.cells[d.cell];
        for (int32_t k = 0; k < 4; k++) cell.padding[k] = d.padding[k];
        cell.ownMargins = true;
    }
}
} // namespace

// [한글] 표: 행/열 수, 쪽 나눔 방식, 칸 간격, 안쪽 여백, 행별 칸 수, 테두리, 칸마다 위치·병합·크기·문단 목록.
void HwpParser::parseTable(const Record& ctrl, model::TableControl& table) {
    const std::vector<std::shared_ptr<Record>>& ch = ctrl.children;
    size_t i = 0;
    // Caption (LIST_HEADER before TABLE) and the table record.
    while (i < ch.size() && ch[i]->tag != HwpTag::TABLE) {
        if (ch[i]->tag == HwpTag::LIST_HEADER) {
            readCaption(*ch[i], table, static_cast<int32_t>(table.lists.size()));
            i++;
            table.lists.push_back(parseParagraphRun(ch, i, -1));
            continue;
        }
        i++;
    }
    if (i >= ch.size()) return;
    {
        ByteReader r(buf_, ch[i]->offset, ch[i]->size);
        int64_t attr = r.readU32();
        table.pageBreak = static_cast<int32_t>(attr & 0x3) == 2 ? 2 : static_cast<int32_t>(attr & 0x3) == 0 ? 0 : 1;
        table.repeatHeader = (attr & 0x4) != 0;
        table.noAdjust = (attr & 0x8) != 0;
        table.rows = r.readU16();
        table.cols = r.readU16();
        table.cellSpacing = r.readI16();
        for (int32_t k = 0; k < 4; k++) table.padding[k] = r.readI16();
        for (int32_t k = 0; k < table.rows && r.remaining() >= 2; k++) r.readI16();
        if (r.remaining() >= 2) table.borderFillId = r.readU16();
        // Cell zones (5.0.1 and later): count, then start row/column, end row/column, border
        // fill (row first, as the same tables saved as HWPX show).
        int32_t zones = r.remaining() >= 2 ? r.readU16() : 0;
        for (int32_t k = 0; k < zones && r.remaining() >= 10; k++) {
            model::TableControl::Zone z;
            z.row0 = r.readU16();
            z.col0 = r.readU16();
            z.row1 = r.readU16();
            z.col1 = r.readU16();
            z.borderFillId = r.readU16();
            table.zones.push_back(z);
        }
    }
    i++;
    std::vector<DoubtfulMargins> doubtful;
    while (i < ch.size()) {
        const Record& rec = *ch[i];
        if (rec.tag != HwpTag::LIST_HEADER) {
            i++;
            continue;
        }
        model::TableCell cell;
        ByteReader r(buf_, rec.offset, rec.size);
        int32_t count = r.readU16();
        int64_t listAttr = r.readU32();
        // Bit 0: the cell has its own margins ("hasMargin" in HWPX); without it the table's
        // inner margins apply (see TableControl::applyTableMargins).
        int32_t cellFlags = r.readU16();
        bool ownMargins = (cellFlags & 0x1) != 0;
        cell.header = (cellFlags & 0x4) != 0;
        cell.vertAlign = static_cast<int32_t>((listAttr >> 21) & 0x3);
        cell.textDirection = static_cast<int32_t>((listAttr >> 16) & 0x7);
        if (r.remaining() >= 26) {
            cell.col = r.readU16();
            cell.row = r.readU16();
            cell.colSpan = r.readU16();
            cell.rowSpan = r.readU16();
            if (cell.colSpan < 1) cell.colSpan = 1;
            if (cell.rowSpan < 1) cell.rowSpan = 1;
            cell.width = static_cast<int32_t>(r.readU32());
            cell.height = static_cast<int32_t>(r.readU32());
            for (int32_t k = 0; k < 4; k++) cell.padding[k] = r.readI16();
            cell.borderFillId = r.readU16();
            // Some files carry garbage cell margins (negative, or larger than the cell). Hancom
            // lays such cells out with the table's own inner margins.
            bool bad = false;
            for (int32_t k = 0; k < 4; k++) bad = bad || cell.padding[k] < 0;
            if (cell.width > 0 && cell.padding[0] + cell.padding[1] >= cell.width) bad = true;
            // [한글] 저장 높이가 위아래 여백의 합과 같은 칸(내용 높이 0으로 저장, 행은 내용에 맞춰 커짐)은
            // 정상이다. 한컴 2024는 칸 자체 여백을 쓴다 (표 여백을 쓰면 내용이 오른쪽으로 밀려 잘림).
            // A cell stored exactly as tall as its top and bottom margins is fine.
            if (cell.height > 0 && cell.padding[2] + cell.padding[3] > cell.height) {
                // 저장 높이가 282 처럼 최소값뿐인 칸일 수 있다. 표를 다 읽은 뒤 표 높이로 판단한다 (keepCountedMargins).
                if (!bad && ownMargins) {
                    doubtful.push_back({table.cells.size(), {cell.padding[0], cell.padding[1], cell.padding[2], cell.padding[3]}});
                }
                bad = true;
            }
            if (bad) {
                for (int32_t k = 0; k < 4; k++) cell.padding[k] = table.padding[k];
            } else if (ownMargins) {
                cell.ownMargins = true;
            } else {
                model::applyTableMargins(cell, table);
            }
        }
        i++;
        cell.listIndex = static_cast<int32_t>(table.lists.size());
        table.lists.push_back(parseParagraphRun(ch, i, count > 0 ? count : -1));
        // [한글] 목록 헤더 속성 19-20번 비트: 문단의 줄바꿈 (1 자간을 조종하여 한 줄을 유지).
        // Bits 19-20 of the list header: 1 keeps each paragraph on one line.
        if (((listAttr >> 19) & 0x3) == 1) {
            for (model::Paragraph& para : table.lists.back()) para.oneLine = true;
        }
        table.cells.push_back(cell);
    }
    keepCountedMargins(table, doubtful);
}

} // namespace hwp
} // namespace hwpimg
