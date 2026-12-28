// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/Inflate.h"

#include "hwpimg/HwpException.h"

#include <algorithm>
#include <cstring>

namespace hwpimg {
namespace io {

namespace {

// [한글] Deflate(RFC 1951) 해제기. HWP 5.0 스트림, HWPX(ZIP) 항목, PNG 이미지 해제에 쓴다.
// 아래 표들은 RFC 1951 의 길이·거리 기본값과 추가 비트 수, 코드 길이 코드의 전송 순서다.
const int32_t MAX_BITS = 15;

const int32_t LENGTH_BASE[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int32_t LENGTH_EXTRA[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                  2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int32_t DIST_BASE[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                               33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                               1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const int32_t DIST_EXTRA[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
const int32_t CODE_LENGTH_ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

/// Canonical Huffman table: count[len] codes per length, symbols sorted by code.
// [한글] 정규(canonical) 허프만 디코딩 표. 코드 길이 배열로 만들고,
// 짧은 코드는 빠른 표(buildFast)로 한 번에, 긴 코드는 길이별 개수 표로 한 비트씩 찾는다.
class Huffman {
public:
    static const int32_t FAST_BITS = 10;

    std::vector<int32_t> count;
    std::vector<int32_t> symbol;
    /// Codes of up to FAST_BITS bits, indexed by the next FAST_BITS input bits (first bit
    /// lowest): symbol << 4 | code length, or 0 for longer codes.
    std::vector<int32_t> fast;

    Huffman() : count(MAX_BITS + 1, 0) {}

    // [한글] 기호 n개의 코드 길이로 길이별 개수와 기호 순서 표를 만든다 (RFC 1951 3.2.2 의 정규 코드).
    void build(const std::vector<int32_t>& lengths, int32_t n) {
        count.assign(MAX_BITS + 1, 0);
        symbol.assign(static_cast<size_t>(n), 0);
        for (int32_t i = 0; i < n; i++) {
            count[lengths[i]]++;
        }
        buildFast(lengths, n);
        std::vector<int32_t> offs(MAX_BITS + 1, 0);
        for (int32_t len = 1; len < MAX_BITS; len++) {
            offs[len + 1] = offs[len] + count[len];
        }
        for (int32_t i = 0; i < n; i++) {
            if (lengths[i] != 0) {
                symbol[offs[lengths[i]]++] = i;
            }
        }
    }

private:
    // [한글] 짧은 코드(빠른 표 비트 수 이하)는 비트 순서를 뒤집어 표에 바로 넣어 한 번의 조회로 기호를 찾게 한다.
    void buildFast(const std::vector<int32_t>& lengths, int32_t n) {
        fast.assign(static_cast<size_t>(1) << FAST_BITS, 0);
        // Canonical codes (RFC 1951 3.2.2), then each short code in every table slot whose
        // low bits are the code read first-bit-first.
        std::vector<int32_t> next(MAX_BITS + 2, 0);
        int32_t code = 0;
        int32_t prevCount = 0;  // codes of the previous length (count[0] counts unused symbols)
        for (int32_t len = 1; len <= MAX_BITS; len++) {
            code = (code + prevCount) << 1;
            next[len] = code;
            prevCount = count[len];
        }
        for (int32_t i = 0; i < n; i++) {
            int32_t len = lengths[i];
            if (len == 0) continue;
            int32_t c = next[len]++;
            if (len > FAST_BITS) continue;
            int32_t rev = 0;
            for (int32_t b = 0; b < len; b++) rev |= ((c >> b) & 1) << (len - 1 - b);
            for (int32_t k = rev; k < (1 << FAST_BITS); k += 1 << len) fast[static_cast<size_t>(k)] = i << 4 | len;
        }
    }
};

// [한글] 비트 단위로 입력을 읽으며 블록(저장/고정 허프만/동적 허프만)을 차례로 풀어 out 에 붙인다.
// 손상된 입력(잘못된 코드, 범위 밖 거리, 입력 끝)은 CorruptFile 예외. 출력이 상한(MAX_OUTPUT)을 넘어도 예외 (압축 폭탄 방지).
class Decoder {
    static const int32_t MAX_COPY = 258;
    static const int64_t FAST_MASK = (1LL << Huffman::FAST_BITS) - 1;

public:
    Decoder(const std::vector<uint8_t>& in, int32_t offset, int32_t length, std::vector<uint8_t>& out)
        : in_(in), pos_(offset), end_(offset + length), out_(out), outSize_(0), bitBuf_(0), bitCnt_(0) {}

    // [한글] 마지막 블록 표시(BFINAL)가 나올 때까지 블록 종류(BTYPE)에 따라 stored/fixedBlock/dynamicBlock 을 부른다.
    void run() {
        int32_t last;
        do {
            last = bits(1);
            int32_t type = bits(2);
            if (type == 0) {
                stored();
            } else if (type == 1) {
                fixedBlock();
            } else if (type == 2) {
                dynamicBlock();
            } else {
                throw HwpException(ErrorCode::CorruptFile, "Invalid DEFLATE block type");
            }
        } while (last == 0);
    }

    /// Cuts the output buffer to the bytes decoded so far (also after an error).
    // [한글] 출력 버퍼는 넉넉히 잡아 두고 채우므로, 끝나면(오류로 끝나도) 실제로 푼 크기로 자른다.
    void finish() { out_.resize(static_cast<size_t>(outSize_)); }

private:
    // [한글] 입력에서 need 비트를 낮은 비트부터 꺼낸다. 입력이 끝나면 CorruptFile 예외.
    int32_t bits(int32_t need) {
        while (bitCnt_ < need) {
            if (pos_ >= end_) {
                throw HwpException(ErrorCode::CorruptFile, "DEFLATE stream truncated");
            }
            bitBuf_ |= static_cast<int64_t>(in_[pos_++] & 0xFF) << bitCnt_;
            bitCnt_ += 8;
        }
        return take(need);
    }

    // [한글] 이미 읽어 둔 비트에서 need 비트를 꺼낸다. 비트 버퍼는 56비트까지만 채우므로 음수가 되지 않는다.
    int32_t take(int32_t need) {
        int32_t val = static_cast<int32_t>(bitBuf_ & ((1LL << need) - 1));
        bitBuf_ >>= need;
        bitCnt_ -= need;
        return val;
    }

    // [한글] 압축 안 한 블록: 바이트 경계로 맞추고 LEN/NLEN(보수 검사) 뒤의 LEN 바이트를 그대로 복사한다.
    void stored() {
        pos_ -= bitCnt_ / 8;  // whole bytes read ahead by the table lookup go back to the input
        bitBuf_ = 0;
        bitCnt_ = 0;
        if (pos_ + 4 > end_) {
            throw HwpException(ErrorCode::CorruptFile, "DEFLATE stored block truncated");
        }
        int32_t len = (in_[pos_] & 0xFF) | ((in_[pos_ + 1] & 0xFF) << 8);
        int32_t nlen = (in_[pos_ + 2] & 0xFF) | ((in_[pos_ + 3] & 0xFF) << 8);
        pos_ += 4;
        if (len != (~nlen & 0xFFFF)) {
            throw HwpException(ErrorCode::CorruptFile, "DEFLATE stored length mismatch");
        }
        if (pos_ + len > end_) {
            throw HwpException(ErrorCode::CorruptFile, "DEFLATE stored block truncated");
        }
        ensureRoom(len);
        std::copy(in_.begin() + pos_, in_.begin() + pos_ + len, out_.begin() + outSize_);
        outSize_ += len;
        pos_ += len;
    }

    // [한글] 허프만 기호 하나를 읽는다. 빠른 표에 있으면 바로, 없으면 한 비트씩 길이를 늘려 찾는다.
    int32_t decode(const Huffman& h) {
        // Table lookup for short codes when enough bits are at hand.
        while (bitCnt_ < Huffman::FAST_BITS && pos_ < end_) {
            bitBuf_ |= static_cast<int64_t>(in_[pos_++] & 0xFF) << bitCnt_;
            bitCnt_ += 8;
        }
        if (!h.fast.empty()) {
            int32_t e = h.fast[static_cast<size_t>(bitBuf_ & ((1 << Huffman::FAST_BITS) - 1))];
            int32_t len = e & 15;
            if (len != 0 && len <= bitCnt_) {
                bitBuf_ >>= len;
                bitCnt_ -= len;
                return e >> 4;
            }
        }
        int32_t code = 0;
        int32_t first = 0;
        int32_t index = 0;
        for (int32_t len = 1; len <= MAX_BITS; len++) {
            code |= bits(1);
            int32_t cnt = h.count[len];
            if (code - cnt < first) {
                return h.symbol[index + (code - first)];
            }
            index += cnt;
            first += cnt;
            first <<= 1;
            code <<= 1;
        }
        throw HwpException(ErrorCode::CorruptFile, "Invalid Huffman code");
    }

    // [한글] 출력에 add 바이트를 더해도 상한을 넘지 않는지 확인하고, 버퍼가 모자라면 늘린다.
    void ensureRoom(int32_t add) {
        int64_t need = static_cast<int64_t>(outSize_) + add;
        if (need > Inflate::MAX_OUTPUT) {
            throw HwpException(ErrorCode::CorruptFile, "Decompressed data too large");
        }
        if (need > static_cast<int64_t>(out_.size())) {
            out_.resize(static_cast<size_t>(std::max<int64_t>(need, static_cast<int64_t>(out_.size()) * 2 + 1024)));
        }
    }

    // [한글] dist 만큼 앞의 len 바이트를 출력 끝에 복사한다 (겹치면 방금 쓴 바이트를 다시 읽어 되풀이한다). 자리는 미리 잡아 둔다.
    void copyBack(int32_t dist, int32_t len) {
        uint8_t* to = out_.data() + outSize_;
        const uint8_t* from = to - dist;
        if (dist >= len) {
            std::memcpy(to, from, static_cast<size_t>(len));
        } else {
            for (int32_t i = 0; i < len; i++) to[i] = from[i];
        }
        outSize_ += len;
    }

    // [한글] 블록 본문: 리터럴(0..255)은 그대로 쓰고, 256 은 블록 끝, 257..285 는 길이 코드다.
    // 길이 다음에 거리 코드를 읽어 이미 나온 출력의 거리만큼 앞에서 길이만큼 복사한다 (겹치는 복사 허용).
    void codes(const Huffman& lencode, const Huffman& distcode) {
        for (;;) {
            // Fast path away from the end of the input: one refill covers a whole symbol (at most
            // 15 + 5 + 15 + 13 bits), so nothing has to check for the end of the data.
            while (end_ - pos_ >= 8 && static_cast<int64_t>(out_.size()) - outSize_ >= MAX_COPY) {
                while (bitCnt_ <= 48) {
                    bitBuf_ |= static_cast<int64_t>(in_[pos_++] & 0xFF) << bitCnt_;
                    bitCnt_ += 8;
                }
                int32_t e = lencode.fast[static_cast<size_t>(bitBuf_ & FAST_MASK)];
                int32_t sym;
                if ((e & 15) != 0) {
                    bitBuf_ >>= e & 15;
                    bitCnt_ -= e & 15;
                    sym = e >> 4;
                } else {
                    sym = decode(lencode);
                }
                if (sym < 256) {
                    out_[static_cast<size_t>(outSize_++)] = static_cast<uint8_t>(sym);
                } else if (sym == 256) {
                    return;
                } else {
                    copyMatch(sym - 257, distcode);
                }
            }
            // One symbol at a time near the end of the input or of the buffer.
            int32_t sym = decode(lencode);
            if (sym < 256) {
                ensureRoom(1);
                out_[static_cast<size_t>(outSize_++)] = static_cast<uint8_t>(sym);
            } else if (sym == 256) {
                return;
            } else {
                copyMatch(sym - 257, distcode);
            }
        }
    }

    // [한글] 길이 기호 다음의 추가 비트와 거리 코드를 읽고 그만큼 앞에서 복사한다.
    void copyMatch(int32_t sym, const Huffman& distcode) {
        if (sym >= 29) {
            throw HwpException(ErrorCode::CorruptFile, "Invalid DEFLATE length symbol");
        }
        int32_t len = LENGTH_BASE[sym] + bits(LENGTH_EXTRA[sym]);
        int32_t dsym = decode(distcode);
        if (dsym >= 30) {
            throw HwpException(ErrorCode::CorruptFile, "Invalid DEFLATE distance symbol");
        }
        int32_t dist = DIST_BASE[dsym] + bits(DIST_EXTRA[dsym]);
        if (dist > outSize_) {
            throw HwpException(ErrorCode::CorruptFile, "DEFLATE distance too far back");
        }
        ensureRoom(len);
        copyBack(dist, len);
    }

    // [한글] 고정 허프만 블록: RFC 1951 이 정한 코드 길이(0-143:8, 144-255:9, 256-279:7, 280-287:8, 거리 5)로 표를 만든다.
    void fixedBlock() {
        if (fixedLen_.symbol.empty()) {
            std::vector<int32_t> lengths(288, 0);
            for (int32_t i = 0; i < 144; i++) lengths[i] = 8;
            for (int32_t i = 144; i < 256; i++) lengths[i] = 9;
            for (int32_t i = 256; i < 280; i++) lengths[i] = 7;
            for (int32_t i = 280; i < 288; i++) lengths[i] = 8;
            fixedLen_.build(lengths, 288);
            std::vector<int32_t> dl(30, 5);
            fixedDist_.build(dl, 30);
        }
        codes(fixedLen_, fixedDist_);
    }

    // [한글] 동적 허프만 블록: 블록 머리의 코드 길이 코드로 리터럴/길이·거리 코드 길이를 읽고
    // (16: 앞 길이 반복, 17/18: 0 반복) 두 표를 만든 뒤 codes 로 푼다.
    void dynamicBlock() {
        int32_t nlen = bits(5) + 257;
        int32_t ndist = bits(5) + 1;
        int32_t ncode = bits(4) + 4;
        if (nlen > 286 || ndist > 30) {
            throw HwpException(ErrorCode::CorruptFile, "Invalid DEFLATE dynamic header");
        }
        std::vector<int32_t> lengths(320, 0);
        for (int32_t i = 0; i < ncode; i++) {
            lengths[CODE_LENGTH_ORDER[i]] = bits(3);
        }
        Huffman lencode;
        lencode.build(lengths, 19);

        int32_t index = 0;
        std::fill(lengths.begin(), lengths.end(), 0);
        while (index < nlen + ndist) {
            int32_t sym = decode(lencode);
            if (sym < 16) {
                lengths[index++] = sym;
            } else {
                int32_t len = 0;
                int32_t repeat;
                if (sym == 16) {
                    if (index == 0) {
                        throw HwpException(ErrorCode::CorruptFile, "DEFLATE repeat with no previous length");
                    }
                    len = lengths[index - 1];
                    repeat = 3 + bits(2);
                } else if (sym == 17) {
                    repeat = 3 + bits(3);
                } else {
                    repeat = 11 + bits(7);
                }
                if (index + repeat > nlen + ndist) {
                    throw HwpException(ErrorCode::CorruptFile, "DEFLATE too many lengths");
                }
                while (repeat-- > 0) {
                    lengths[index++] = len;
                }
            }
        }
        std::vector<int32_t> litLengths(lengths.begin(), lengths.begin() + nlen);
        std::vector<int32_t> distLengths(lengths.begin() + nlen, lengths.begin() + nlen + ndist);
        Huffman lit;
        lit.build(litLengths, nlen);
        Huffman dist;
        dist.build(distLengths, ndist);
        codes(lit, dist);
    }

    const std::vector<uint8_t>& in_;
    int32_t pos_;
    int32_t end_;
    std::vector<uint8_t>& out_;
    int32_t outSize_;  // bytes decoded so far; out_ is kept larger
    int64_t bitBuf_;
    int32_t bitCnt_;
    Huffman fixedLen_;
    Huffman fixedDist_;
};

} // namespace

// [한글] input[offset, offset+length) 의 raw Deflate 를 푼다. expectedSize 는 미리 잡을 출력 크기 힌트(0이면 추정).
// 오류: 범위가 틀리면 InvalidArgument, 데이터가 깨졌으면 CorruptFile.
std::vector<uint8_t> Inflate::inflateRaw(const std::vector<uint8_t>& input, int32_t offset, int32_t length,
                                         int32_t expectedSize) {
    if (offset < 0 || length < 0 || static_cast<int64_t>(offset) + length > static_cast<int64_t>(input.size())) {
        throw HwpException(ErrorCode::InvalidArgument, "Inflate range out of bounds");
    }
    std::vector<uint8_t> out;
    // The hints come from the file, so they only size the first buffer (never beyond the limit).
    int64_t guess = expectedSize > 0 ? static_cast<int64_t>(expectedSize) + 258 : static_cast<int64_t>(length) * 4;
    out.resize(static_cast<size_t>(std::min<int64_t>(guess, static_cast<int64_t>(length) * 1032 + 258)));
    Decoder d(input, offset, length, out);
    d.run();
    d.finish();
    return out;
}

// [한글] 버퍼 전체를 raw Deflate 로 푼다.
std::vector<uint8_t> Inflate::inflateRaw(const std::vector<uint8_t>& input) {
    return inflateRaw(input, 0, static_cast<int32_t>(input.size()), 0);
}

// [한글] 버퍼 전체를 손상 허용 모드로 푼다.
std::vector<uint8_t> Inflate::inflateRawSalvage(const std::vector<uint8_t>& input, bool& complete) {
    return inflateRawSalvage(input, 0, static_cast<int32_t>(input.size()), complete);
}

// [한글] 손상 허용 해제: 중간에 깨져도 예외 대신 그때까지 푼 내용을 돌려주고 complete=false 로 알린다
// (잘린 HWP 문서에서 앞부분이라도 보여 주기 위함).
std::vector<uint8_t> Inflate::inflateRawSalvage(const std::vector<uint8_t>& input, int32_t offset, int32_t length,
                                                bool& complete) {
    std::vector<uint8_t> out;
    if (offset < 0 || length <= 0 || static_cast<int64_t>(offset) + length > static_cast<int64_t>(input.size())) {
        complete = false;
        return out;
    }
    out.resize(static_cast<size_t>(length) * 4);
    Decoder d(input, offset, length, out);
    complete = true;
    try {
        d.run();
    } catch (const HwpException&) {
        complete = false;  // keep what was decoded before the damage
    }
    d.finish();
    return out;
}

// [한글] zlib 스트림(2바이트 머리 + Deflate + Adler-32)을 푼다. 머리의 방식(8=Deflate),
// 검사값(31의 배수), 사전 사용 비트(지원 안 함)를 확인한다. 끝의 Adler-32 는 확인하지 않는다.
// 오류: 머리가 틀리거나 너무 짧으면 CorruptFile.
std::vector<uint8_t> Inflate::inflateZlib(const std::vector<uint8_t>& input) {
    if (input.size() < 6) {
        throw HwpException(ErrorCode::CorruptFile, "zlib stream too short");
    }
    int32_t cmf = input[0] & 0xFF;
    int32_t flg = input[1] & 0xFF;
    if ((cmf & 0x0F) != 8 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20) != 0) {
        throw HwpException(ErrorCode::CorruptFile, "Invalid zlib header");
    }
    return inflateRaw(input, 2, static_cast<int32_t>(input.size()) - 2, 0);
}

} // namespace io
} // namespace hwpimg
