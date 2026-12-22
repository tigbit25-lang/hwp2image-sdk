// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/ByteReader.h"

#include "hwpimg/HwpException.h"

#include <cstring>

namespace hwpimg {
namespace io {

ByteReader::ByteReader(const std::vector<uint8_t>& data, int32_t offset, int32_t length)
    : data_(data), start_(offset), end_(offset + length), pos_(offset) {
    if (offset < 0 || length < 0 || static_cast<int64_t>(offset) + length > static_cast<int64_t>(data.size())) {
        throw HwpException(ErrorCode::CorruptFile, "ByteReader range out of bounds");
    }
}

ByteReader::ByteReader(const std::vector<uint8_t>& data)
    : ByteReader(data, 0, static_cast<int32_t>(data.size())) {}

void ByteReader::require(int32_t count) const {
    if (count < 0 || pos_ + count > end_) {
        throw HwpException(ErrorCode::CorruptFile, "Unexpected end of data");
    }
}

void ByteReader::seek(int32_t position) {
    if (position < 0 || start_ + position > end_) {
        throw HwpException(ErrorCode::CorruptFile, "Seek out of bounds");
    }
    pos_ = start_ + position;
}

void ByteReader::skip(int32_t count) {
    require(count);
    pos_ += count;
}

int32_t ByteReader::readU8() {
    require(1);
    return data_[pos_++] & 0xFF;
}

int32_t ByteReader::readI8() {
    int32_t v = readU8();
    return v >= 0x80 ? v - 0x100 : v;
}

int32_t ByteReader::readU16() {
    require(2);
    int32_t v = (data_[pos_] & 0xFF) | ((data_[pos_ + 1] & 0xFF) << 8);
    pos_ += 2;
    return v;
}

int32_t ByteReader::readI16() {
    int32_t v = readU16();
    return v >= 0x8000 ? v - 0x10000 : v;
}

int64_t ByteReader::readU32() {
    require(4);
    int64_t v = static_cast<int64_t>(data_[pos_] & 0xFF)
        | (static_cast<int64_t>(data_[pos_ + 1] & 0xFF) << 8)
        | (static_cast<int64_t>(data_[pos_ + 2] & 0xFF) << 16)
        | (static_cast<int64_t>(data_[pos_ + 3] & 0xFF) << 24);
    pos_ += 4;
    return v;
}

int32_t ByteReader::readI32() {
    int64_t v = readU32();
    return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
}

int64_t ByteReader::readI64() {
    int64_t lo = readU32();
    int64_t hi = readU32();
    return static_cast<int64_t>((static_cast<uint64_t>(hi) << 32) | static_cast<uint64_t>(lo));
}

double ByteReader::readF64() {
    int64_t bits = readI64();
    double d;
    std::memcpy(&d, &bits, sizeof(d)); // Java: Double.longBitsToDouble(bits)
    return d;
}

std::u16string ByteReader::readUtf16(int32_t count) {
    require(count * 2);
    std::u16string s;
    s.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; i++) {
        s.push_back(static_cast<char16_t>(readU16()));
    }
    return s;
}

std::u16string ByteReader::readHwpString() {
    int32_t len = readU16();
    return readUtf16(len);
}

std::vector<uint8_t> ByteReader::readBytes(int32_t count) {
    require(count);
    std::vector<uint8_t> out(data_.begin() + pos_, data_.begin() + pos_ + count);
    pos_ += count;
    return out;
}

static void requireAt(const std::vector<uint8_t>& data, int64_t offset, int32_t count) {
    if (offset < 0 || offset + count > static_cast<int64_t>(data.size())) {
        throw HwpException(ErrorCode::CorruptFile, "Font table offset out of bounds");
    }
}

int32_t ByteReader::u8At(const std::vector<uint8_t>& data, int64_t offset) {
    requireAt(data, offset, 1);
    return data[static_cast<size_t>(offset)] & 0xFF;
}

int32_t ByteReader::u16beAt(const std::vector<uint8_t>& data, int64_t offset) {
    requireAt(data, offset, 2);
    size_t o = static_cast<size_t>(offset);
    return ((data[o] & 0xFF) << 8) | (data[o + 1] & 0xFF);
}

int32_t ByteReader::i16beAt(const std::vector<uint8_t>& data, int64_t offset) {
    int32_t v = u16beAt(data, offset);
    return v >= 0x8000 ? v - 0x10000 : v;
}

int64_t ByteReader::u32beAt(const std::vector<uint8_t>& data, int64_t offset) {
    requireAt(data, offset, 4);
    size_t o = static_cast<size_t>(offset);
    return (static_cast<int64_t>(data[o] & 0xFF) << 24) | ((data[o + 1] & 0xFF) << 16) |
           ((data[o + 2] & 0xFF) << 8) | (data[o + 3] & 0xFF);
}

int32_t ByteReader::i32beAt(const std::vector<uint8_t>& data, int64_t offset) {
    int64_t v = u32beAt(data, offset);
    return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
}

} // namespace io
} // namespace hwpimg
