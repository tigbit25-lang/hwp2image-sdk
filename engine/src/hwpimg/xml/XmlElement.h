// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.xml.XmlElement, hwpimg.xml.XmlParser
//
// [한글] XML 요소 트리.
//
// Small non-validating XML parser producing a DOM. Enough for HWPX/OPF:
// elements, attributes, text, CDATA, comments, processing instructions,
// predefined and numeric entities. Names keep their prefix ("hp:p");
// localName() strips it so lookups are namespace-prefix agnostic.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hwpimg {
namespace xml {

class XmlElement {
public:
    std::string name;  // qualified name, e.g. "hp:run"
    std::vector<std::pair<std::string, std::string>> attributes; // qualified name -> UTF-8 value
    /// Children in document order. A text node is an element with an empty name and `text` set.
    std::vector<std::shared_ptr<XmlElement>> children;
    std::string text;  // UTF-8, only for text nodes

    bool isText() const { return name.empty(); }
    std::string localName() const;
    bool is(const char* local) const { return localName() == local; }

    /// Attribute by local name; returns `fallback` when absent.
    std::string attr(const char* local, const std::string& fallback = "") const;
    int32_t attrInt(const char* local, int32_t fallback) const;
    int64_t attrLong(const char* local, int64_t fallback) const;

    /// First direct child with the given local name, or nullptr.
    const XmlElement* child(const char* local) const;
    /// All direct children with the given local name.
    std::vector<const XmlElement*> childrenNamed(const char* local) const;
    /// Depth-first search for the first descendant with the given local name.
    const XmlElement* find(const char* local) const;
    /// Concatenated text of all descendant text nodes.
    std::string allText() const;
};

class XmlParser {
public:
    /// Parses a UTF-8 document and returns its root element. Throws HwpException on malformed input.
    static std::shared_ptr<XmlElement> parse(const std::vector<uint8_t>& utf8);
    /// Parses damaged XML: stray end tags are skipped and parsing stops at the first error,
    /// keeping the elements read before it. Throws only when no root element was read.
    static std::shared_ptr<XmlElement> parseSalvage(const std::vector<uint8_t>& utf8, bool& damaged);
};

} // namespace xml
} // namespace hwpimg
