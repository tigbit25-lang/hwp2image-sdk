// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/crypto/Aes.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace crypto {

namespace {

// [한글] AES (FIPS 197). 배포용 HWP 문서, 암호 HWP 5.0, 암호 HWPX 를 풀 때 쓴다.
// S-상자(GF(2^8) 곱셈 역원 + 아핀 변환), 역 S-상자, 빠른 암호화용 표(te)를 처음 쓸 때 한 번 계산한다 (큰 상수표를 소스에 두지 않기 위함).
struct Tables {
    uint8_t sbox[256];
    uint8_t inv[256];
    uint32_t te[4][256];  // SubBytes + MixColumns per row, for fast encryption
    Tables() {
        // Build the S-box from the multiplicative inverse in GF(2^8) and the affine map.
        uint8_t p = 1;
        uint8_t q = 1;
        do {
            p = static_cast<uint8_t>(p ^ (p << 1) ^ ((p & 0x80) != 0 ? 0x1B : 0));
            q = static_cast<uint8_t>(q ^ (q << 1));
            q = static_cast<uint8_t>(q ^ (q << 2));
            q = static_cast<uint8_t>(q ^ (q << 4));
            if ((q & 0x80) != 0) q = static_cast<uint8_t>(q ^ 0x09);
            uint8_t x = static_cast<uint8_t>(q ^ rotl(q, 1) ^ rotl(q, 2) ^ rotl(q, 3) ^ rotl(q, 4));
            sbox[p] = static_cast<uint8_t>(x ^ 0x63);
        } while (p != 1);
        sbox[0] = 0x63;
        for (int32_t i = 0; i < 256; i++) inv[sbox[i]] = static_cast<uint8_t>(i);
        for (int32_t i = 0; i < 256; i++) {
            uint8_t v = sbox[i];
            uint8_t v2 = static_cast<uint8_t>((v << 1) ^ ((v & 0x80) != 0 ? 0x1B : 0));
            uint8_t v3 = static_cast<uint8_t>(v2 ^ v);
            uint32_t w = (static_cast<uint32_t>(v2) << 24) | (static_cast<uint32_t>(v) << 16) |
                         (static_cast<uint32_t>(v) << 8) | v3;
            for (int32_t r = 0; r < 4; r++) {
                te[r][i] = w;
                w = (w >> 8) | (w << 24);
            }
        }
    }
    // [한글] 8비트 왼쪽 회전 (S-상자 아핀 변환에 씀).
    static uint8_t rotl(uint8_t v, int32_t s) {
        return static_cast<uint8_t>((v << s) | (v >> (8 - s)));
    }
};

// [한글] 표를 한 번만 만들어 돌려준다.
const Tables& tables() {
    static const Tables t;
    return t;
}

// [한글] GF(2^8) 에서 x(=2)를 곱한다 (MixColumns).
uint8_t xtime(uint8_t v) {
    return static_cast<uint8_t>((v << 1) ^ ((v & 0x80) != 0 ? 0x1B : 0));
}

// [한글] GF(2^8) 곱셈 (역 MixColumns 의 9, 11, 13, 14 곱).
uint8_t mul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    while (b != 0) {
        if ((b & 1) != 0) r = static_cast<uint8_t>(r ^ a);
        a = xtime(a);
        b = static_cast<uint8_t>(b >> 1);
    }
    return r;
}

// [한글] 4바이트 워드의 각 바이트에 S-상자 적용 (키 확장).
uint32_t subWord(uint32_t w) {
    const uint8_t* s = tables().sbox;
    return (static_cast<uint32_t>(s[(w >> 24) & 0xFF]) << 24) | (static_cast<uint32_t>(s[(w >> 16) & 0xFF]) << 16) |
           (static_cast<uint32_t>(s[(w >> 8) & 0xFF]) << 8) | s[w & 0xFF];
}

// [한글] 상태 16바이트에 라운드 키 4워드를 XOR.
void addRoundKey(uint8_t* st, const uint32_t* k) {
    for (int32_t c = 0; c < 4; c++) {
        st[c * 4] ^= static_cast<uint8_t>(k[c] >> 24);
        st[c * 4 + 1] ^= static_cast<uint8_t>(k[c] >> 16);
        st[c * 4 + 2] ^= static_cast<uint8_t>(k[c] >> 8);
        st[c * 4 + 3] ^= static_cast<uint8_t>(k[c]);
    }
}

} // namespace

// [한글] 16 또는 32바이트 키로 라운드 키를 확장한다 (AES-128 은 10라운드, AES-256 은 14라운드).
// 오류: 키 길이가 다르면 InvalidArgument.
Aes::Aes(const std::vector<uint8_t>& key) {
    int32_t nk = static_cast<int32_t>(key.size() / 4);
    if (key.size() != 16 && key.size() != 32) throw HwpException(ErrorCode::InvalidArgument, "AES key size");
    rounds_ = nk + 6;
    int32_t total = 4 * (rounds_ + 1);
    for (int32_t i = 0; i < nk; i++) {
        enc_[i] = (static_cast<uint32_t>(key[4 * i]) << 24) | (static_cast<uint32_t>(key[4 * i + 1]) << 16) |
                  (static_cast<uint32_t>(key[4 * i + 2]) << 8) | key[4 * i + 3];
    }
    uint8_t rcon = 1;
    for (int32_t i = nk; i < total; i++) {
        uint32_t t = enc_[i - 1];
        if (i % nk == 0) {
            t = subWord((t << 8) | (t >> 24)) ^ (static_cast<uint32_t>(rcon) << 24);
            rcon = xtime(rcon);
        } else if (nk > 6 && i % nk == 4) {
            t = subWord(t);
        }
        enc_[i] = enc_[i - nk] ^ t;
    }
    // The decryption schedule is the encryption schedule in reverse round order.
    for (int32_t r = 0; r <= rounds_; r++) {
        for (int32_t c = 0; c < 4; c++) dec_[r * 4 + c] = enc_[(rounds_ - r) * 4 + c];
    }
}

