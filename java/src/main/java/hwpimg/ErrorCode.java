// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg;

/** 오류 종류. 번호는 C++, C# 판과 같습니다. */
public enum ErrorCode {
    OK(0),
    /** 잘못된 인수. */
    INVALID_ARGUMENT(1),
    /** 파일을 읽거나 쓸 수 없음. */
    IO_ERROR(2),
    /** HWP, HWPX, HWP 3.x 문서가 아님. */
    UNSUPPORTED_FORMAT(3),
    /** 손상된 문서. */
    CORRUPT_FILE(4),
    /** 암호가 걸린 문서(암호를 주지 않음). */
    ENCRYPTED(5),
    /** 지원하지 않는 기능. */
    UNSUPPORTED(6),
    /** 없는 쪽 번호. */
    PAGE_OUT_OF_RANGE(7),
    /** 암호가 틀림. */
    WRONG_PASSWORD(8),
    /** 그 밖의 내부 오류. */
    INTERNAL(99);

    private final int value;

    ErrorCode(int value) { this.value = value; }

    public int value() { return value; }

    public static ErrorCode fromValue(int value) {
        for (ErrorCode v : values()) {
            if (v.value == value) return v;
        }
        return INTERNAL;
    }
}
