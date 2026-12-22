// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.FileUtil (java.nio.file.Files)
//
// [한글] 파일 읽기/쓰기 도우미 (유니코드 경로).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace io {

class FileUtil {
public:
    /// Path is UTF-8. On Windows the C API layer converts UTF-16 paths before calling this.
    static std::vector<uint8_t> readAll(const std::string& path);
    static void writeAll(const std::string& path, const std::vector<uint8_t>& data);
    /// Regular files directly inside `dir` (UTF-8 paths, sorted). Empty when the folder is missing.
    static std::vector<std::string> listFiles(const std::string& dir);
    static std::string utf16ToUtf8(const std::u16string& s);
    static std::u16string utf8ToUtf16(const std::string& s);
};

} // namespace io
} // namespace hwpimg
