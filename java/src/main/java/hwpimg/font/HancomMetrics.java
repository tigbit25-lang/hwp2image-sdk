// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

/**
 * [한글] 한컴오피스가 쓰는 글자 너비 표 (줄 나눔을 한컴과 맞추기 위해).
 *
 * Advance widths of the fonts Hancom Office lays documents out with. The
 * embedded fallback fonts are narrower than these, so lines broken with them
 * hold more text than Hancom's and page counts drift. Widths come from the
 * generated table in HancomMetricsData.h.
 */
public final class HancomMetrics {
    private static String compact(String s) {
        StringBuilder out = new StringBuilder();
        for (int k = 0; k < s.length(); k++) {
            char c = s.charAt(k);
            if (c == ' ') continue;
            out.append(c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c);
        }
        return out.toString();
    }

    // Font index for an HWP face name, or -1 when the face is not known.
    public static int find(String face, boolean bold) {
        if (face.isEmpty()) return -1;
        String key = compact(face);
        for (int i = 0; i < HancomMetricsData.ALIAS_COUNT; ++i) {
            if (!compact(HancomMetricsData.ALIAS_FACES[i]).equals(key)) continue;
            if (bold && HancomMetricsData.ALIAS_BOLD[i] >= 0) return HancomMetricsData.ALIAS_BOLD[i];
            return HancomMetricsData.ALIAS_REGULAR[i];
        }
        // Other Korean faces: Hancom gives their spaces half an em.
        boolean korean = false;
        for (int k = 0; k < face.length(); k++) {
            char c = face.charAt(k);
            korean = korean || (c >= 0xAC00 && c <= 0xD7A3);
        }
        if (korean) {
            for (int i = 0; i < HancomMetricsData.ALIAS_COUNT; ++i) {
                if (HancomMetricsData.ALIAS_FACES[i].equals("#KR")) return HancomMetricsData.ALIAS_REGULAR[i];
            }
        }
        return -1;
    }

    // True for the shared entry of Hancom's old HFT faces (한양신명조, 신명 계열 등).
    public static boolean oldHancomFont(int font) {
        return font >= 0 && font < HancomMetricsData.FONT_COUNT && HancomMetricsData.FONT_NAMES[font].equals("HFT");
    }

    private static final int HUMAN_MYEONGJO = 17; // 폭 표(HancomMetricsData)에서 휴먼명조의 번호

    // Advance of the code point in 1/1000 em, or -1 when the table has none.
    public static int width(int font, int codePoint) {
        // [한글] 한컴 사용자 영역의 반각 겹낫표(『 』)는 글꼴과 관계없이 반 칸이다.
        // Hancom's private-use half-width white corner brackets take half an em.
        if (codePoint == 0xF0854 || codePoint == 0xF0855) return 500;
        if (font < 0 || font >= HancomMetricsData.FONT_COUNT) return -1;
        // [한글] 옛 한컴 HFT 글꼴의 가운뎃점(U+00B7)은 한컴 2024 PDF에서 0.45 em 이다.
        if (codePoint == 0xB7 && oldHancomFont(font)) return 450;
        // [한글] 곱하기·나누기 표(× ÷)는 옛 한컴 글꼴과 휴먼명조 글에서 0.62 em 이다 (한컴 2024 PDF에서 잼).
        // Multiplication and division signs are 0.62 em wide in the old faces and HumanMyeongjo.
        if ((codePoint == 0xD7 || codePoint == 0xF7) && (oldHancomFont(font) || font == HUMAN_MYEONGJO)) return 620;
        int lo = HancomMetricsData.OFFSETS[font];
        int hi = HancomMetricsData.OFFSETS[font + 1] - 1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            int c = HancomMetricsData.CODE_POINTS[mid];
            if (c == codePoint) return HancomMetricsData.WIDTHS[mid];
            if (c < codePoint) {
                lo = mid + 1;
            } else {
                hi = mid - 1;
            }
        }
        if (codePoint >= 0xAC00 && codePoint <= 0xD7A3 && HancomMetricsData.HANGUL_WIDTH[font] > 0) {
            return HancomMetricsData.HANGUL_WIDTH[font];
        }
        return -1;
    }

    private HancomMetrics() {}
}
