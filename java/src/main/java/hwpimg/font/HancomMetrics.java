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
    // 폭 표(HancomMetricsData)에서의 번호
    private static final int HAANSOFT_BATANG = 6;
    private static final int HANCOM_GOTHIC = 33;
    // [한글] KoPub 글꼴은 한컴 2024에 들어 있지 않아, 그 글꼴로 쓴 글을 한컴이 한컴바탕으로 놓는다.
    // KoPub faces do not come with Hancom 2024, which sets their text in Haansoft Batang.
    private static final int FIRST_KOPUB = 35;
    private static final int LAST_KOPUB = 43;
    private static final int HCI_POPPY = 7;  // HancomFaceWidthsData 의 표 번호
    private static final int HCI_HOLLYHOCK = 8;

    // [한글] 폭 표마다 옛 한컴 글꼴인지. 글자 하나의 폭을 구할 때마다 보므로 이름 비교는 한 번만 해 둔다.
    // Whether each width table belongs to an old Hancom face: asked for every character, so the names are
    // compared once.
    private static class OldFonts {
        public boolean[] flags = new boolean[HancomMetricsData.FONT_COUNT];
        public int first = -1; // the table the old faces share

        public OldFonts() {
            for (int i = 0; i < HancomMetricsData.FONT_COUNT; ++i) {
                flags[i] = HancomMetricsData.FONT_NAMES[i].equals("HFT");
                if (flags[i] && first < 0) first = i;
            }
        }
    }

    private static final OldFonts OLD_FONTS = new OldFonts();

    private static String compact(String s) {
        StringBuilder out = new StringBuilder();
        for (int k = 0; k < s.length(); k++) {
            char c = s.charAt(k);
            if (c == ' ') continue;
            out.append(c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c);
        }
        return out.toString();
    }

    // [한글] 글꼴 이름(별칭 포함)으로 폭 표 번호. 굵게 표가 따로 있으면 그것을. 그 밖의 한글 글꼴은 공통 한글 표, 모르면 -1.
    // [한글] 굵은 글자도 보통 굵기의 폭으로 놓는다 (한컴 2024 PDF: 맑은 고딕, Times New Roman, Arial 의 굵은 글자 간격이 보통
    // 굵기 폭과 같다). 그래서 굵게 표는 쓰지 않는다. 옛 한컴 글꼴의 굵은 글자는 boldExtra 만큼 넓다.
    // Bold text is set with the regular widths, as in Hancom 2024 output; the old faces add boldExtra.
    public static int find(String face) {
        if (face.isEmpty()) return -1;
        String key = compact(face);
        // [한글] 한컴산뜻돋움의 글자 폭은 한컴 고딕과 같다. / Hancom Santteut Dotum shares Hancom Gothic's widths.
        if (key.equals("\uD55C\uCEF4\uC0B0\uB73B\uB3CB\uC6C0")) return HANCOM_GOTHIC;
        for (int i = 0; i < HancomMetricsData.ALIAS_COUNT; ++i) {
            if (!compact(HancomMetricsData.ALIAS_FACES[i]).equals(key)) continue;
            int font = HancomMetricsData.ALIAS_REGULAR[i];
            if (oldHancomFont(font) || font == HAANSOFT_BATANG) {
                for (int f = 0; f < HancomFaceWidthsData.FACE_COUNT; ++f) {
                    if (compact(HancomFaceWidthsData.FACES[f]).equals(key)) return HancomMetricsData.FONT_COUNT + HancomFaceWidthsData.FACE_TABLE[f];
                }
            }
            return font >= FIRST_KOPUB && font <= LAST_KOPUB ? HAANSOFT_BATANG : font;
        }
        boolean korean = false;
        for (int k = 0; k < face.length(); k++) {
            char c = face.charAt(k);
            korean = korean || (c >= 0xAC00 && c <= 0xD7A3);
        }
        if (korean) {
            for (int f = 0; f < HancomFaceWidthsData.FACE_COUNT; ++f) {
                if (compact(HancomFaceWidthsData.FACES[f]).equals(key)) return HancomMetricsData.FONT_COUNT + HancomFaceWidthsData.FACE_TABLE[f];
            }
            // [한글] 폭 표에 없는 한글 글꼴은 한컴 2024가 한컴바탕으로 놓는다 (나눔고딕, 윤고딕, 전주 완판본 등에서 확인).
            // Hancom 2024 sets Korean faces it does not have in Haansoft Batang.
            return HAANSOFT_BATANG;
        }
        return -1;
    }

    // [한글] 문서의 글꼴 종류까지 보고 폭 표를 고른다. 한컴 전용 글꼴(HFT)의 이름이 트루타입으로 적혀 있으면 그런 트루타입
    // 글꼴은 없으므로 한컴 2024는 문서가 적어 둔 대체 글꼴로, 없으면 한컴바탕으로 놓는다. 표에 이름이 없는 HFT 글꼴은
    // 옛 한컴 글꼴의 공통 표를 쓴다 (한컴 2024 PDF의 글꼴 이름과 글자 간격으로 확인).
    // An old Hancom face recorded as TrueType does not exist as such: Hancom 2024 uses the substitute the
    // document names, else Haansoft Batang. An HFT face without a table uses the shared one of the old faces.
    public static int find(String face, int type, String substitute) {
        final int font = find(face);
        if (type == 1 && oldHancomFont(font)) {
            // 휴먼옛체, 가는안상수체처럼 트루타입도 있는 글꼴은 그대로 둔다.
            final boolean hftOnly = face.startsWith("HCI ") || face.startsWith("\uD55C\uC591") ||
                                 face.startsWith("\uC2E0\uBA85 ") || face.equals("\uBA85\uC870") || face.equals("\uACE0\uB515");
            if (!hftOnly) return font;
            // [한글] 대체 글꼴로 옛 한컴 글꼴이 적혀 있으면 그 HFT 글꼴로 놓는다 (한양신명조의 대체가 한양신명조인 문서).
            // A substitute that is itself an old face means the HFT one.
            final int other = find(substitute);
            return other >= 0 ? other : HAANSOFT_BATANG;
        }
        if (type == 2 && font == HAANSOFT_BATANG) {
            if (OLD_FONTS.first >= 0) return OLD_FONTS.first;
        }
        return font;
    }

    // [한글] 이름 그대로의 폭 표가 있는 글꼴인지 (한컴바탕으로 대신하는 글꼴과 옛 한컴 글꼴은 아님).
    // True for a face with a width table of its own, not one set in a stand-in.
    public static boolean ownWidths(String face, int font) {
        if (font < 0 || font >= HancomMetricsData.FONT_COUNT || oldHancomFont(font)) return false;
        return font != HAANSOFT_BATANG || compact(face).equals("\uD55C\uCEF4\uBC14\uD0D5");
    }

    // [한글] 폭 표에서 두 글꼴이 같은 묶음인지에 따라, 글꼴에 없는 글자를 한컴이 빌려 오는 글꼴.
    // 함초롬·맑은 고딕·한컴 고딕은 함초롬돋움, 굴림과 한컴돋움은 한컴돋움, 그 밖은 한컴바탕 (PDF에 든 글꼴 이름으로 확인).
    // The font Hancom borrows a character from when the face lacks it.
    private static int lenderOf(int font) {
        if (font <= 5 || font == 33 || font == 34) return 2;
        if (font == 7 || font == 10) return 7;
        return 6;
    }

    private static int lookup(int[] codePoints, int[] widths, int lo, int hi, int codePoint) {
        --hi;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            if (codePoints[mid] == codePoint) return widths[mid];
            if (codePoints[mid] < codePoint) lo = mid + 1; else hi = mid - 1;
        }
        return -1;
    }

    // [한글] 전각 칸을 차지하는 글자인지 (기호, 도형, 원문자, 괄호, 한자, 전각 영문).
    // Characters that take a full-width cell.
    private static boolean isIdeograph(int c) {
        return (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x3FFFF);
    }
    private static boolean isFullWidthSymbol(int c) {
        return (c >= 0x2150 && c <= 0x218F) || (c >= 0x2190 && c <= 0x22FF && c != 0x2212 && c != 0x221A) || (c >= 0x2460 && c <= 0x27BF && c != 0x2758) ||
               (c >= 0x3001 && c <= 0x303D) || (c >= 0x3041 && c <= 0x30FF) || (c >= 0x3200 && c <= 0x33FF) ||
               (c >= 0xFF01 && c <= 0xFF60) || (c >= 0xFFE0 && c <= 0xFFE6);
    }

    public static int boldExtra(int font, int codePoint) {
        // [한글] 옛 한컴 글꼴의 굵은 글자는 한 글자에 0.05 em 씩 넓다 (빈칸과 아래아점은 그대로). HCI 영문 글꼴은
        // 굵은 글꼴이 따로 있어 가운뎃점만 넓어진다. 한컴 PDF에서 잰 값.
        // Bold text in the old faces is 0.05 em wider per character, except spaces and araea; in the HCI faces
        // only the middle dot is.
        if (font >= 0 && codePoint == 0xB7 && oldHancomFont(font)) return 50;
        // [한글] HCI Poppy 와 HCI Hollyhock 의 굵은 글꼴에서 폭이 따로인 글자 (한컴 PDF에서 잼).
        // Characters whose width differs in the bold fonts of HCI Poppy and HCI Hollyhock.
        if (font == HancomMetricsData.FONT_COUNT + HCI_POPPY || font == HancomMetricsData.FONT_COUNT + HCI_HOLLYHOCK) {
            final int table = font == HancomMetricsData.FONT_COUNT + HCI_POPPY ? HancomFaceWidthsData.BOLD_HCI_POPPY
                    : HancomFaceWidthsData.BOLD_HCI_HOLLYHOCK;
            final int w = lookup(HancomFaceWidthsData.CODE_POINTS, HancomFaceWidthsData.WIDTHS, HancomFaceWidthsData.OFFSETS[table],
                    HancomFaceWidthsData.OFFSETS[table + 1], codePoint);
            return w >= 0 ? w - width(font, codePoint) : 0;
        }
        if (font != HancomMetricsData.FONT_COUNT + HCI_POPPY && font != HancomMetricsData.FONT_COUNT + HCI_HOLLYHOCK && oldHancomFont(font) && codePoint > 0x20 && codePoint != 0xA0 &&
            codePoint != 0x318D) {
            return 50;
        }
        return 0;
    }

    // [한글] 옛 한컴 HFT 글꼴의 폭 표인지 (공백 폭을 한글 쪽으로 잡는 글꼴).
    public static boolean oldHancomFont(int font) {
        return font >= HancomMetricsData.FONT_COUNT ||
               (font >= 0 && OLD_FONTS.flags[font]);
    }

    // [한글] 글자 폭 (1000 단위). 표에 없으면 -1 (그때는 내장 글꼴 폭을 씀).
    public static int width(int font, int codePoint) {
        // [한글] 한컴 사용자 영역의 반각 겹낫표(『 』)는 글꼴과 관계없이 반 칸이다.
        // Hancom's private-use half-width white corner brackets take half an em.
        if (codePoint == 0xF0854 || codePoint == 0xF0855) return 500;
        // [한글] 한컴 사용자 영역의 따옴표: 홑따옴표는 한 칸, 겹따옴표는 반 칸.
        // Hancom's private-use quotation marks: single ones a full em, double ones half an em.
        if (codePoint == 0xF0850 || codePoint == 0xF0851) return 1000;
        if (codePoint == 0xF0852 || codePoint == 0xF0853) return 500;
        // [한글] 글 안에 넣은 Wingdings 작은 점과 작은 네모는 0.458 em, 확인 표시는 0.891 em.
        // Wingdings bullets typed into the text: small dot and small square 0.458 em, ticked box 0.891 em.
        if (codePoint == 0xF09F || codePoint == 0xF0A7) return 458;
        if (codePoint == 0xF0FE) return 891;
        if (font < 0) return -1;
        final boolean old = oldHancomFont(font);
        // [한글] 글꼴마다 따로 잰 폭이 먼저다. / Widths measured for this very face come first.
        int table = font >= HancomMetricsData.FONT_COUNT ? font - HancomMetricsData.FONT_COUNT : -1;
        for (int t = HancomFaceWidthsData.FIRST_FONT_TABLE; table < 0 && t < HancomFaceWidthsData.TABLE_COUNT; ++t) {
            if (HancomFaceWidthsData.TABLE_FONT[t - HancomFaceWidthsData.FIRST_FONT_TABLE] == font) table = t;
        }
        if (table >= 0) {
            int w = lookup(HancomFaceWidthsData.CODE_POINTS, HancomFaceWidthsData.WIDTHS, HancomFaceWidthsData.OFFSETS[table],
                               HancomFaceWidthsData.OFFSETS[table + 1], codePoint);
            // [한글] 표의 U+AC00 칸은 그 글꼴의 한글 모두의 폭이다. / The U+AC00 entry holds for all Hangul.
            if (w < 0 && codePoint > 0xAC00 && codePoint <= 0xD7A3) {
                w = lookup(HancomFaceWidthsData.CODE_POINTS, HancomFaceWidthsData.WIDTHS, HancomFaceWidthsData.OFFSETS[table],
                           HancomFaceWidthsData.OFFSETS[table + 1], 0xAC00);
            }
            if (w >= 0) return w;
        }
        if (font >= HancomMetricsData.FONT_COUNT) font = OLD_FONTS.first;
        // [한글] 옛 한컴 글꼴의 가운뎃점은 0.385 em, 다른 기호는 전각 한 칸, 반각 기호와 하이픈점(U+2027)은 반 칸.
        // Old faces: middle dot 0.385 em, other symbols a full cell, half-width ones half a cell.
        if (old && codePoint == 0xB7) return 385;
        if (old && codePoint == 0x2027) return 500;
        if (old && codePoint >= 0xFF61 && codePoint <= 0xFF65) return 500;
        if (old && (codePoint == 0x2022 || codePoint == 0x2023 || codePoint == 0x2024 || codePoint == 0x2032 || codePoint == 0x2033 || codePoint == 0x2026 || codePoint == 0x203B || (codePoint >= 0x2150 && codePoint < 0xE000) ||
                    (codePoint >= 0xF900 && codePoint < 0xFF61) || (codePoint >= 0xFFE0 && codePoint <= 0xFFEE))) {
            return 1000;
        }
        // [한글] 곱하기·나누기 표(× ÷)는 옛 한컴 글꼴에서 0.62 em 이다 (한컴 2024 PDF에서 잼). 휴먼명조는 PDF에 든 글꼴의 폭대로 한 칸.
        // Multiplication and division signs are 0.62 em wide in the old faces; HumanMyeongjo has full-width ones.
        if ((codePoint == 0xD7 || codePoint == 0xF7) && old) return 620;
        int w = lookup(HancomMetricsData.CODE_POINTS, HancomMetricsData.WIDTHS, HancomMetricsData.OFFSETS[font],
                           HancomMetricsData.OFFSETS[font + 1], codePoint);
        if (w >= 0) return w;
        final int hangul = HancomMetricsData.HANGUL_WIDTH[font];
        if (((codePoint >= 0xAC00 && codePoint <= 0xD7A3) || (codePoint >= 0x3131 && codePoint <= 0x318E)) && hangul > 0) return hangul;
        // [한글] 글꼴에 없는 글자는 한컴이 빌려 오는 글꼴의 폭. 거기도 없으면 한자는 한 칸, 전각 기호는 그 글꼴의 한글 폭.
        // A character the face lacks takes the width of the font it is borrowed from.
        final int lender = lenderOf(font);
        if (codePoint >= 0x2010 && lender != font) {
            w = lookup(HancomMetricsData.CODE_POINTS, HancomMetricsData.WIDTHS, HancomMetricsData.OFFSETS[lender],
                       HancomMetricsData.OFFSETS[lender + 1], codePoint);
            if (w >= 0) return w;
        }
        // [한글] 영문 글꼴로 적힌 한글은 빌려 오는 글꼴의 한글 폭이다 (Times New Roman 의 한글은 한컴바탕 1 em).
        // Hangul set in a Latin face takes the lender's Hangul width.
        if (codePoint >= 0xAC00 && codePoint <= 0xD7A3) return HancomMetricsData.HANGUL_WIDTH[lender];
        if (codePoint == 0x2010 && lender == 2) return 235;
        if (codePoint == 0x2218 && lender != 2) return 500;
        if (isIdeograph(codePoint)) return 1000;
        if (isFullWidthSymbol(codePoint)) return hangul > 0 && hangul < 950 ? hangul : HancomMetricsData.HANGUL_WIDTH[lender];
        return -1;
    }

    private HancomMetrics() {}
}
