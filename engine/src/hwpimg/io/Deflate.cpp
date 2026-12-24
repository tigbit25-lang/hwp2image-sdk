// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/Deflate.h"

#include "hwpimg/io/Checksum.h"

#include <algorithm>

namespace hwpimg {
namespace io {

namespace {

// [한글] Deflate(RFC 1951) 압축기. PNG·PDF·TIFF 출력에 쓴다.
// 32KB 창에서 해시 체인으로 앞에 나온 같은 문자열(3..258바이트)을 찾아 길이·거리로 바꾸고(LZ77),
// 블록마다 빈도로 허프만 코드를 만들어 동적 허프만 블록으로 쓴다. 압축이 안 되면 저장 블록으로 쓴다.
const int32_t WINDOW_SIZE = 32768;
const int32_t WINDOW_MASK = WINDOW_SIZE - 1;
const int32_t HASH_BITS = 15;
const int32_t HASH_SIZE = 1 << HASH_BITS;
const int32_t MIN_MATCH = 3;
const int32_t MAX_MATCH = 258;
const int32_t BLOCK_SYMBOLS = 1 << 16; // symbols collected before a block is emitted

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

// [한글] 일치 길이(3..258)를 길이 코드 번호(0..28)로 바꾼다.
int32_t lengthCode(int32_t len) {
    int32_t i = 28;
    while (LENGTH_BASE[i] > len) i--;
    return i;
}

// [한글] 거리(1..32768)를 거리 코드 번호(0..29)로 바꾼다.
int32_t distCode(int32_t dist) {
    int32_t i = 29;
    while (DIST_BASE[i] > dist) i--;
    return i;
}

// [한글] 낮은 비트부터 채워 바이트로 내보내는 비트 출력기 (Deflate 비트 순서).
class BitWriter {
public:
    explicit BitWriter(std::vector<uint8_t>& out) : out_(out), acc_(0), count_(0) {}

    void write(int32_t value, int32_t bits) {
        acc_ |= static_cast<int64_t>(value & ((1 << bits) - 1)) << count_;
        count_ += bits;
        while (count_ >= 8) {
            out_.push_back(static_cast<uint8_t>(acc_ & 0xFF));
            acc_ >>= 8;
            count_ -= 8;
        }
    }

