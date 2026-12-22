// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.crypto.HwpCrypto
//
// [한글] HWP 5.0 암호 문서 풀기.
//
// Stream decryption for HWP 5.0 files:
//  - distribution (read-only) documents keep their sections in ViewText/SectionN,
//    led by a DISTRIBUTE_DOC_DATA record that hides an AES-128 key; the rest of
//    the stream is AES-128 ECB;
//  - password documents (FileHeader EncryptVersion 4) encrypt every stream with
//    AES-128 in 1-bit CFB mode under a key derived from the password with SHA-1.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace crypto {

class HwpCrypto {
public:
    /// Decrypts a ViewText section stream. The result is still DEFLATE compressed
    /// when the document is. Throws HwpException(CorruptFile) on a malformed stream.
    static std::vector<uint8_t> decryptDistributionStream(const std::vector<uint8_t>& raw);

    /// AES-128 key for an HWP 5.0 password document. `password` is UTF-8.
    static std::vector<uint8_t> hwp5PasswordKey(const std::string& password);

    /// Decrypts one stream of an HWP 5.0 password document (AES-128 CFB-1, zero IV).
    static std::vector<uint8_t> decryptHwp5Stream(const std::vector<uint8_t>& raw, const std::vector<uint8_t>& key);

    /// The 256-byte DISTRIBUTE_DOC_DATA payload, decoded with the Visual C++ rand() sequence.
    static std::vector<uint8_t> decodeDistributeData(const std::vector<uint8_t>& data, size_t offset);
};

} // namespace crypto
} // namespace hwpimg
