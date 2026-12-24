// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/RandomAccessFile.h"

#include "hwpimg/HwpException.h"

#include <filesystem>

namespace hwpimg {
namespace io {

// [한글] 파일을 열어 크기를 구한다. 파일 전체를 메모리에 올리지 않고 필요한 부분만 읽기 위한 클래스.
// 오류: 열 수 없으면 IoError(2) 예외.
RandomAccessFile::RandomAccessFile(const std::string& path)
    : in_(std::filesystem::u8path(path), std::ios::binary), length_(-1) {
    if (!in_) throw HwpException(ErrorCode::IoError, "Cannot open file: " + path);
    in_.seekg(0, std::ios::end);
    std::streamoff size = in_.tellg();
    if (size < 0) throw HwpException(ErrorCode::IoError, "Cannot read file: " + path);
    length_ = static_cast<int64_t>(size);
}

// [한글] offset 부터 count 바이트를 읽는다. 범위를 벗어나거나 다 읽지 못하면 빈 배열을 돌려준다 (예외 없음).
std::vector<uint8_t> RandomAccessFile::read(int64_t offset, int32_t count) {
    std::vector<uint8_t> data;
    if (offset < 0 || count <= 0 || offset + count > length_) return data;
    in_.clear();
    in_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    data.resize(static_cast<size_t>(count));
    in_.read(reinterpret_cast<char*>(data.data()), count);
    if (in_.gcount() != count) data.clear();
    return data;
}

} // namespace io
} // namespace hwpimg
