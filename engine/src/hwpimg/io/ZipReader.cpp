// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/ZipReader.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/Inflate.h"

#include <algorithm>

namespace hwpimg {
namespace io {

namespace {
// [한글] ZIP 서명: 로컬 헤더(PK\3\4), 중앙 디렉터리 항목(PK\1\2), 중앙 디렉터리 끝(PK\5\6).
const int64_t SIG_LOCAL = 0x04034b50;
const int64_t SIG_CENTRAL = 0x02014b50;
const int64_t SIG_EOCD = 0x06054b50;
} // namespace

// [한글] 파일 앞 4바이트가 'PK\3\4' 이고 최소 크기(빈 ZIP 22바이트) 이상이면 ZIP 으로 본다 (HWPX 판별).
bool ZipReader::isZip(const std::vector<uint8_t>& data) {
    return data.size() >= 22 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 && data[3] == 4;
}

// [한글] ZIP(HWPX 패키지)을 연다. 보통은 끝의 중앙 디렉터리로 항목 목록을 만들고,
// 중앙 디렉터리가 없거나 깨졌으면(잘린 파일) 로컬 헤더를 앞에서부터 찾아 복구한다 (damaged_ 표시).
// 오류: ZIP 이 아니면 UnsupportedFormat, 항목을 하나도 찾지 못하면 CorruptFile.
ZipReader::ZipReader(std::vector<uint8_t> fileData) : data_(std::move(fileData)) {
    if (!isZip(data_)) {
        throw HwpException(ErrorCode::UnsupportedFormat, "Not a ZIP package");
    }
    bool ok = false;
    try {
        ok = readCentralDirectory();
    } catch (const HwpException&) {
        ok = false;
    }
    if (!ok) {
        // A truncated or damaged package: find the entries from their local headers.
        damaged_ = true;
        entries_.clear();
        scanLocalHeaders();
        if (entries_.empty()) throw HwpException(ErrorCode::CorruptFile, "ZIP central directory not found");
    }
}

// [한글] 파일 끝에서 중앙 디렉터리 끝(EOCD) 레코드를 찾고(뒤에 최대 64KB 주석이 붙을 수 있어 거꾸로 훑음),
// 그 안의 항목 수와 위치로 각 항목의 이름·압축 방식·크기·로컬 헤더 위치를 읽는다.
// 결과: 성공하면 true. 서명이 맞지 않으면 false (호출한 쪽이 복구 경로로 감).
bool ZipReader::readCentralDirectory() {
    // Find the End Of Central Directory record (scan back over a possible comment).
    int32_t size = static_cast<int32_t>(data_.size());
    int32_t eocd = -1;
    int32_t minPos = size - 22 - 0xFFFF;
    if (minPos < 0) minPos = 0;
    for (int32_t p = size - 22; p >= minPos; p--) {
        if (data_[p] == 0x50 && data_[p + 1] == 0x4B && data_[p + 2] == 0x05 && data_[p + 3] == 0x06) {
            eocd = p;
            break;
        }
    }
    if (eocd < 0) return false;
    ByteReader e(data_, eocd, size - eocd);
    if (e.readU32() != SIG_EOCD) return false;
    e.skip(6);
    int32_t count = e.readU16();
    e.readU32(); // central directory size
    int64_t cdOffset = e.readU32();
    if (cdOffset >= size) return false;

    ByteReader r(data_, static_cast<int32_t>(cdOffset), size - static_cast<int32_t>(cdOffset));
    for (int32_t i = 0; i < count; i++) {
        if (r.readU32() != SIG_CENTRAL) return false;
        r.skip(6);
        Entry en;
        en.method = r.readU16();
        r.skip(8); // time, date, crc
        en.compressedSize = r.readU32();
        en.size = r.readU32();
        int32_t nameLen = r.readU16();
        int32_t extraLen = r.readU16();
        int32_t commentLen = r.readU16();
        r.skip(8);
        en.localHeaderOffset = r.readU32();
        std::vector<uint8_t> nameBytes = r.readBytes(nameLen);
        en.name.assign(nameBytes.begin(), nameBytes.end()); // UTF-8
        r.skip(extraLen + commentLen);
        entries_.push_back(en);
    }
    return true;
}

// [한글] 손상된 패키지 복구: 파일 전체에서 로컬 헤더 서명을 모두 찾아 항목을 만든다.
// 저장(0)·Deflate(8) 외의 방식은 건너뛴다. 크기가 데이터 뒤에 적힌 경우(플래그 비트 3)나
// 크기가 파일 끝을 넘는 경우에는 다음 헤더까지를 데이터로 본다. 같은 이름은 처음 것만 쓴다.
void ZipReader::scanLocalHeaders() {
    int32_t size = static_cast<int32_t>(data_.size());
    std::vector<int32_t> starts;
    for (int32_t p = 0; p + 30 <= size; p++) {
        if (data_[p] == 0x50 && data_[p + 1] == 0x4B && data_[p + 2] == 3 && data_[p + 3] == 4) starts.push_back(p);
    }
    for (size_t k = 0; k < starts.size(); k++) {
        int32_t p = starts[k];
        ByteReader r(data_, p, size - p);
        r.skip(6);
        int32_t flags = r.readU16();
        Entry en;
        en.method = r.readU16();
        r.skip(8);
        en.compressedSize = r.readU32();
        en.size = r.readU32();
        int32_t nameLen = r.readU16();
        int32_t extraLen = r.readU16();
        if (en.method != 0 && en.method != 8) continue;
        if (p + 30 + nameLen + extraLen > size || nameLen == 0) continue;
        en.name.assign(data_.begin() + p + 30, data_.begin() + p + 30 + nameLen);
        en.localHeaderOffset = p;
        int64_t dataStart = static_cast<int64_t>(p) + 30 + nameLen + extraLen;
        int64_t next = k + 1 < starts.size() ? starts[k + 1] : size;
        // Sizes written after the data (flag bit 3), or past the end: the data runs to the next header.
        if ((flags & 8) != 0 || en.compressedSize == 0 || dataStart + en.compressedSize > size) {
            en.compressedSize = std::max<int64_t>(0, next - dataStart);
            en.size = 0;
        }
        if (find(en.name) == nullptr) entries_.push_back(en);
    }
}

// [한글] 이름이 정확히 같은 항목을 찾는다. 없으면 nullptr.
const ZipReader::Entry* ZipReader::find(const std::string& name) const {
    for (const Entry& e : entries_) {
        if (e.name == name) return &e;
    }
    return nullptr;
}

// [한글] 항목이 있는지.
bool ZipReader::has(const std::string& name) const {
    return find(name) != nullptr;
}

// [한글] 모든 항목 이름 (파일에 적힌 순서).
std::vector<std::string> ZipReader::names() const {
    std::vector<std::string> out;
    for (const Entry& e : entries_) out.push_back(e.name);
    return out;
}

// [한글] 항목 내용을 메모리에서 바꿔 둔다 (암호 풀린 내용 등). 이후 read 는 바꾼 내용을 돌려준다.
void ZipReader::replace(const std::string& name, std::vector<uint8_t> content) {
    const Entry* e = find(name);
    std::string key = e != nullptr ? e->name : name;
    for (auto& r : replaced_) {
        if (r.first == key) {
            r.second = std::move(content);
            return;
        }
    }
    replaced_.emplace_back(key, std::move(content));
}

// [한글] 항목 내용을 읽는다 (압축 해제 포함). 손상되면 예외.
std::vector<uint8_t> ZipReader::read(const std::string& name) const {
    bool complete = true;
    return readEntry(name, false, complete);
}

// [한글] 손상된 항목도 읽을 수 있는 만큼 읽는다. 일부만 읽었으면 complete=false.
std::vector<uint8_t> ZipReader::readSalvage(const std::string& name, bool& complete) const {
    return readEntry(name, true, complete);
}

// [한글] read/readSalvage 의 공통 구현.
// 1) 바꿔 둔 내용이 있으면 그것을 돌려준다.
// 2) 로컬 헤더에서 이름·추가 필드 길이를 읽어 데이터 시작 위치를 구한다 (헤더가 깨졌으면 salvage 일 때 추정).
// 3) 데이터가 파일 끝을 넘으면 salvage 일 때 남은 만큼만 읽는다. 압축 해제 크기가 상한(Inflate::MAX_OUTPUT)을 넘으면 거부.
// 4) 방식 0 은 그대로 복사, 8 은 raw Deflate 해제. 그 밖의 방식은 Unsupported 예외.
// 오류: 항목이 없거나 범위를 벗어나면 CorruptFile (salvage 가 아닐 때).
std::vector<uint8_t> ZipReader::readEntry(const std::string& name, bool salvage, bool& complete) const {
    complete = true;
    const Entry* e = find(name);
    if (e == nullptr) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP entry not found: " + name);
    }
    for (const auto& r : replaced_) {
        if (r.first == e->name) return r.second;
    }
    int32_t size = static_cast<int32_t>(data_.size());
    if (e->localHeaderOffset + 30 > size) {
        if (salvage) {
            complete = false;
            return {};
        }
        throw HwpException(ErrorCode::CorruptFile, "ZIP local header out of range");
    }
    ByteReader r(data_, static_cast<int32_t>(e->localHeaderOffset), size - static_cast<int32_t>(e->localHeaderOffset));
    int64_t start;
    if (r.readU32() != SIG_LOCAL) {
        if (!salvage) throw HwpException(ErrorCode::CorruptFile, "ZIP local header signature");
        // A damaged local header: its data follows the fixed part and the name.
        start = e->localHeaderOffset + 30 + static_cast<int64_t>(e->name.size());
        complete = false;
    } else {
        r.skip(22);
        int32_t nameLen = r.readU16();
        int32_t extraLen = r.readU16();
        start = e->localHeaderOffset + 30 + nameLen + extraLen;
    }
    int64_t length = e->compressedSize;
    if (start + length > size || e->size > Inflate::MAX_OUTPUT) {
        if (!salvage || e->size > Inflate::MAX_OUTPUT || start >= size) {
            if (salvage) {
                complete = false;
                return {};
            }
            throw HwpException(ErrorCode::CorruptFile, "ZIP entry data out of range");
        }
        length = size - start;  // truncated package: read what is there
        complete = false;
    }
    int32_t from = static_cast<int32_t>(start);
    int32_t len = static_cast<int32_t>(length);
    if (e->method == 0) {
        return std::vector<uint8_t>(data_.begin() + from, data_.begin() + from + len);
    }
    if (e->method == 8) {
        if (salvage) {
            bool whole = true;
            std::vector<uint8_t> out = Inflate::inflateRawSalvage(data_, from, len, whole);
            if (!whole) complete = false;
            return out;
        }
        return Inflate::inflateRaw(data_, from, len, static_cast<int32_t>(e->size));
    }
    throw HwpException(ErrorCode::Unsupported, "ZIP compression method not supported: " + name);
}

} // namespace io
} // namespace hwpimg
