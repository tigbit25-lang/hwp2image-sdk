// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.hwpx.HwpxParser
//
// [한글] HWPX (ZIP + XML) 문서를 읽어 문서 모델로 만든다.
//
// Reads an HWPX package (OWPML, KS X 6101) into the same document model as HWP 5.0.
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/xml/XmlElement.h"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace hwpimg {
namespace io {
class ZipReader;
}

namespace hwpx {

class HwpxParser {
public:
    static bool isHwpx(const std::vector<uint8_t>& data);
    /// `password` (UTF-8) opens password-protected packages.
    static std::unique_ptr<model::Document> parse(const std::vector<uint8_t>& data, const std::string& password = "");

private:
    HwpxParser(io::ZipReader& zip, model::Document& doc) : zip_(zip), doc_(doc) {}

    std::vector<std::string> readManifest();
    /// Reads and parses an XML part, keeping what can be read of a damaged one.
    std::shared_ptr<xml::XmlElement> readXml(const std::string& path);
    void parseHeader(const xml::XmlElement& head);
    void parseSection(const xml::XmlElement& sec, model::Section& section);

    std::vector<model::Paragraph> parseParagraphs(const xml::XmlElement& container);
    model::Paragraph parseParagraph(const xml::XmlElement& p);
    std::shared_ptr<model::Control> parseObject(const xml::XmlElement& el);
    std::shared_ptr<model::Control> parseCtrl(const xml::XmlElement& el);
    void parseTable(const xml::XmlElement& tbl, model::TableControl& table);
    void parsePlacement(const xml::XmlElement& el, model::ObjectPlacement& p);
    void parseShape(const xml::XmlElement& el, model::ShapeGeometry& g);
    void parseFill(const xml::XmlElement& el, model::BorderFill& bf, int32_t& alpha);
    /// Caption attributes; the caption list is the next list collected into the control.
    void readCaption(const xml::XmlElement& cap, model::Control& control);
    void collectSubLists(const xml::XmlElement& el, model::Control& control, int32_t depth);

    io::ZipReader& zip_;
    model::Document& doc_;
    std::map<std::string, int32_t> binDataIds_; // manifest item id -> BinDataItem::id
    std::map<std::string, std::string> manifest_; // item id -> href
    bool oldUnits_ = false;  // [한글] xmlVersion 1.4 미만의 문단 여백 단위 (두 배 값). Doubled paragraph units.
    std::set<std::string> hiddenChanges_;  // [한글] 감춘 지운 글자의 번호. Ids of deletions recorded as hidden.
    bool deletedParagraph_ = false;  // [한글] 마지막으로 읽은 문단이 통째로 지워졌는지. Last paragraph was deleted whole.
    static const int32_t MAX_NESTING = 32;
    int32_t nesting_ = 0;  // depth of paragraph lists inside objects, bounded against stack overflow
};

} // namespace hwpx
} // namespace hwpimg
