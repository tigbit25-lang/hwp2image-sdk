// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/ZipReader.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/Inflate.h"

namespace hwpimg {
namespace io {

namespace {
const int64_t SIG_LOCAL = 0x04034b50;
const int64_t SIG_CENTRAL = 0x02014b50;
const int64_t SIG_EOCD = 0x06054b50;
} // namespace

bool ZipReader::isZip(const std::vector<uint8_t>& data) {
    return data.size() >= 22 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 && data[3] == 4;
}

ZipReader::ZipReader(std::vector<uint8_t> fileData) : data_(std::move(fileData)) {
    if (!isZip(data_)) {
        throw HwpException(ErrorCode::UnsupportedFormat, "Not a ZIP package");
    }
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
    if (eocd < 0) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP central directory not found");
    }
    ByteReader e(data_, eocd, size - eocd);
    if (e.readU32() != SIG_EOCD) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP EOCD signature");
    }
    e.skip(6);
    int32_t count = e.readU16();
    e.readU32(); // central directory size
    int64_t cdOffset = e.readU32();
    if (cdOffset >= size) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP central directory offset invalid");
    }

    ByteReader r(data_, static_cast<int32_t>(cdOffset), size - static_cast<int32_t>(cdOffset));
    for (int32_t i = 0; i < count; i++) {
        if (r.readU32() != SIG_CENTRAL) {
            throw HwpException(ErrorCode::CorruptFile, "ZIP central entry signature");
        }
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
}

const ZipReader::Entry* ZipReader::find(const std::string& name) const {
    for (const Entry& e : entries_) {
        if (e.name == name) return &e;
    }
    return nullptr;
}

bool ZipReader::has(const std::string& name) const {
    return find(name) != nullptr;
}

std::vector<std::string> ZipReader::names() const {
    std::vector<std::string> out;
    for (const Entry& e : entries_) out.push_back(e.name);
    return out;
}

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

std::vector<uint8_t> ZipReader::read(const std::string& name) const {
    const Entry* e = find(name);
    if (e == nullptr) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP entry not found: " + name);
    }
    for (const auto& r : replaced_) {
        if (r.first == e->name) return r.second;
    }
    int32_t size = static_cast<int32_t>(data_.size());
    if (e->localHeaderOffset + 30 > size) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP local header out of range");
    }
    ByteReader r(data_, static_cast<int32_t>(e->localHeaderOffset), size - static_cast<int32_t>(e->localHeaderOffset));
    if (r.readU32() != SIG_LOCAL) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP local header signature");
    }
    r.skip(22);
    int32_t nameLen = r.readU16();
    int32_t extraLen = r.readU16();
    r.skip(nameLen + extraLen);
    int64_t start = e->localHeaderOffset + r.position();
    if (start + e->compressedSize > size || e->size > Inflate::MAX_OUTPUT) {
        throw HwpException(ErrorCode::CorruptFile, "ZIP entry data out of range");
    }
    if (e->method == 0) {
        int32_t from = static_cast<int32_t>(start);
        int32_t len = static_cast<int32_t>(e->compressedSize);
        return std::vector<uint8_t>(data_.begin() + from, data_.begin() + from + len);
    }
    if (e->method == 8) {
        return Inflate::inflateRaw(data_, static_cast<int32_t>(start), static_cast<int32_t>(e->compressedSize),
                                   static_cast<int32_t>(e->size));
    }
    throw HwpException(ErrorCode::Unsupported, "ZIP compression method not supported: " + name);
}

} // namespace io
} // namespace hwpimg
