// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg;

/** 엔진이 던지는 유일한 예외. {@link #code()}로 종류를 구분합니다. */
public class HwpException extends RuntimeException {
    private static final long serialVersionUID = 1L;

    private final ErrorCode code;

    public HwpException(ErrorCode code, String message) {
        super(message);
        this.code = code;
    }

    public HwpException(ErrorCode code, String message, Throwable cause) {
        super(message, cause);
        this.code = code;
    }

    public ErrorCode code() { return code; }

    /**
     * 어떤 오류든 HwpException으로 바꿉니다. 손상된 문서를 읽다가 생긴 배열 범위 오류 같은 것이
     * 라이브러리 바깥으로 그대로 새어 나가지 않게 합니다.
     */
    public static HwpException of(Throwable t) {
        if (t instanceof HwpException) return (HwpException) t;
        if (t instanceof OutOfMemoryError) return new HwpException(ErrorCode.INTERNAL, "Out of memory", t);
        if (t instanceof StackOverflowError) return new HwpException(ErrorCode.CORRUPT_FILE, "Document nesting too deep", t);
        if (t instanceof IndexOutOfBoundsException || t instanceof NegativeArraySizeException
                || t instanceof ArithmeticException || t instanceof NullPointerException
                || t instanceof ClassCastException) {
            return new HwpException(ErrorCode.CORRUPT_FILE, "Damaged document: " + t, t);
        }
        return new HwpException(ErrorCode.INTERNAL, String.valueOf(t), t);
    }
}