    void alignToByte() {
        if (count_ > 0) {
            out_.push_back(static_cast<uint8_t>(acc_ & 0xFF));
            acc_ = 0;
            count_ = 0;
        }
    }

private:
    std::vector<uint8_t>& out_;
    int64_t acc_;
    int32_t count_;
};

/// Builds length-limited Huffman code lengths for `freq` (zero-frequency symbols get length 0).
// [한글] 기호 빈도로 허프만 코드 길이를 만든다 (가장 작은 두 개를 합치는 고전 방식).
// 길이가 limit(리터럴 15, 코드 길이 코드 7)을 넘으면 긴 코드를 줄이고 짧은 코드를 늘려 크래프트 부등식을 다시 맞춘다.
// 기호가 하나뿐이면 길이 1을 준다 (디코더가 코드 하나짜리 표를 받도록).
std::vector<int32_t> buildLengths(const std::vector<int64_t>& freq, int32_t limit) {
    int32_t n = static_cast<int32_t>(freq.size());
    std::vector<int32_t> lengths(static_cast<size_t>(n), 0);
    std::vector<int32_t> used;
    for (int32_t i = 0; i < n; i++) {
        if (freq[i] > 0) used.push_back(i);
    }
    if (used.empty()) return lengths;
    if (used.size() == 1) {
        lengths[used[0]] = 1;
        return lengths;
    }

    // Standard Huffman tree over the used symbols (two-queue method on sorted leaves).
    std::sort(used.begin(), used.end(), [&freq](int32_t a, int32_t b) {
        return freq[a] != freq[b] ? freq[a] < freq[b] : a < b;
    });
    int32_t leaves = static_cast<int32_t>(used.size());
    std::vector<int64_t> weight(static_cast<size_t>(2 * leaves), 0);
    std::vector<int32_t> parent(static_cast<size_t>(2 * leaves), -1);
    for (int32_t i = 0; i < leaves; i++) weight[i] = freq[used[i]];
    int32_t leafPos = 0;
    int32_t nodePos = leaves;
    int32_t nodeEnd = leaves;
    auto pick = [&]() -> int32_t {
        if (leafPos < leaves && (nodePos >= nodeEnd || weight[leafPos] <= weight[nodePos])) return leafPos++;
        return nodePos++;
    };
    for (int32_t k = 0; k < leaves - 1; k++) {
        int32_t a = pick();
        int32_t b = pick();
        weight[nodeEnd] = weight[a] + weight[b];
        parent[a] = nodeEnd;
        parent[b] = nodeEnd;
        nodeEnd++;
    }
    // Depth of each leaf.
    std::vector<int32_t> depth(static_cast<size_t>(nodeEnd), 0);
    for (int32_t i = nodeEnd - 2; i >= 0; i--) depth[i] = depth[parent[i]] + 1;

    // Enforce the length limit (same idea as zlib/miniz): clamp, then repair the Kraft sum.
    std::vector<int32_t> blCount(33, 0);
    for (int32_t i = 0; i < leaves; i++) blCount[std::min(depth[i], 32)]++;
    for (int32_t i = limit + 1; i <= 32; i++) {
        blCount[limit] += blCount[i];
        blCount[i] = 0;
    }
    int64_t total = 0;
    for (int32_t i = 1; i <= limit; i++) total += static_cast<int64_t>(blCount[i]) << (limit - i);
    while (total > (1LL << limit)) {
        blCount[limit]--;
        for (int32_t i = limit - 1; i > 0; i--) {
            if (blCount[i] != 0) {
                blCount[i]--;
                blCount[i + 1] += 2;
                break;
            }
        }
        total--;
    }
    // Most frequent symbols get the shortest codes (used[] is ascending by frequency).
    int32_t idx = leaves - 1;
    for (int32_t len = 1; len <= limit; len++) {
        for (int32_t c = 0; c < blCount[len]; c++) {
            lengths[used[idx--]] = len;
        }
    }
    return lengths;
}

/// Canonical codes, bit-reversed for LSB-first output.
// [한글] 코드 길이로 정규 허프만 코드 값을 만든다 (RFC 1951 3.2.2). 쓸 때는 비트 순서를 뒤집어 쓴다.
std::vector<int32_t> buildCodes(const std::vector<int32_t>& lengths) {
    std::vector<int32_t> blCount(16, 0);
    for (int32_t l : lengths) blCount[l]++;
    blCount[0] = 0;
    std::vector<int32_t> next(16, 0);
    int32_t code = 0;
    for (int32_t bits = 1; bits < 16; bits++) {
        code = (code + blCount[bits - 1]) << 1;
        next[bits] = code;
    }
    std::vector<int32_t> codes(lengths.size(), 0);
    for (size_t i = 0; i < lengths.size(); i++) {
        int32_t len = lengths[i];
        if (len == 0) continue;
        int32_t c = next[len]++;
        int32_t rev = 0;
        for (int32_t b = 0; b < len; b++) {
            rev = (rev << 1) | (c & 1);
            c >>= 1;
        }
        codes[i] = rev;
    }
    return codes;
}

// [한글] 입력 전체를 압축한다. level 이 높을수록 해시 체인을 더 길게 따라가 더 긴 일치를 찾는다.
class Compressor {
public:
    Compressor(const std::vector<uint8_t>& in, int32_t level, std::vector<uint8_t>& out)
        : in_(in), out_(out), bits_(out), head_(HASH_SIZE, -1), prev_(WINDOW_SIZE, -1) {
        if (level < 1) level = 1;
        if (level > 9) level = 9;
        maxChain_ = level <= 3 ? 8 << level : (level <= 6 ? 32 << (level - 3) : 256 << (level - 6));
        niceLength_ = level <= 3 ? 16 : (level <= 6 ? 128 : MAX_MATCH);
    }

