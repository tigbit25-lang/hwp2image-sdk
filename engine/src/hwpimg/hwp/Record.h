// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.hwp.Record, hwpimg.hwp.HwpTag
//
// [한글] HWP 5.0 레코드 (태그, 레벨, 크기) 트리.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace hwp {

/// HWP 5.0 record tag ids (HWPTAG_BEGIN = 0x10).
struct HwpTag {
    static const int32_t DOCUMENT_PROPERTIES = 0x10;
    static const int32_t ID_MAPPINGS = 0x11;
    static const int32_t BIN_DATA = 0x12;
    static const int32_t FACE_NAME = 0x13;
    static const int32_t BORDER_FILL = 0x14;
    static const int32_t CHAR_SHAPE = 0x15;
    static const int32_t TAB_DEF = 0x16;
    static const int32_t NUMBERING = 0x17;
    static const int32_t BULLET = 0x18;
    static const int32_t PARA_SHAPE = 0x19;
    static const int32_t STYLE = 0x1A;
    static const int32_t TRACK_CHANGE = 0x60;  // 변경 추적 하나 (종류, 날짜, 감춤)

    static const int32_t PARA_HEADER = 0x42;
    static const int32_t PARA_TEXT = 0x43;
    static const int32_t PARA_CHAR_SHAPE = 0x44;
    static const int32_t PARA_LINE_SEG = 0x45;
    static const int32_t PARA_RANGE_TAG = 0x46;
    static const int32_t CTRL_HEADER = 0x47;
    static const int32_t LIST_HEADER = 0x48;
    static const int32_t FORM_OBJECT = 0x5B;  // 양식 개체 속성
    static const int32_t PAGE_DEF = 0x49;
    static const int32_t FOOTNOTE_SHAPE = 0x4A;
    static const int32_t PAGE_BORDER_FILL = 0x4B;
    static const int32_t SHAPE_COMPONENT = 0x4C;
    static const int32_t TABLE = 0x4D;
    static const int32_t SHAPE_COMPONENT_LINE = 0x4E;
    static const int32_t SHAPE_COMPONENT_RECTANGLE = 0x4F;
    static const int32_t SHAPE_COMPONENT_ELLIPSE = 0x50;
    static const int32_t SHAPE_COMPONENT_ARC = 0x51;
    static const int32_t SHAPE_COMPONENT_POLYGON = 0x52;
    static const int32_t SHAPE_COMPONENT_CURVE = 0x53;
    static const int32_t SHAPE_COMPONENT_OLE = 0x54;
    static const int32_t SHAPE_COMPONENT_PICTURE = 0x55;
    static const int32_t SHAPE_COMPONENT_CONTAINER = 0x56;
    static const int32_t CTRL_DATA = 0x57;
    static const int32_t EQEDIT = 0x58;
    static const int32_t VIDEO_DATA = 0x62;  // 동영상 개체
};

/// One record of a DocInfo/BodyText stream. `children` holds the records whose
/// level is exactly one deeper and that follow this record.
struct Record {
    int32_t tag = 0;
    int32_t level = 0;
    int32_t offset = 0;  // payload offset in the stream buffer
    int32_t size = 0;    // payload size
    std::vector<std::shared_ptr<Record>> children;

    /// Splits a decompressed stream into a list of top-level records with nested children.
    static std::vector<std::shared_ptr<Record>> readTree(const std::vector<uint8_t>& stream);
};

} // namespace hwp
} // namespace hwpimg
