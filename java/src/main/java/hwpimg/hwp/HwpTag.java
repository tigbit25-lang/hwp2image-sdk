// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.hwp;

/** HWP 5.0 record tag ids (HWPTAG_BEGIN = 0x10). */
public final class HwpTag {
    public static final int DOCUMENT_PROPERTIES = 0x10;
    public static final int ID_MAPPINGS = 0x11;
    public static final int BIN_DATA = 0x12;
    public static final int FACE_NAME = 0x13;
    public static final int BORDER_FILL = 0x14;
    public static final int CHAR_SHAPE = 0x15;
    public static final int TAB_DEF = 0x16;
    public static final int NUMBERING = 0x17;
    public static final int BULLET = 0x18;
    public static final int PARA_SHAPE = 0x19;
    public static final int STYLE = 0x1A;
    public static final int TRACK_CHANGE = 0x60; // 변경 추적 하나 (종류, 날짜, 감춤)
    public static final int PARA_HEADER = 0x42;
    public static final int PARA_TEXT = 0x43;
    public static final int PARA_CHAR_SHAPE = 0x44;
    public static final int PARA_LINE_SEG = 0x45;
    public static final int PARA_RANGE_TAG = 0x46;
    public static final int CTRL_HEADER = 0x47;
    public static final int LIST_HEADER = 0x48;
    public static final int FORM_OBJECT = 0x5B; // 양식 개체 속성
    public static final int PAGE_DEF = 0x49;
    public static final int FOOTNOTE_SHAPE = 0x4A;
    public static final int PAGE_BORDER_FILL = 0x4B;
    public static final int SHAPE_COMPONENT = 0x4C;
    public static final int TABLE = 0x4D;
    public static final int SHAPE_COMPONENT_LINE = 0x4E;
    public static final int SHAPE_COMPONENT_RECTANGLE = 0x4F;
    public static final int SHAPE_COMPONENT_ELLIPSE = 0x50;
    public static final int SHAPE_COMPONENT_ARC = 0x51;
    public static final int SHAPE_COMPONENT_POLYGON = 0x52;
    public static final int SHAPE_COMPONENT_CURVE = 0x53;
    public static final int SHAPE_COMPONENT_OLE = 0x54;
    public static final int SHAPE_COMPONENT_PICTURE = 0x55;
    public static final int SHAPE_COMPONENT_CONTAINER = 0x56;
    public static final int CTRL_DATA = 0x57;
    public static final int EQEDIT = 0x58;
    public static final int VIDEO_DATA = 0x62; // 동영상 개체

    private HwpTag() {}
}
