// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

/**
 * Symbols of the equation palette that the bundled fonts do not have, as strokes.
 */
public final class EqShapes {
    // [한글] 갖고 있는 글꼴에 없는 수식 기호의 획. 모양은 한컴 수식 규격(1.3)의 기호표를 따른다.
    private static final EqShape[] SHAPES = {new EqShape(0x2217, 50, "m 25 13 l 25 53 m 8 23 l 42 43 m 8 43 l 42 23"),
            new EqShape(0x2218, 40, "o 20 33 10 10"), new EqShape(0x223C, 66, "m 8 28 q 18 46 33 33 q 48 20 58 38"),
            new EqShape(0x22F1, 90, "d 15 60 4 d 45 33 4 d 75 6 4"),
            new EqShape(0x2221, 74, "m 64 0 l 8 0 l 60 58 m 40 0 q 40 20 28 24"),
            new EqShape(0x22BE, 74, "m 10 64 l 10 0 l 66 0 m 10 36 q 44 34 46 0"),
            new EqShape(0x2302, 74, "m 12 0 l 12 36 l 37 62 l 62 36 l 62 0 l 12 0"),
            new EqShape(0x232C, 80, "m 40 72 l 9 54 l 9 14 l 40 -4 l 71 14 l 71 54 l 40 72 o 40 34 18 20"),
            new EqShape(0x2293, 66, "m 12 2 l 12 62 l 54 62 l 54 2"),
            new EqShape(0x2294, 66, "m 12 64 l 12 4 l 54 4 l 54 64"),
            new EqShape(0x228E, 66,
            "m 10 64 l 10 26 q 10 2 33 2 q 56 2 56 26 l 56 64 m 33 18 l 33 50 m 19 34 l 47 34"),
            new EqShape(0x2214, 66, "m 33 3 l 33 55 m 7 29 l 59 29 d 33 68 4"),
            new EqShape(0x22D8, 96, "m 40 66 l 8 33 l 40 0 m 62 66 l 30 33 l 62 0 m 84 66 l 52 33 l 84 0"),
            new EqShape(0x22D9, 96, "m 12 66 l 44 33 l 12 0 m 34 66 l 66 33 l 34 0 m 56 66 l 88 33 l 56 0"),
            new EqShape(0x224D, 70, "m 10 62 q 35 30 60 62 m 10 4 q 35 36 60 4"),
            new EqShape(0x224E, 74,
            "m 8 40 l 22 40 q 24 58 37 58 q 50 58 52 40 l 66 40 m 8 26 l 22 26 q 24 8 37 8 q 50 8 52 26 l 66 26"),
            new EqShape(0x228F, 70, "m 60 60 l 12 60 l 12 6 l 60 6"),
            new EqShape(0x2290, 70, "m 10 60 l 58 60 l 58 6 l 10 6"),
            new EqShape(0x2291, 70, "m 60 66 l 12 66 l 12 18 l 60 18 m 12 2 l 60 2"),
            new EqShape(0x2292, 70, "m 10 66 l 58 66 l 58 18 l 10 18 m 10 2 l 58 2"),
            new EqShape(0x22A2, 66, "m 12 66 l 12 0 m 12 33 l 56 33"),
            new EqShape(0x22A8, 66, "m 12 66 l 12 0 m 12 42 l 56 42 m 12 24 l 56 24"),
            new EqShape(0x22C4, 44, "m 22 48 l 8 33 l 22 18 l 36 33 l 22 48"),
            new EqShape(0x21A6, 96, "m 8 45 l 8 21 m 8 33 l 88 33 m 76 44 l 88 33 l 76 22"),
            new EqShape(0x21A9, 96, "m 20 40 l 8 29 l 20 18 m 8 29 l 78 29 q 90 29 90 41 q 90 53 76 53"),
            new EqShape(0x21AA, 96, "m 76 40 l 88 29 l 76 18 m 88 29 l 18 29 q 6 29 6 41 q 6 53 20 53"),
            new EqShape(0x21D5, 50, "m 18 6 l 18 60 m 32 6 l 32 60 m 8 52 l 25 72 l 42 52 m 8 14 l 25 -6 l 42 14"),
            new EqShape(0x2308, 40, "m 32 76 l 14 76 l 14 -12"), new EqShape(0x2309, 40, "m 8 76 l 26 76 l 26 -12"),
            new EqShape(0x230A, 40, "m 14 76 l 14 -12 l 32 -12"), new EqShape(0x230B, 40, "m 26 76 l 26 -12 l 8 -12"),
            new EqShape(0x2210, 86, "m 6 0 l 80 0 m 6 72 l 30 72 m 56 72 l 80 72 m 18 0 l 18 72 m 68 0 l 68 72")};

    // [한글] 모양이 비슷한 글자로 바꿔 그리는 기호.
    private static final Similar[] SIMILAR = {new Similar(0x03D1, 0x03B8), new Similar(0x03D6, 0x03C0),
            new Similar(0x03F1, 0x03C1), new Similar(0x03D2, 0x03A5), new Similar(0x03D5, 0x03C6),
            new Similar(0x03F5, 0x03B5), new Similar(0x2118, 'p'), new Similar(0x2111, 'I'), new Similar(0x2112, 'L'),
            new Similar(0x2031, 0x2030), new Similar(0x2126, 0x03A9), new Similar(0x0131, 'i'),
            new Similar(0x0237, 'j'), new Similar(0x22C3, 0x222A), new Similar(0x22C2, 0x2229),
            new Similar(0x2A06, 0x2294), new Similar(0x2A05, 0x2293), new Similar(0x2A04, 0x228E),
            new Similar(0x22C0, 0x2227), new Similar(0x22C1, 0x2228), new Similar(0x2A01, 0x2295),
            new Similar(0x2A02, 0x2297), new Similar(0x2A00, 0x2299), new Similar(0x222F, 0x222C),
            new Similar(0x2230, 0x222D), new Similar(0x2016, 0x2225)};

    private static class Similar {
        public int from;
        public int to;

        public Similar() {}

        public Similar(int from, int to) {
            this.from = from;
            this.to = to;
        }
    }

    /** The strokes of a symbol, null when there are none. */
    // [한글] 기호의 획을 찾는다 (없으면 null).
    public static EqShape find(int codePoint) {
        for (EqShape s : SHAPES) {
            if (s.codePoint == codePoint) return s;
        }
        return null;
    }

    /** A similar character to use when the font lacks this one, 0 when there is none. */
    // [한글] 글꼴에 없을 때 대신 쓸 비슷한 글자 (없으면 0).
    public static int similar(int codePoint) {
        for (Similar s : SIMILAR) {
            if (s.from == codePoint) return s.to;
        }
        return 0;
    }

    private EqShapes() {}
}
