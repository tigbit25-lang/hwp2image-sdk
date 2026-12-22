// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.ZipReader
//
// [한글] ZIP 읽기 (HWPX).
//
// Minimal read-only ZIP reader (stored and DEFLATE entries) for HWPX packages.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hwpimg {
namespace io {

class ZipReader {
public:
    explicit ZipReader(std::vector<uint8_t> fileData);

    static bool isZip(const std::vector<uint8_t>& data);

    bool has(const std::string& name) const;
    std::vector<uint8_t> read(const std::string& name) const;
    std::vector<std::string> names() const;

    /// Reads what can be read of an entry in a damaged package: the data up to the damage.
    /// `complete` tells whether the whole entry was read.
    std::vector<uint8_t> readSalvage(const std::string& name, bool& complete) const;
    /// True when the package structure was damaged (its entries were found by scanning).
    bool damaged() const { return damaged_; }

    /// Makes read(name) return `content` instead of the stored entry (used for parts
    /// decrypted from a password-protected package).
    void replace(const std::string& name, std::vector<uint8_t> content);

private:
    struct Entry {
        std::string name;
        int32_t method = 0;
        int64_t compressedSize = 0;
        int64_t size = 0;
        int64_t localHeaderOffset = 0;
    };

    const Entry* find(const std::string& name) const;
    bool readCentralDirectory();
    void scanLocalHeaders();
    std::vector<uint8_t> readEntry(const std::string& name, bool salvage, bool& complete) const;

    std::vector<uint8_t> data_;
    std::vector<Entry> entries_;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> replaced_;
    bool damaged_ = false;
};

} // namespace io
} // namespace hwpimg
