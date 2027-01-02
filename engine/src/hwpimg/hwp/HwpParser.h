// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.hwp.HwpParser
//
// [한글] HWP 5.0 (CFB) 문서를 읽어 문서 모델로 만든다.
//
// Reads an HWP 5.0 file (CFB container) into the shared document model.
// 본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다.
#pragma once

#include "hwpimg/hwp/Record.h"
#include "hwpimg/model/Document.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace io {
class CfbReader;
class ByteReader;
}

namespace hwp {

class HwpParser {
public:
    static bool isHwp5(const std::vector<uint8_t>& data);

    /// Parses the whole file. `password` (UTF-8) opens password-protected documents and
    /// is ignored otherwise. Throws HwpException on failure: Encrypted when a password is
    /// needed and none was given, WrongPassword when it does not match.
    static std::unique_ptr<model::Document> parse(const std::vector<uint8_t>& data, const std::string& password = "");

private:
    HwpParser(io::CfbReader& cfb, model::Document& doc) : cfb_(cfb), doc_(doc) {}

    void readFileHeader(const std::string& password);
    std::vector<uint8_t> readStream(const std::string& path);
    /// readStream for a damaged file: keeps the bytes before the damage and marks the document.
    std::vector<uint8_t> readStreamSalvage(const std::string& path);
    void parseDocInfo();
    void parseBinDataStreams();
    void parseSection(const std::vector<uint8_t>& stream, model::Section& section);

    model::Paragraph parseParagraph(const Record& header);
    std::vector<model::Paragraph> parseParagraphRun(const std::vector<std::shared_ptr<Record>>& siblings,
                                                    size_t& index, int32_t maxCount);
    std::shared_ptr<model::Control> parseControl(const Record& ctrl);
    void parseTable(const Record& ctrl, model::TableControl& table);
    /// Reads the caption attributes from a caption list header (list `listIndex` of the control).
    void readCaption(const Record& header, model::Control& control, int32_t listIndex);
    void collectLists(const std::vector<std::shared_ptr<Record>>& children, model::Control& control);
    std::shared_ptr<model::Control> parseShapeComponent(const Record& component, int32_t depth);
    void parseShapeHeader(const Record& component, model::ShapeGeometry& g, int32_t depth);
    void parseShapeData(const Record& data, model::ShapeGeometry& g);
    /// Reads a fill block (BORDER_FILL and shape components share it). `alpha` gets the
    /// transparency byte when present.
    static void readFill(io::ByteReader& r, model::BorderFill& fill, int32_t& alpha);
    void parsePlacement(const Record& ctrl, model::ObjectPlacement& placement);

    io::CfbReader& cfb_;
    model::Document& doc_;
    /// [한글] 한컴 사용자 영역 글자를 U+A000~ 로 적은 옛 문서(5.0.1.5 까지)인지.
    bool oldPrivateUse_ = false;
    /// [한글] 변경 추적 번호(1부터)마다: 지운 것이고 감추는가. / For each tracked change: a deletion kept out of view.
    std::vector<bool> hiddenChanges_ = {false};
    bool deletedParagraph_ = false;  // 방금 읽은 문단이 끝까지 지워져 감춰졌다
    std::vector<uint8_t> buf_;  // stream currently being parsed (records point into it)
    bool compressed_ = true;
    static const int32_t MAX_NESTING = 32;
    int32_t nesting_ = 0;  // depth of paragraph lists inside objects, bounded against stack overflow
    bool distribution_ = false;
    std::vector<uint8_t> passwordKey_;  // AES-128 key of a password document, else empty
};

} // namespace hwp
} // namespace hwpimg
