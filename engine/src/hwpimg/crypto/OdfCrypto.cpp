// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/crypto/OdfCrypto.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/crypto/Aes.h"
#include "hwpimg/crypto/Sha.h"
#include "hwpimg/io/Inflate.h"
#include "hwpimg/xml/XmlElement.h"

namespace hwpimg {
namespace crypto {

namespace {

const int32_t MAX_ITERATIONS = 1000000;

bool endsWith(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

void collect(const xml::XmlElement& e, std::vector<const xml::XmlElement*>& out) {
    if (e.is("file-entry")) out.push_back(&e);
    for (const auto& c : e.children) {
        if (!c->isText()) collect(*c, out);
    }
}

} // namespace

std::vector<uint8_t> OdfCrypto::base64(const std::string& text) {
    std::vector<uint8_t> out;
    int32_t acc = 0;
    int32_t bits = 0;
    for (char ch : text) {
        int32_t v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '+') v = 62;
        else if (ch == '/') v = 63;
        else continue; // padding and whitespace
        acc = ((acc << 6) | v) & 0xFFFFFF;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return out;
}

std::vector<OdfCrypto::Entry> OdfCrypto::readManifest(const std::vector<uint8_t>& manifest) {
    std::shared_ptr<xml::XmlElement> root = xml::XmlParser::parse(manifest);
    std::vector<const xml::XmlElement*> files;
    collect(*root, files);
    std::vector<Entry> entries;
    for (const xml::XmlElement* f : files) {
        const xml::XmlElement* enc = f->child("encryption-data");
        if (enc == nullptr) continue;
        const xml::XmlElement* alg = enc->child("algorithm");
        const xml::XmlElement* kd = enc->child("key-derivation");
        const xml::XmlElement* sk = enc->child("start-key-generation");
        if (alg == nullptr || kd == nullptr || sk == nullptr) {
            throw HwpException(ErrorCode::CorruptFile, "HWPX manifest encryption data is incomplete");
        }
        Entry e;
        e.path = f->attr("full-path");
        e.checksum = base64(enc->attr("checksum"));
        e.iv = base64(alg->attr("initialisation-vector"));
        e.salt = base64(kd->attr("salt"));
        e.iterations = kd->attrInt("iteration-count", 0);
        e.keySize = kd->attrInt("key-size", 0);
        if (!endsWith(alg->attr("algorithm-name"), "#aes256-cbc") || e.keySize != 32 || e.iv.size() != 16 ||
            e.salt.empty() || e.iterations <= 0 || e.iterations > MAX_ITERATIONS ||
            !endsWith(sk->attr("start-key-generation-name"), "#sha256") ||
            !endsWith(enc->attr("checksum-type"), "#sha256-1k") || e.checksum.size() != 32 || e.path.empty()) {
            throw HwpException(ErrorCode::Unsupported, "This HWPX encryption scheme is not supported");
        }
        entries.push_back(e);
    }
    return entries;
}

std::vector<uint8_t> OdfCrypto::decrypt(const Entry& entry, const std::string& password,
                                        const std::vector<uint8_t>& ciphertext) {
    if (ciphertext.empty() || ciphertext.size() % 16 != 0) {
        throw HwpException(ErrorCode::WrongPassword, "The password is not correct");
    }
    std::vector<uint8_t> startKey = Sha::sha256(std::vector<uint8_t>(password.begin(), password.end()));
    const Sha::Algorithm prfs[2] = {Sha::SHA1, Sha::SHA256};
    for (Sha::Algorithm prf : prfs) {
        std::vector<uint8_t> key = Sha::pbkdf2(prf, startKey, entry.salt, entry.iterations, entry.keySize);
        std::vector<uint8_t> plain;
        try {
            plain = io::Inflate::inflateRaw(Aes::decryptCbc(key, entry.iv, ciphertext));
        } catch (const HwpException&) {
            continue;
        }
        std::vector<uint8_t> head(plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(
                                                                    plain.size() < 1024 ? plain.size() : 1024));
        if (Sha::sha256(head) == entry.checksum) return plain;
    }
    throw HwpException(ErrorCode::WrongPassword, "The password is not correct");
}

} // namespace crypto
} // namespace hwpimg
