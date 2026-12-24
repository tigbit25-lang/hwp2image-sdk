// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/hwp/Record.h"

#include "hwpimg/io/ByteReader.h"

namespace hwpimg {
namespace hwp {

// [한글] HWP 5.0 스트림(DocInfo, BodyText/SectionN)을 레코드 트리로 읽는다.
// 레코드 머리 4바이트: 태그 10비트, 레벨 10비트, 크기 12비트(0xFFF 이면 다음 4바이트가 실제 크기).
// 레벨이 앞 레코드보다 크면 그 자식으로, 같거나 작으면 해당 레벨의 부모 아래 형제로 붙인다.
// 결과: 최상위 레코드 목록. 잘린 레코드를 만나면 거기서 멈추고 앞까지 읽은 것을 돌려준다 (깨진 문서도 열기 위함).
std::vector<std::shared_ptr<Record>> Record::readTree(const std::vector<uint8_t>& stream) {
    io::ByteReader r(stream);
    std::vector<std::shared_ptr<Record>> roots;
    // stack[i] = last record seen at level i
    std::vector<std::shared_ptr<Record>> stack;

    while (r.remaining() >= 4) {
        int64_t header = r.readU32();
        auto rec = std::make_shared<Record>();
        rec->tag = static_cast<int32_t>(header & 0x3FF);
        rec->level = static_cast<int32_t>((header >> 10) & 0x3FF);
        int64_t size = (header >> 20) & 0xFFF;
        if (size == 0xFFF) {
            if (r.remaining() < 4) break;
            size = r.readU32();
        }
        if (size > r.remaining()) {
            break; // truncated stream: keep the records read so far
        }
        rec->size = static_cast<int32_t>(size);
        rec->offset = r.position();
        r.skip(rec->size);

        // Clamp levels that jump by more than one (seen in damaged files).
        int32_t level = rec->level;
        if (level > static_cast<int32_t>(stack.size())) {
            level = static_cast<int32_t>(stack.size());
        }
        if (level == 0) {
            roots.push_back(rec);
        } else {
            stack[level - 1]->children.push_back(rec);
        }
        stack.resize(static_cast<size_t>(level));
        stack.push_back(rec);
    }
    return roots;
}

} // namespace hwp
} // namespace hwpimg
