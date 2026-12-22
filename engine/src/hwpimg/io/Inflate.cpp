// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/Inflate.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace io {

namespace {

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
class Huffman {
public:
    static const int32_t FAST_BITS = 9;

    std::vector<int32_t> count;
    std::vector<int32_t> symbol;
    /// Codes of up to FAST_BITS bits, indexed by the next FAST_BITS input bits (first bit
    /// lowest): symbol << 4 | code length, or 0 for longer codes.
    std::vector<int32_t> fast;

    Huffman() : count(MAX_BITS + 1, 0) {}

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

class Decoder {
public:
    Decoder(const std::vector<uint8_t>& in, int32_t offset, int32_t length, std::vector<uint8_t>& out)
        : in_(in), pos_(offset), end_(offset + length), out_(out), bitBuf_(0), bitCnt_(0) {}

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

    int32_t position() const { return pos_ - bitCnt_ / 8; }

private:
    int32_t bits(int32_t need) {
        int32_t val = bitBuf_;
        while (bitCnt_ < need) {
            if (pos_ >= end_) {
                throw HwpException(ErrorCode::CorruptFile, "DEFLATE stream truncated");
            }
            val |= (in_[pos_++] & 0xFF) << bitCnt_;
            bitCnt_ += 8;
        }
        bitBuf_ = static_cast<int32_t>(static_cast<uint32_t>(val) >> need); // Java: val >>> need
        bitCnt_ -= need;
        return val & ((1 << need) - 1);
    }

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
        out_.insert(out_.end(), in_.begin() + pos_, in_.begin() + pos_ + len);
        pos_ += len;
    }

    int32_t decode(const Huffman& h) {
        // Table lookup for short codes when enough bits are at hand.
        while (bitCnt_ < Huffman::FAST_BITS && pos_ < end_) {
            bitBuf_ |= (in_[pos_++] & 0xFF) << bitCnt_;
            bitCnt_ += 8;
        }
        if (!h.fast.empty()) {
            int32_t e = h.fast[static_cast<size_t>(bitBuf_ & ((1 << Huffman::FAST_BITS) - 1))];
            int32_t len = e & 15;
            if (len != 0 && len <= bitCnt_) {
                bitBuf_ = static_cast<int32_t>(static_cast<uint32_t>(bitBuf_) >> len);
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

    void ensureRoom(int32_t add) {
        if (static_cast<int64_t>(out_.size()) + add > Inflate::MAX_OUTPUT) {
            throw HwpException(ErrorCode::CorruptFile, "Decompressed data too large");
        }
    }

    void codes(const Huffman& lencode, const Huffman& distcode) {
        for (;;) {
            int32_t sym = decode(lencode);
            if (sym < 256) {
                ensureRoom(1);
                out_.push_back(static_cast<uint8_t>(sym));
            } else if (sym == 256) {
                return;
            } else {
                sym -= 257;
                if (sym >= 29) {
                    throw HwpException(ErrorCode::CorruptFile, "Invalid DEFLATE length symbol");
                }
                int32_t len = LENGTH_BASE[sym] + bits(LENGTH_EXTRA[sym]);
                int32_t dsym = decode(distcode);
                if (dsym >= 30) {
                    throw HwpException(ErrorCode::CorruptFile, "Invalid DEFLATE distance symbol");
                }
                int32_t dist = DIST_BASE[dsym] + bits(DIST_EXTRA[dsym]);
                int32_t size = static_cast<int32_t>(out_.size());
                if (dist > size) {
                    throw HwpException(ErrorCode::CorruptFile, "DEFLATE distance too far back");
                }
                ensureRoom(len);
                int32_t from = size - dist;
                for (int32_t i = 0; i < len; i++) {
                    out_.push_back(out_[from + i]);
                }
            }
        }
    }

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
    int32_t bitBuf_;
    int32_t bitCnt_;
    Huffman fixedLen_;
    Huffman fixedDist_;
};

} // namespace

std::vector<uint8_t> Inflate::inflateRaw(const std::vector<uint8_t>& input, int32_t offset, int32_t length,
                                         int32_t expectedSize) {
    if (offset < 0 || length < 0 || static_cast<int64_t>(offset) + length > static_cast<int64_t>(input.size())) {
        throw HwpException(ErrorCode::InvalidArgument, "Inflate range out of bounds");
    }
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(expectedSize > 0 ? expectedSize : length * 4));
    Decoder d(input, offset, length, out);
    d.run();
    return out;
}

std::vector<uint8_t> Inflate::inflateRaw(const std::vector<uint8_t>& input) {
    return inflateRaw(input, 0, static_cast<int32_t>(input.size()), 0);
}

std::vector<uint8_t> Inflate::inflateRawSalvage(const std::vector<uint8_t>& input, bool& complete) {
    return inflateRawSalvage(input, 0, static_cast<int32_t>(input.size()), complete);
}

std::vector<uint8_t> Inflate::inflateRawSalvage(const std::vector<uint8_t>& input, int32_t offset, int32_t length,
                                                bool& complete) {
    std::vector<uint8_t> out;
    if (offset < 0 || length <= 0 || static_cast<int64_t>(offset) + length > static_cast<int64_t>(input.size())) {
        complete = false;
        return out;
    }
    out.reserve(static_cast<size_t>(length) * 4);
    Decoder d(input, offset, length, out);
    complete = true;
    try {
        d.run();
    } catch (const HwpException&) {
        complete = false;  // keep what was decoded before the damage
    }
    return out;
}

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