    // [한글] 입력을 훑으며 위치마다 가장 긴 일치를 찾아 기호(리터럴 또는 길이·거리)를 모으고, BLOCK_SYMBOLS 개마다 블록을 낸다.
    void run() {
        int32_t n = static_cast<int32_t>(in_.size());
        int32_t pos = 0;
        int32_t blockStart = 0;
        while (pos < n) {
            int32_t bestLen = 0;
            int32_t bestDist = 0;
            if (pos + MIN_MATCH <= n) {
                int32_t h = hashAt(pos);
                int32_t cand = head_[h];
                int32_t chain = maxChain_;
                int32_t limit = pos - WINDOW_SIZE;
                int32_t maxLen = std::min(MAX_MATCH, n - pos);
                while (cand >= 0 && cand > limit && chain-- > 0) {
                    if (in_[cand + bestLen] == in_[pos + bestLen] && in_[cand] == in_[pos]) {
                        int32_t len = 0;
                        while (len < maxLen && in_[cand + len] == in_[pos + len]) len++;
                        if (len > bestLen) {
                            bestLen = len;
                            bestDist = pos - cand;
                            if (len >= niceLength_ || len >= maxLen) break;
                        }
                    }
                    cand = prev_[cand & WINDOW_MASK];
                }
            }
            if (bestLen >= MIN_MATCH) {
                symLit_.push_back(257 + lengthCode(bestLen));
                symLen_.push_back(bestLen);
                symDist_.push_back(bestDist);
                for (int32_t k = 0; k < bestLen; k++) insert(pos + k);
                pos += bestLen;
            } else {
                symLit_.push_back(in_[pos] & 0xFF);
                symLen_.push_back(0);
                symDist_.push_back(0);
                insert(pos);
                pos++;
            }
            if (static_cast<int32_t>(symLit_.size()) >= BLOCK_SYMBOLS) {
                emitBlock(blockStart, pos, pos >= n);
                blockStart = pos;
            }
        }
        if (!symLit_.empty() || n == 0) {
            emitBlock(blockStart, pos, true);
        }
        bits_.alignToByte();
    }

private:
    // [한글] p 위치 3바이트의 해시 (같은 3바이트로 시작하는 앞 위치를 찾는 데 씀).
    int32_t hashAt(int32_t p) const {
        int32_t v = ((in_[p] & 0xFF) << 16) | ((in_[p + 1] & 0xFF) << 8) | (in_[p + 2] & 0xFF);
        return static_cast<int32_t>((static_cast<int64_t>(v) * 2654435761LL >> (32 - HASH_BITS)) & (HASH_SIZE - 1));
    }

    // [한글] p 위치를 해시 체인 맨 앞에 넣는다.
    void insert(int32_t p) {
        if (p + MIN_MATCH > static_cast<int32_t>(in_.size())) return;
        int32_t h = hashAt(p);
        prev_[p & WINDOW_MASK] = head_[h];
        head_[h] = p;
    }

