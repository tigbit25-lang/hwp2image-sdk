// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.FontInfoReader
//
// [한글] 글꼴 파일에서 이름/모양 정보를 읽는다.
//
// Reads only the names and style of each face in a font file (table
// directory, 'name', 'head', 'OS/2'), without loading the whole file, so a
// large font folder such as C:\Windows\Fonts can be indexed quickly.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace font {

class FontFaceInfo {
public:
    int32_t faceIndex = 0;
    std::vector<std::u16string> familyNames;
    std::vector<std::u16string> fullNames;
    bool bold = false;
    bool italic = false;
};

class FontInfoReader {
public:
    /// Faces with TrueType outlines in the file; empty when it is not such a font.
    /// Throws HwpException(IoError) when the file cannot be read.
    static std::vector<FontFaceInfo> read(const std::string& path);
};

} // namespace font
} // namespace hwpimg
