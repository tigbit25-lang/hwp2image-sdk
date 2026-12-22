// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/CfbReader.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace io {

namespace {
const int32_t END_OF_CHAIN = -2;
const int32_t FREE_SECT = -1;
const uint8_t SIGNATURE[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
} // namespace

CfbReader::CfbReader(std::vector<uint8_t> fileData) : data_(std::move(fileData)) {
    if (!isCfb(data_)) {
        throw HwpException(ErrorCode::UnsupportedFormat, "Not a compound file (CFB)");
    }
    readHeader();
    // A truncated file ends inside a sector: pad it so the sectors that are there can be read.
    size_t rem = data_.size() % static_cast<size_t>(sectorSize_);
    if (rem != 0) {
        data_.resize(data_.size() + static_cast<size_t>(sectorSize_) - rem, 0);
        damaged_ = true;
    }
    readFat();
    readDirectory();
}

bool CfbReader::isCfb(const std::vector<uint8_t>& data) {
    if (data.size() < 512) {
        return false;
    }
    for (int32_t i = 0; i < 8; i++) {
        if (data[i] != SIGNATURE[i]) {
            return false;
        }
    }
    return true;
}

int32_t CfbReader::readI32At(int32_t offset) const {
    if (offset < 0 || static_cast<size_t>(offset) + 4 > data_.size()) {
        throw HwpException(ErrorCode::CorruptFile, "CFB read out of bounds");
    }
    uint32_t v = static_cast<uint32_t>(data_[offset]) | (static_cast<uint32_t>(data_[offset + 1]) << 8)
        | (static_cast<uint32_t>(data_[offset + 2]) << 16) | (static_cast<uint32_t>(data_[offset + 3]) << 24);
    return static_cast<int32_t>(v);
}

int32_t CfbReader::readU16At(int32_t offset) const {
    if (offset < 0 || static_cast<size_t>(offset) + 2 > data_.size()) {
        throw HwpException(ErrorCode::CorruptFile, "CFB read out of bounds");
    }
    return (data_[offset] & 0xFF) | ((data_[offset + 1] & 0xFF) << 8);
}

int32_t CfbReader::sectorOffset(int32_t sector) const {
    int64_t off = static_cast<int64_t>(sector + 1) * sectorSize_;
    if (sector < 0 || off + sectorSize_ > static_cast<int64_t>(data_.size())) {
        throw HwpException(ErrorCode::CorruptFile, "CFB sector out of range");
    }
    return static_cast<int32_t>(off);
}

void CfbReader::readHeader() {
    int32_t shift = readU16At(0x1E);
    int32_t miniShift = readU16At(0x20);
    if (shift != 9 && shift != 12) {
        throw HwpException(ErrorCode::CorruptFile, "Unsupported CFB sector size");
    }
    sectorSize_ = 1 << shift;
    miniSectorSize_ = 1 << miniShift;
    numFatSectors_ = readI32At(0x2C);
    firstDirSector_ = readI32At(0x30);
    miniCutoff_ = static_cast<uint32_t>(readI32At(0x38));
    firstMiniFatSector_ = readI32At(0x3C);
    firstDifatSector_ = readI32At(0x44);
    numDifatSectors_ = readI32At(0x48);
}

void CfbReader::readFat() {
    // Collect the FAT sector numbers from the header DIFAT and the DIFAT chain.
    std::vector<int32_t> fatSectors;
    for (int32_t i = 0; i < 109 && static_cast<int32_t>(fatSectors.size()) < numFatSectors_; i++) {
        fatSectors.push_back(readI32At(0x4C + i * 4));
    }
    int32_t difat = firstDifatSector_;
    int32_t guard = 0;
    int32_t perSector = sectorSize_ / 4 - 1;
    while (difat >= 0 && static_cast<int32_t>(fatSectors.size()) < numFatSectors_) {
        int64_t at = static_cast<int64_t>(difat + 1) * sectorSize_;
        if (++guard > numDifatSectors_ + 1 || at + sectorSize_ > static_cast<int64_t>(data_.size())) {
            damaged_ = true;  // a DIFAT loop or a sector past the end: use the FAT sectors found so far
            break;
        }
        int32_t off = sectorOffset(difat);
        for (int32_t i = 0; i < perSector && static_cast<int32_t>(fatSectors.size()) < numFatSectors_; i++) {
            fatSectors.push_back(readI32At(off + i * 4));
        }
        difat = readI32At(off + perSector * 4);
    }

    int32_t perFat = sectorSize_ / 4;
    fat_.clear();
    fat_.reserve(static_cast<size_t>(fatSectors.size()) * perFat);
    for (int32_t s : fatSectors) {
        int64_t at = static_cast<int64_t>(s + 1) * sectorSize_;
        if (s < 0 || at + sectorSize_ > static_cast<int64_t>(data_.size())) {
            // A FAT sector past the end of a truncated file: its sectors are missing too.
            fat_.insert(fat_.end(), static_cast<size_t>(perFat), FREE_SECT);
            damaged_ = true;
            continue;
        }
        int32_t off = sectorOffset(s);
        for (int32_t i = 0; i < perFat; i++) {
            fat_.push_back(readI32At(off + i * 4));
        }
    }

    miniFat_.clear();
    if (firstMiniFatSector_ >= 0) {
        for (int32_t s : chain(fat_, firstMiniFatSector_)) {
            if (static_cast<int64_t>(s + 2) * sectorSize_ > static_cast<int64_t>(data_.size())) break;
            int32_t off = sectorOffset(s);
            for (int32_t i = 0; i < perFat; i++) {
                miniFat_.push_back(readI32At(off + i * 4));
            }
        }
    }
}

std::vector<int32_t> CfbReader::chain(const std::vector<int32_t>& table, int32_t start) const {
    std::vector<int32_t> out;
    int32_t cur = start;
    while (cur != END_OF_CHAIN && cur != FREE_SECT) {
        if (cur < 0 || cur >= static_cast<int32_t>(table.size()) || out.size() > table.size()) {
            // A broken link or a loop: keep the sectors before it. Callers that need the
            // whole chain check the length they got.
            damaged_ = true;
            break;
        }
        out.push_back(cur);
        cur = table[cur];
    }
    return out;
}

void CfbReader::readDirectory() {
    std::vector<int32_t> dirSectors = chain(fat_, firstDirSector_);
    int32_t perSector = sectorSize_ / 128;
    for (int32_t s : dirSectors) {
        if (static_cast<int64_t>(s + 2) * sectorSize_ > static_cast<int64_t>(data_.size())) {
            damaged_ = true;
            break;
        }
        int32_t base = sectorOffset(s);
        for (int32_t i = 0; i < perSector; i++) {
            int32_t off = base + i * 128;
            DirEntry e;
            int32_t nameLen = readU16At(off + 64); // bytes, including the terminating NUL
            int32_t chars = nameLen / 2 - 1;
            if (chars > 31) chars = 31;
            for (int32_t c = 0; c < chars; c++) {
                int32_t ch = readU16At(off + c * 2);
                // Stream names in HWP are ASCII; anything else is replaced with '?'.
                e.name.push_back(ch < 0x80 ? static_cast<char>(ch) : '?');
            }
            e.type = data_[off + 66] & 0xFF;
            e.left = readI32At(off + 68);
            e.right = readI32At(off + 72);
            e.child = readI32At(off + 76);
            e.startSector = readI32At(off + 116);
            uint32_t sizeLo = static_cast<uint32_t>(readI32At(off + 120));
            uint32_t sizeHi = static_cast<uint32_t>(readI32At(off + 124));
            // v3 files may leave garbage in the high dword.
            e.size = sectorSize_ == 512 ? static_cast<int64_t>(sizeLo)
                                        : static_cast<int64_t>((static_cast<uint64_t>(sizeHi) << 32) | sizeLo);
            entries_.push_back(e);
        }
    }
    if (entries_.empty() || entries_[0].type != 5) {
        throw HwpException(ErrorCode::CorruptFile, "CFB root entry missing");
    }
    const DirEntry& root = entries_[0];
    if (root.size > 0 && root.startSector >= 0) {
        std::vector<int32_t> sectors = chain(fat_, root.startSector);
        miniStream_.reserve(sectors.size() * static_cast<size_t>(sectorSize_));
        for (int32_t s : sectors) {
            if (static_cast<int64_t>(s + 2) * sectorSize_ > static_cast<int64_t>(data_.size())) {
                damaged_ = true;
                break;
            }
            int32_t off = sectorOffset(s);
            miniStream_.insert(miniStream_.end(), data_.begin() + off, data_.begin() + off + sectorSize_);
        }
    }
    collect(root.child, "", 0);
}

void CfbReader::collect(int32_t index, const std::string& prefix, int32_t depth) {
    // Iterative over the red-black sibling tree, recursive into storages.
    std::vector<int32_t> stack;
    if (index >= 0) stack.push_back(index);
    int32_t visited = 0;
    while (!stack.empty()) {
        int32_t i = stack.back();
        stack.pop_back();
        if (i < 0 || i >= static_cast<int32_t>(entries_.size()) || ++visited > static_cast<int32_t>(entries_.size())
            || depth > 32) {
            damaged_ = true;  // skip the broken branch, keep the entries reached
            continue;
        }
        const DirEntry& e = entries_[i];
        if (e.left >= 0) stack.push_back(e.left);
        if (e.right >= 0) stack.push_back(e.right);
        std::string path = prefix.empty() ? e.name : prefix + "/" + e.name;
        if (e.type == 2) {
            streams_[path] = i;
        } else if (e.type == 1) {
            collect(e.child, path, depth + 1);
        }
    }
}

bool CfbReader::hasStream(const std::string& path) const {
    return streams_.find(path) != streams_.end();
}

std::vector<std::string> CfbReader::streamPaths() const {
    std::vector<std::string> out;
    for (const auto& kv : streams_) {
        out.push_back(kv.first);
    }
    return out;
}

std::vector<uint8_t> CfbReader::readStream(const std::string& path) const {
    bool complete = true;
    return read(path, false, complete);
}

std::vector<uint8_t> CfbReader::readStreamSalvage(const std::string& path, bool& complete) const {
    return read(path, true, complete);
}

std::vector<uint8_t> CfbReader::read(const std::string& path, bool salvage, bool& complete) const {
    complete = true;
    auto it = streams_.find(path);
    if (it == streams_.end()) {
        throw HwpException(ErrorCode::CorruptFile, "CFB stream not found: " + path);
    }
    const DirEntry& e = entries_[it->second];
    int64_t size64 = e.size;
    if (size64 < 0 || size64 > static_cast<int64_t>(data_.size()) * 2 + 0x100000) {
        if (!salvage) throw HwpException(ErrorCode::CorruptFile, "CFB stream size invalid: " + path);
        size64 = static_cast<int64_t>(data_.size());  // read the chain as far as it goes
        complete = false;
        damaged_ = true;
    }
    if (size64 > 0x7FFFFFFF) {
        if (!salvage) throw HwpException(ErrorCode::CorruptFile, "CFB stream too large: " + path);
        size64 = 0x7FFFFFFF;
        complete = false;
        damaged_ = true;
    }
    int32_t size = static_cast<int32_t>(size64);
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(size));
    if (e.size < miniCutoff_) {
        for (int32_t s : chain(miniFat_, e.startSector)) {
            int64_t off = static_cast<int64_t>(s) * miniSectorSize_;
            if (off + miniSectorSize_ > static_cast<int64_t>(miniStream_.size())) {
                if (salvage) break;
                throw HwpException(ErrorCode::CorruptFile, "CFB mini sector out of range");
            }
            int32_t take = size - static_cast<int32_t>(out.size());
            if (take > miniSectorSize_) take = miniSectorSize_;
            if (take <= 0) break;  // 손상된 크기: 음수 범위로 복사하지 않는다
            int32_t from = static_cast<int32_t>(off);
            out.insert(out.end(), miniStream_.begin() + from, miniStream_.begin() + from + take);
            if (static_cast<int32_t>(out.size()) >= size) break;
        }
    } else {
        for (int32_t s : chain(fat_, e.startSector)) {
            if (salvage && static_cast<int64_t>(s + 2) * sectorSize_ > static_cast<int64_t>(data_.size())) break;
            int32_t off = sectorOffset(s);
            int32_t take = size - static_cast<int32_t>(out.size());
            if (take > sectorSize_) take = sectorSize_;
            if (take <= 0) break;
            out.insert(out.end(), data_.begin() + off, data_.begin() + off + take);
            if (static_cast<int32_t>(out.size()) >= size) break;
        }
    }
    if (static_cast<int32_t>(out.size()) != size) {
        if (salvage) {
            if (static_cast<int64_t>(out.size()) < e.size) complete = false;
            damaged_ = true;
            return out;
        }
        throw HwpException(ErrorCode::CorruptFile, "CFB stream truncated: " + path);
    }
    return out;
}

} // namespace io
} // namespace hwpimg