    // [한글] 모은 기호로 동적 허프만 블록 하나를 쓴다: 빈도 → 코드 길이 → 코드 길이 자체를 다시 허프만으로(16/17/18 반복 코드) 쓴 뒤 본문.
    // 동적 블록이 저장 블록보다 커지면 저장 블록으로 쓴다.
    void emitBlock(int32_t start, int32_t end, bool last) {
        std::vector<int64_t> litFreq(286, 0);
        std::vector<int64_t> distFreq(30, 0);
        for (size_t i = 0; i < symLit_.size(); i++) {
            litFreq[symLit_[i]]++;
            if (symLen_[i] > 0) distFreq[distCode(symDist_[i])]++;
        }
        litFreq[256] = 1; // end of block
        std::vector<int32_t> litLen = buildLengths(litFreq, 15);
        std::vector<int32_t> distLen = buildLengths(distFreq, 15);
        // A distance tree needs at least one code; give two codes so every decoder accepts it.
        int32_t nonZero = 0;
        for (int32_t l : distLen) if (l > 0) nonZero++;
        if (nonZero == 0) {
            distLen[0] = 1;
            distLen[1] = 1;
        } else if (nonZero == 1) {
            if (distLen[0] == 0) distLen[0] = 1; else distLen[1] = 1;
        }

        int32_t hlit = 286;
        while (hlit > 257 && litLen[hlit - 1] == 0) hlit--;
        int32_t hdist = 30;
        while (hdist > 1 && distLen[hdist - 1] == 0) hdist--;

        // Run-length encode the code lengths (symbols 16, 17, 18).
        std::vector<int32_t> all;
        for (int32_t i = 0; i < hlit; i++) all.push_back(litLen[i]);
        for (int32_t i = 0; i < hdist; i++) all.push_back(distLen[i]);
        std::vector<int32_t> rleSym;
        std::vector<int32_t> rleExtra;
        size_t i = 0;
        while (i < all.size()) {
            int32_t v = all[i];
            size_t run = 1;
            while (i + run < all.size() && all[i + run] == v) run++;
            if (v == 0 && run >= 3) {
                int32_t r = static_cast<int32_t>(std::min<size_t>(run, 138));
                if (r <= 10) {
                    rleSym.push_back(17);
                    rleExtra.push_back(r - 3);
                } else {
                    rleSym.push_back(18);
                    rleExtra.push_back(r - 11);
                }
                i += static_cast<size_t>(r);
            } else if (v != 0 && run >= 4) {
                rleSym.push_back(v);
                rleExtra.push_back(0);
                int32_t r = static_cast<int32_t>(std::min<size_t>(run - 1, 6));
                rleSym.push_back(16);
                rleExtra.push_back(r - 3);
                i += static_cast<size_t>(r) + 1;
            } else {
                rleSym.push_back(v);
                rleExtra.push_back(0);
                i++;
            }
        }
        std::vector<int64_t> clFreq(19, 0);
        for (int32_t s : rleSym) clFreq[s]++;
        std::vector<int32_t> clLen = buildLengths(clFreq, 7);
        int32_t hclen = 19;
        while (hclen > 4 && clLen[CODE_LENGTH_ORDER[hclen - 1]] == 0) hclen--;

        // Cost of the dynamic block in bits versus a stored block.
        int64_t dynBits = 3 + 5 + 5 + 4 + 3LL * hclen;
        for (size_t k = 0; k < rleSym.size(); k++) {
            int32_t s = rleSym[k];
            dynBits += clLen[s] + (s == 16 ? 2 : s == 17 ? 3 : s == 18 ? 7 : 0);
        }
        for (size_t k = 0; k < symLit_.size(); k++) {
            dynBits += litLen[symLit_[k]];
            if (symLen_[k] > 0) {
                dynBits += LENGTH_EXTRA[symLit_[k] - 257];
                int32_t dc = distCode(symDist_[k]);
                dynBits += distLen[dc] + DIST_EXTRA[dc];
            }
        }
        dynBits += litLen[256];
        int64_t storedBits = (static_cast<int64_t>(end - start) + 5 * ((end - start) / 65535 + 1)) * 8 + 8;

        if (storedBits < dynBits) {
            writeStored(start, end, last);
        } else {
            std::vector<int32_t> litCode = buildCodes(litLen);
            std::vector<int32_t> distCodes = buildCodes(distLen);
            std::vector<int32_t> clCode = buildCodes(clLen);
            bits_.write(last ? 1 : 0, 1);
            bits_.write(2, 2);
            bits_.write(hlit - 257, 5);
            bits_.write(hdist - 1, 5);
            bits_.write(hclen - 4, 4);
            for (int32_t k = 0; k < hclen; k++) bits_.write(clLen[CODE_LENGTH_ORDER[k]], 3);
            for (size_t k = 0; k < rleSym.size(); k++) {
                int32_t s = rleSym[k];
                bits_.write(clCode[s], clLen[s]);
                if (s == 16) bits_.write(rleExtra[k], 2);
                else if (s == 17) bits_.write(rleExtra[k], 3);
                else if (s == 18) bits_.write(rleExtra[k], 7);
            }
            for (size_t k = 0; k < symLit_.size(); k++) {
                int32_t s = symLit_[k];
                bits_.write(litCode[s], litLen[s]);
                if (symLen_[k] > 0) {
                    int32_t lc = s - 257;
                    bits_.write(symLen_[k] - LENGTH_BASE[lc], LENGTH_EXTRA[lc]);
                    int32_t dc = distCode(symDist_[k]);
                    bits_.write(distCodes[dc], distLen[dc]);
                    bits_.write(symDist_[k] - DIST_BASE[dc], DIST_EXTRA[dc]);
                }
            }
            bits_.write(litCode[256], litLen[256]);
        }
        symLit_.clear();
        symLen_.clear();
        symDist_.clear();
    }

