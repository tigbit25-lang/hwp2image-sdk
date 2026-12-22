// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.ByteReader
//
// [한글] 바이트 배열에서 리틀엔디언 정수를 읽는다 (범위 검사).
//
// Little-endian reader over a byte buffer. This is the ONLY place that turns
// raw bytes into numbers, so the rest of the engine never touches unsigned
// arithmetic (Java has no unsigned types). Values that may exceed the int32
// range are returned as int64_t (Java long).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace io {

class ByteReader {
public:
    /// Reads from data[offset, offset + length). The buffer must outlive the reader.
    ByteReader(const std::vector<uint8_t>& data, int32_t offset, int32_t length);
    explicit ByteReader(const std::vector<uint8_t>& data);

    int32_t position() const { return pos_ - start_; }
    int32_t length() const { return end_ - start_; }
    int32_t remaining() const { return end_ - pos_; }
    bool hasRemaining() const { return pos_ < end_; }

    void seek(int32_t position);
    void skip(int32_t count);

    int32_t readU8();
    int32_t readI8();
    int32_t readU16();
    int32_t readI16();
    int64_t readU32();
    int32_t readI32();
    int64_t readI64();
    double readF64();

    /// Reads `count` UTF-16 code units.
    std::u16string readUtf16(int32_t count);
    /// HWP string: u16 length followed by that many UTF-16 code units.
    std::u16string readHwpString();
    std::vector<uint8_t> readBytes(int32_t count);

    // Big-endian random access (TrueType/OpenType tables). Bounds-checked.
    static int32_t u8At(const std::vector<uint8_t>& data, int64_t offset);
    static int32_t u16beAt(const std::vector<uint8_t>& data, int64_t offset);
    static int32_t i16beAt(const std::vector<uint8_t>& data, int64_t offset);
    static int64_t u32beAt(const std::vector<uint8_t>& data, int64_t offset);
    static int32_t i32beAt(const std::vector<uint8_t>& data, int64_t offset);

private:
    void require(int32_t count) const;

    const std::vector<uint8_t>& data_;
    int32_t start_;
    int32_t end_;
    int32_t pos_;
};

} // namespace io
} // namespace hwpimg
