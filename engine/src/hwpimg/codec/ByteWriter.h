// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.ByteWriter (like java.io.ByteArrayOutputStream with helpers)
//
// [한글] 바이트 배열에 정수/문자열을 쓰는 도우미.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace codec {

class ByteWriter {
public:
    void u8(int32_t v) { buf_.push_back(static_cast<uint8_t>(v & 0xFF)); }
    void u16be(int32_t v) { u8(v >> 8); u8(v); }
    void u32be(int64_t v) { u8(static_cast<int32_t>(v >> 24)); u8(static_cast<int32_t>(v >> 16)); u8(static_cast<int32_t>(v >> 8)); u8(static_cast<int32_t>(v)); }
    void u16le(int32_t v) { u8(v); u8(v >> 8); }
    void u32le(int64_t v) { u8(static_cast<int32_t>(v)); u8(static_cast<int32_t>(v >> 8)); u8(static_cast<int32_t>(v >> 16)); u8(static_cast<int32_t>(v >> 24)); }
    void bytes(const std::vector<uint8_t>& b) { buf_.insert(buf_.end(), b.begin(), b.end()); }
    void ascii(const std::string& s) { buf_.insert(buf_.end(), s.begin(), s.end()); }

    /// Overwrites a little-endian u32 at an earlier position.
    void patchU32le(int32_t pos, int64_t v) {
        buf_[pos] = static_cast<uint8_t>(v & 0xFF);
        buf_[pos + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        buf_[pos + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        buf_[pos + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    }

    int32_t size() const { return static_cast<int32_t>(buf_.size()); }
    std::vector<uint8_t>& data() { return buf_; }
    std::vector<uint8_t> take() { return std::move(buf_); }

private:
    std::vector<uint8_t> buf_;
};

} // namespace codec
} // namespace hwpimg