    // [한글] 압축하지 않은 저장 블록(최대 65535바이트씩)으로 입력 구간을 그대로 쓴다.
    void writeStored(int32_t start, int32_t end, bool last) {
        int32_t pos = start;
        do {
            int32_t len = std::min(65535, end - pos);
            bool final = last && pos + len >= end;
            bits_.write(final ? 1 : 0, 1);
            bits_.write(0, 2);
            bits_.alignToByte();
            out_.push_back(static_cast<uint8_t>(len & 0xFF));
            out_.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
            out_.push_back(static_cast<uint8_t>(~len & 0xFF));
            out_.push_back(static_cast<uint8_t>((~len >> 8) & 0xFF));
            out_.insert(out_.end(), in_.begin() + pos, in_.begin() + pos + len);
            pos += len;
        } while (pos < end);
    }

    const std::vector<uint8_t>& in_;
    std::vector<uint8_t>& out_;
    BitWriter bits_;
    std::vector<int32_t> head_;
    std::vector<int32_t> prev_;
    std::vector<int32_t> symLit_;
    std::vector<int32_t> symLen_;
    std::vector<int32_t> symDist_;
    int32_t maxChain_;
    int32_t niceLength_;
};

} // namespace

// [한글] raw Deflate 로 압축한다 (ZIP·TIFF 용). level 은 압축 정도.
std::vector<uint8_t> Deflate::deflateRaw(const std::vector<uint8_t>& input, int32_t level) {
    std::vector<uint8_t> out;
    out.reserve(input.size() / 2 + 64);
    Compressor c(input, level, out);
    c.run();
    return out;
}

// [한글] zlib 형식(2바이트 머리 + Deflate + 빅엔디언 Adler-32)으로 압축한다 (PNG IDAT, PDF FlateDecode 용).
std::vector<uint8_t> Deflate::deflateZlib(const std::vector<uint8_t>& input, int32_t level) {
    std::vector<uint8_t> out;
    out.push_back(0x78);
    out.push_back(0x9C); // default compression flag; (0x78 << 8 | 0x9C) % 31 == 0
    std::vector<uint8_t> body = deflateRaw(input, level);
    out.insert(out.end(), body.begin(), body.end());
    int64_t a = Checksum::adler32(input, 0, static_cast<int32_t>(input.size()));
    out.push_back(static_cast<uint8_t>((a >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((a >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((a >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(a & 0xFF));
    return out;
}

} // namespace io
} // namespace hwpimg
