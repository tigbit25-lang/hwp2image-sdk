// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/ByteReader.h"

#include "hwpimg/HwpException.h"

#include <cstring>

namespace hwpimg {
namespace io {

// [한글] data 의 [offset, offset+length) 구간만 읽는 리더를 만든다.
// 입력: 원본 버퍼(리더보다 오래 살아 있어야 함), 시작 위치, 길이.
// 오류: 구간이 버퍼 밖으로 나가면 CorruptFile 예외 (손상 파일로 취급).
ByteReader::ByteReader(const std::vector<uint8_t>& data, int32_t offset, int32_t length)
    : data_(data), start_(offset), end_(offset + length), pos_(offset) {
    if (offset < 0 || length < 0 || static_cast<int64_t>(offset) + length > static_cast<int64_t>(data.size())) {
        throw HwpException(ErrorCode::CorruptFile, "ByteReader range out of bounds");
    }
}

// [한글] 버퍼 전체를 읽는 리더.
ByteReader::ByteReader(const std::vector<uint8_t>& data)
    : ByteReader(data, 0, static_cast<int32_t>(data.size())) {}

// [한글] 지금 위치에서 count 바이트가 남아 있는지 확인한다.
// 모자라면 CorruptFile 예외. 모든 read 함수가 읽기 전에 부른다.
void ByteReader::require(int32_t count) const {
    if (count < 0 || pos_ + count > end_) {
        throw HwpException(ErrorCode::CorruptFile, "Unexpected end of data");
    }
}

// [한글] 구간 시작 기준 position 으로 이동한다. 구간 밖이면 CorruptFile 예외.
void ByteReader::seek(int32_t position) {
    if (position < 0 || start_ + position > end_) {
        throw HwpException(ErrorCode::CorruptFile, "Seek out of bounds");
    }
    pos_ = start_ + position;
}

// [한글] count 바이트를 건너뛴다 (남은 길이보다 많으면 예외).
void ByteReader::skip(int32_t count) {
    require(count);
    pos_ += count;
}

// [한글] 부호 없는 1바이트 (0..255).
int32_t ByteReader::readU8() {
    require(1);
    return data_[pos_++] & 0xFF;
}

// [한글] 부호 있는 1바이트 (-128..127).
int32_t ByteReader::readI8() {
    int32_t v = readU8();
    return v >= 0x80 ? v - 0x100 : v;
}

// [한글] 리틀엔디언 부호 없는 2바이트 (0..65535).
int32_t ByteReader::readU16() {
    require(2);
    int32_t v = (data_[pos_] & 0xFF) | ((data_[pos_ + 1] & 0xFF) << 8);
    pos_ += 2;
    return v;
}

// [한글] 리틀엔디언 부호 있는 2바이트.
int32_t ByteReader::readI16() {
    int32_t v = readU16();
    return v >= 0x8000 ? v - 0x10000 : v;
}

// [한글] 리틀엔디언 부호 없는 4바이트. int32 범위를 넘을 수 있으므로 int64 로 돌려준다
// (Java 에 부호 없는 형이 없어서 long 으로 옮기기 위함).
int64_t ByteReader::readU32() {
    require(4);
    int64_t v = static_cast<int64_t>(data_[pos_] & 0xFF)
        | (static_cast<int64_t>(data_[pos_ + 1] & 0xFF) << 8)
        | (static_cast<int64_t>(data_[pos_ + 2] & 0xFF) << 16)
        | (static_cast<int64_t>(data_[pos_ + 3] & 0xFF) << 24);
    pos_ += 4;
    return v;
}

// [한글] 리틀엔디언 부호 있는 4바이트.
int32_t ByteReader::readI32() {
    int64_t v = readU32();
    return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
}

// [한글] 리틀엔디언 부호 있는 8바이트.
int64_t ByteReader::readI64() {
    int64_t lo = readU32();
    int64_t hi = readU32();
    return static_cast<int64_t>((static_cast<uint64_t>(hi) << 32) | static_cast<uint64_t>(lo));
}

// [한글] 리틀엔디언 IEEE 754 배정밀도 실수 (8바이트 비트 그대로 double 로 옮김).
double ByteReader::readF64() {
    int64_t bits = readI64();
    double d;
    std::memcpy(&d, &bits, sizeof(d)); // Java: Double.longBitsToDouble(bits)
    return d;
}

// [한글] UTF-16LE 글자 count 개를 읽는다 (바이트 수는 count*2).
std::u16string ByteReader::readUtf16(int32_t count) {
    require(count * 2);
    std::u16string s;
    s.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; i++) {
        s.push_back(static_cast<char16_t>(readU16()));
    }
    return s;
}

// [한글] HWP 문자열: 2바이트 글자 수 뒤에 UTF-16LE 글자들이 오는 형식.
std::u16string ByteReader::readHwpString() {
    int32_t len = readU16();
    return readUtf16(len);
}

// [한글] count 바이트를 복사해 돌려준다.
std::vector<uint8_t> ByteReader::readBytes(int32_t count) {
    require(count);
    std::vector<uint8_t> out(data_.begin() + pos_, data_.begin() + pos_ + count);
    pos_ += count;
    return out;
}

// [한글] 아래 정적 함수들(구간 없이 버퍼 절대 위치에서 빅엔디언으로 읽기)의 범위 검사. 밖이면 CorruptFile 예외.
static void requireAt(const std::vector<uint8_t>& data, int64_t offset, int32_t count) {
    if (offset < 0 || offset + count > static_cast<int64_t>(data.size())) {
        throw HwpException(ErrorCode::CorruptFile, "Font table offset out of bounds");
    }
}

// [한글] 버퍼의 offset 위치 1바이트 (글꼴·이미지처럼 빅엔디언 형식에서 씀).
int32_t ByteReader::u8At(const std::vector<uint8_t>& data, int64_t offset) {
    requireAt(data, offset, 1);
    return data[static_cast<size_t>(offset)] & 0xFF;
}

// [한글] offset 위치 빅엔디언 부호 없는 2바이트 (TrueType, JPEG 등).
int32_t ByteReader::u16beAt(const std::vector<uint8_t>& data, int64_t offset) {
    requireAt(data, offset, 2);
    size_t o = static_cast<size_t>(offset);
    return ((data[o] & 0xFF) << 8) | (data[o + 1] & 0xFF);
}

// [한글] offset 위치 빅엔디언 부호 있는 2바이트.
int32_t ByteReader::i16beAt(const std::vector<uint8_t>& data, int64_t offset) {
    int32_t v = u16beAt(data, offset);
    return v >= 0x8000 ? v - 0x10000 : v;
}

// [한글] offset 위치 빅엔디언 부호 없는 4바이트 (int64 로).
int64_t ByteReader::u32beAt(const std::vector<uint8_t>& data, int64_t offset) {
    requireAt(data, offset, 4);
    size_t o = static_cast<size_t>(offset);
    return (static_cast<int64_t>(data[o] & 0xFF) << 24) | ((data[o + 1] & 0xFF) << 16) |
           ((data[o + 2] & 0xFF) << 8) | (data[o + 3] & 0xFF);
}

// [한글] offset 위치 빅엔디언 부호 있는 4바이트.
int32_t ByteReader::i32beAt(const std::vector<uint8_t>& data, int64_t offset) {
    int64_t v = u32beAt(data, offset);
    return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
}

} // namespace io
} // namespace hwpimg
