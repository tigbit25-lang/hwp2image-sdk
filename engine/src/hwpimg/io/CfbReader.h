// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.CfbReader
//
// [한글] 복합 문서(CFB/OLE) 읽기: HWP 5.0 과 OLE 개체의 저장 형식.
//
// Read-only reader for the Compound File Binary format (MS-CFB, "OLE2"),
// the container used by HWP 5.0. Supports v3 (512-byte) and v4 (4096-byte)
// sectors, the mini stream, and DIFAT chains.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hwpimg {
namespace io {

class CfbReader {
public:
    /// Takes ownership of the file bytes.
    explicit CfbReader(std::vector<uint8_t> fileData);

    static bool isCfb(const std::vector<uint8_t>& data);

    /// Stream paths use '/' separators, e.g. "BodyText/Section0".
    bool hasStream(const std::string& path) const;
    std::vector<uint8_t> readStream(const std::string& path) const;
    /// Reads what can be read of a stream in a damaged file: the bytes up to the first sector
    /// that is missing or out of the file. `complete` tells whether the whole stream was read.
    std::vector<uint8_t> readStreamSalvage(const std::string& path, bool& complete) const;
    /// True when the file structure had damage that was skipped (a truncated file, a broken
    /// sector chain or directory entry).
    bool damaged() const { return damaged_; }
    std::vector<std::string> streamPaths() const;

private:
    struct DirEntry {
        std::string name; // UTF-8 (HWP stream names are ASCII)
        int32_t type = 0; // 1 storage, 2 stream, 5 root
        int32_t left = -1;
        int32_t right = -1;
        int32_t child = -1;
        int32_t startSector = 0;
        int64_t size = 0;
    };

    void readHeader();
    void readFat();
    void readDirectory();
    void collect(int32_t entryIndex, const std::string& prefix, int32_t depth);
    std::vector<int32_t> chain(const std::vector<int32_t>& table, int32_t start) const;
    int32_t sectorOffset(int32_t sector) const;
    int32_t readI32At(int32_t offset) const;
    int32_t readU16At(int32_t offset) const;
    std::vector<uint8_t> read(const std::string& path, bool salvage, bool& complete) const;

    std::vector<uint8_t> data_;
    int32_t sectorSize_ = 512;
    int32_t miniSectorSize_ = 64;
    int64_t miniCutoff_ = 4096;
    int32_t firstDirSector_ = 0;
    int32_t firstMiniFatSector_ = -2;
    int32_t numFatSectors_ = 0;
    int32_t firstDifatSector_ = -2;
    int32_t numDifatSectors_ = 0;
    std::vector<int32_t> fat_;
    std::vector<int32_t> miniFat_;
    std::vector<DirEntry> entries_;
    std::vector<uint8_t> miniStream_;
    mutable bool damaged_ = false;
    std::map<std::string, int32_t> streams_;
};

} // namespace io
} // namespace hwpimg
