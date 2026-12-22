// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.DocumentLoader
//
// [한글] 파일/메모리에서 문서 형식(HWP 5.0, HWPX, HWP 3.x)을 내용으로 판별해 알맞은 파서로 읽는다. 암호 문서는 암호로 푼다.
//
// Detects the input format (HWP 5.0 or HWPX) and runs the matching parser.
#pragma once

#include "hwpimg/model/Document.h"

#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace api {

class DocumentLoader {
public:
    /// `password` (UTF-8) opens password-protected documents; it is ignored for others.
    static std::unique_ptr<model::Document> load(const std::vector<uint8_t>& data, const std::string& password = "");
    static std::unique_ptr<model::Document> loadFile(const std::string& utf8Path, const std::string& password = "");
};

} // namespace api
} // namespace hwpimg
