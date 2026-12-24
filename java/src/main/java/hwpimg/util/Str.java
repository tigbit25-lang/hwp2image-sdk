// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

/** 문자열 도우미. */
public final class Str {
    private static final char[] HEX = "0123456789ABCDEF".toCharArray();

    private Str() {}

    /** {@code from}부터 최대 {@code count}글자. */
    public static String substr(String s, int from, int count) {
        int end = count < 0 || count > s.length() - from ? s.length() : from + count;
        return s.substring(from, end);
    }

    /** {@code s[from, from + count)}와 {@code t}의 앞뒤 비교. 같으면 0. */
    public static int compare(String s, int from, int count, String t) {
        return from > s.length() ? -1 : substr(s, from, count).compareTo(t);
    }

    /** 내용을 {@code s}로 바꿉니다. */
    public static void set(StringBuilder b, String s) {
        b.setLength(0);
        b.append(s);
    }

    public static int firstNotOf(String s, char c) {
        for (int i = 0; i < s.length(); i++) {
            if (s.charAt(i) != c) return i;
        }
        return -1;
    }

    public static int lastNotOf(String s, char c) {
        for (int i = s.length() - 1; i >= 0; i--) {
            if (s.charAt(i) != c) return i;
        }
        return -1;
    }

    public static String repeat(char c, int count) {
        StringBuilder b = new StringBuilder(count);
        for (int i = 0; i < count; i++) b.append(c);
        return b.toString();
    }

    public static String reversed(String s) { return new StringBuilder(s).reverse().toString(); }

    /** 빈 문자열 {@code n}개의 배열. */
    public static String[] empty(int n) {
        String[] r = new String[n];
        java.util.Arrays.fill(r, "");
        return r;
    }

    /** 최소 네 자리 16진수(대문자). */
    public static String hex4(int v) {
        if (v < 0 || v > 0xFFFF) return Integer.toHexString(v).toUpperCase(java.util.Locale.ROOT);
        return "" + HEX[v >> 12] + HEX[(v >> 8) & 15] + HEX[(v >> 4) & 15] + HEX[v & 15];
    }

    /** 열 자리로 0을 채운 수(PDF 위치 표). */
    public static String pad10(long v) {
        String s = Long.toString(v);
        return s.length() >= 10 ? s : "0000000000".substring(s.length()) + s;
    }

    /**
     * 소수점 아래 {@code digits}자리까지 적습니다. String.format보다 훨씬 빠르고 지역 설정을 타지 않습니다.
     * 반올림은 2진 값을 정확히 따릅니다(C의 printf와 같음).
     */
    public static String fixed(double v, int digits) {
        if (Double.isNaN(v) || Double.isInfinite(v)) return "0";
        long scale = 1;
        for (int i = 0; i < digits; i++) scale *= 10;
        double x = Math.abs(v) * scale;
        double f = Math.floor(x);
        double rest = x - f;
        // 큰 수나 반올림 경계에 가까운 값은 정확한 십진수로 계산합니다.
        if (x > 1e15 || Math.abs(rest - 0.5) < 1e-3) {
            return new java.math.BigDecimal(v).setScale(digits, java.math.RoundingMode.HALF_EVEN).toPlainString();
        }
        long n = (long) f + (rest > 0.5 ? 1 : 0);
        if (digits == 0) return (v < 0 ? "-" : "") + n;
        String frac = Long.toString(n % scale + scale).substring(1);
        return (v < 0 ? "-" : "") + n / scale + "." + frac;
    }

    /** 앞에서부터 읽을 수 있는 실수, 읽을 숫자가 없거나 너무 크면 {@code fallback}. */
    public static double parseNumber(String s, double fallback) {
        int i = 0;
        while (i < s.length() && s.charAt(i) <= ' ') i++;
        if (i < s.length() && (s.charAt(i) == '-' || s.charAt(i) == '+')) i++;
        if (i < s.length() && s.charAt(i) == '.') i++;
        if (i >= s.length() || !isDigit(s.charAt(i))) return fallback;
        double v = parseDouble(s);
        return Double.isInfinite(v) ? fallback : v;
    }

    /** 끝에 0 문자를 붙입니다(파일 안의 이름은 0으로 끝납니다). */
    public static String nul(String s) { return s + '\0'; }

    /** 바이트 하나를 글자 하나로. CP949처럼 나중에 해석할 글의 바이트를 그대로 담아 둘 때 씁니다. */
    public static String latin1(ByteList d, int from, int length) {
        return new String(d.a, from, length, java.nio.charset.StandardCharsets.ISO_8859_1);
    }

    /** 기본 다국어 평면 밖의 글자(두 칸짜리)를 물음표 하나로 바꿉니다. */
    public static String bmpOnly(String s) {
        StringBuilder out = new StringBuilder(s.length());
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            boolean pair = Character.isHighSurrogate(c) && i + 1 < s.length() && Character.isLowSurrogate(s.charAt(i + 1));
            out.append(pair ? '?' : c);
            if (pair) i++;
        }
        return out.toString();
    }

    /** 앞에서부터 읽을 수 있는 데까지의 실수, 없으면 0 (C의 strtod와 같음). */
    public static double parseDouble(String s) {
        int i = 0;
        int n = s.length();
        while (i < n && s.charAt(i) <= ' ') i++;
        int start = i;
        if (i < n && (s.charAt(i) == '-' || s.charAt(i) == '+')) i++;
        int digits = 0;
        while (i < n && isDigit(s.charAt(i))) {
            i++;
            digits++;
        }
        if (i < n && s.charAt(i) == '.') {
            i++;
            while (i < n && isDigit(s.charAt(i))) {
                i++;
                digits++;
            }
        }
        if (digits == 0) return 0;
        int end = i;
        if (i < n && (s.charAt(i) == 'e' || s.charAt(i) == 'E')) {
            i++;
            if (i < n && (s.charAt(i) == '-' || s.charAt(i) == '+')) i++;
            int e = i;
            while (i < n && isDigit(s.charAt(i))) i++;
            if (i > e) end = i;
        }
        return Double.parseDouble(s.substring(start, end));
    }

    private static boolean isDigit(char c) { return c >= '0' && c <= '9'; }

    /** {@code from}부터 이어지는 16진수. 없으면 0. */
    public static long parseHex(String s, int from) {
        long v = 0;
        for (int i = from; i < s.length(); i++) {
            int d = s.charAt(i) < 128 ? Character.digit(s.charAt(i), 16) : -1;
            if (d < 0) break;
            if (v > 0xFFFFFFFFFFFL) return 0xFFFFFFFFFFFFFFFL;
            v = v * 16 + d;
        }
        return v;
    }

    /** 시험 결과 한 줄을 표준 오류에 씁니다. */
    public static void log(String s) { System.err.println(s); }

    /** 환경 변수, 없으면 빈 문자열. */
    public static String getenv(String name) {
        try {
            String v = System.getenv(name);
            return v == null ? "" : v;
        } catch (SecurityException e) {
            return "";
        }
    }
}
