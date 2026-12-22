// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.TextExtractor
//
// [한글] 문서 전체의 글자를 문단 순서대로 뽑는다 (표, 글상자, 머리말 포함).
//
// Plain-text dump of a document model. Used to verify the parsers (phase 1)
// and handy for SDK users who also need the text.
#pragma once

#include "hwpimg/model/Document.h"

#include <string>

namespace hwpimg {
namespace api {

class TextExtractor {
public:
    /// Returns UTF-16 text: one line per paragraph, table cells separated by tabs,
    /// rows by line breaks.
    static std::u16string extract(const model::Document& doc);

private:
    static void appendParagraphs(const std::vector<model::Paragraph>& paras, std::u16string& out, int32_t depth);
    static void appendControl(const model::Control& c, std::u16string& out, int32_t depth);
};

} // namespace api
} // namespace hwpimg
