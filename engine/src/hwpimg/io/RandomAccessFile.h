// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: java.io.RandomAccessFile (read-only use)
//
// [한글] 파일 임의 위치 읽기.
//
// Keeps one file open for several positioned reads.
#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace hwpimg {
namespace io {

class RandomAccessFile {
public:
    /// Opens `path` (UTF-8) for reading. Throws HwpException(IoError) on failure.
    explicit RandomAccessFile(const std::string& path);

    int64_t length() const { return length_; }

    /// Reads exactly `count` bytes at `offset`, or returns an empty buffer when
    /// the range lies outside the file.
    std::vector<uint8_t> read(int64_t offset, int32_t count);

private:
    std::ifstream in_;
    int64_t length_;
};

} // namespace io
} // namespace hwpimg
