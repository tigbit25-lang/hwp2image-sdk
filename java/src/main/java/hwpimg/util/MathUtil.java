// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

/** java.lang.Math에 없는 반올림. */
public final class MathUtil {
    private MathUtil() {}

    /** 0.5는 0에서 먼 쪽으로 반올림합니다. */
    public static double round(double v) {
        double t = v < 0 ? Math.ceil(v) : Math.floor(v);
        return Math.abs(v - t) >= 0.5 ? t + Math.signum(v) : t;
    }

    public static long lround(double v) { return (long) round(v); }

    /** 이보다 큰 크기는 어떤 파일에도 없습니다. 8을 곱해도 int를 넘지 않는 값입니다. */
    private static final int HUGE_SIZE = 0x0FFFFFFF;

    /**
     * 파일에 적힌 크기나 위치를 int로 바꿉니다. 손상된 파일의 터무니없는 값은 HUGE_SIZE로 줄여서, 뒤에 나오는
     * 범위 검사에 반드시 걸리게 합니다(그냥 int로 바꾸면 계산 중에 음수가 되어 검사를 지나칠 수 있습니다).
     */
    public static int clampSize(long v) { return v < 0 || v > HUGE_SIZE ? HUGE_SIZE : (int) v; }
}