// [한글] 16바이트 블록 하나를 제자리 암호화: SubBytes, ShiftRows, MixColumns, AddRoundKey 를 라운드마다.
void Aes::encryptBlock(uint8_t* st) const {
    const Tables& t = tables();
    // Columns as big-endian words; each round is four table lookups per column.
    uint32_t c[4];
    for (int32_t i = 0; i < 4; i++) {
        c[i] = ((static_cast<uint32_t>(st[i * 4]) << 24) | (static_cast<uint32_t>(st[i * 4 + 1]) << 16) |
                (static_cast<uint32_t>(st[i * 4 + 2]) << 8) | st[i * 4 + 3]) ^
               enc_[i];
    }
    for (int32_t round = 1; round < rounds_; round++) {
        uint32_t n[4];
        for (int32_t i = 0; i < 4; i++) {
            n[i] = t.te[0][c[i] >> 24] ^ t.te[1][(c[(i + 1) & 3] >> 16) & 0xFF] ^
                   t.te[2][(c[(i + 2) & 3] >> 8) & 0xFF] ^ t.te[3][c[(i + 3) & 3] & 0xFF] ^ enc_[round * 4 + i];
        }
        for (int32_t i = 0; i < 4; i++) c[i] = n[i];
    }
    const uint8_t* s = t.sbox;
    for (int32_t i = 0; i < 4; i++) {
        uint32_t k = enc_[rounds_ * 4 + i];
        st[i * 4] = static_cast<uint8_t>(s[c[i] >> 24] ^ (k >> 24));
        st[i * 4 + 1] = static_cast<uint8_t>(s[(c[(i + 1) & 3] >> 16) & 0xFF] ^ (k >> 16));
        st[i * 4 + 2] = static_cast<uint8_t>(s[(c[(i + 2) & 3] >> 8) & 0xFF] ^ (k >> 8));
        st[i * 4 + 3] = static_cast<uint8_t>(s[c[(i + 3) & 3] & 0xFF] ^ k);
    }
}

// [한글] 16바이트 블록 하나를 제자리 복호화 (역 연산을 역순으로).
void Aes::decryptBlock(uint8_t* st) const {
    const uint8_t* inv = tables().inv;
    addRoundKey(st, dec_);
    for (int32_t round = 1; round <= rounds_; round++) {
        uint8_t t[16];
        // InvShiftRows + InvSubBytes
        for (int32_t c = 0; c < 4; c++) {
            for (int32_t r = 0; r < 4; r++) t[((c + r) % 4) * 4 + r] = inv[st[c * 4 + r]];
        }
        for (int32_t i = 0; i < 16; i++) st[i] = t[i];
        addRoundKey(st, dec_ + round * 4);
        if (round != rounds_) {
            for (int32_t c = 0; c < 4; c++) {
                uint8_t a0 = st[c * 4], a1 = st[c * 4 + 1], a2 = st[c * 4 + 2], a3 = st[c * 4 + 3];
                st[c * 4] = static_cast<uint8_t>(mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9));
                st[c * 4 + 1] = static_cast<uint8_t>(mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13));
                st[c * 4 + 2] = static_cast<uint8_t>(mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11));
                st[c * 4 + 3] = static_cast<uint8_t>(mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14));
            }
        }
    }
}

// [한글] data 의 offset 부터 끝까지 16바이트씩 ECB 복호화한 결과 (배포용 문서). 끝이 16의 배수가 아니면 0을 채워 마지막 블록까지 푼다.
std::vector<uint8_t> Aes::decryptEcb(const std::vector<uint8_t>& key, const std::vector<uint8_t>& data,
                                     size_t offset) {
    Aes aes(key);
    size_t n = offset < data.size() ? data.size() - offset : 0;
    std::vector<uint8_t> out((n + 15) / 16 * 16, 0);
    for (size_t i = 0; i < n; i++) out[i] = data[offset + i];
    for (size_t i = 0; i < out.size(); i += 16) aes.decryptBlock(&out[i]);
    return out;
}

// [한글] CBC 복호화 (암호 HWPX): 블록을 풀고 앞 암호문 블록(처음은 iv)과 XOR. 패딩은 지우지 않는다 (뒤의 Deflate 해제가 끝을 안다).
// 오류: iv 가 16바이트가 아니거나 데이터가 16의 배수가 아니면 CorruptFile.
std::vector<uint8_t> Aes::decryptCbc(const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
                                     const std::vector<uint8_t>& data) {
    if (iv.size() != 16 || data.size() % 16 != 0) throw HwpException(ErrorCode::CorruptFile, "AES-CBC data size");
    Aes aes(key);
    std::vector<uint8_t> out(data);
    uint8_t prev[16];
    for (int32_t i = 0; i < 16; i++) prev[i] = iv[i];
    for (size_t i = 0; i < out.size(); i += 16) {
        uint8_t cur[16];
        for (int32_t j = 0; j < 16; j++) cur[j] = out[i + j];
        aes.decryptBlock(&out[i]);
        for (int32_t j = 0; j < 16; j++) {
            out[i + j] ^= prev[j];
            prev[j] = cur[j];
        }
    }
    return out;
}

} // namespace crypto
} // namespace hwpimg
