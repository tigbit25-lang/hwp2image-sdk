// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.util.ByteList;

/**
 * 코드 페이지 949(통합 완성형) 글자를 유니코드로 바꿉니다. 일부 자바 실행 환경에는 MS949 문자 집합이
 * 들어 있지 않아 표를 jar에 함께 넣어 씁니다.
 */
public final class Cp949 {
    /** 첫 바이트 0x81~0xFE, 둘째 바이트 0x41~0xFE. */
    public static final int TABLE_SIZE = 126 * 190;

    private static final char[] TABLE = load();

    private Cp949() {}

    private static char[] load() {
        char[] t = new char[TABLE_SIZE];
        ByteList b = FileUtil.readResource(Cp949.class, "cp949.bin");
        for (int i = 0; b != null && i < t.length && i * 2 + 1 < b.size(); i++) {
            t[i] = (char) ((b.get(i * 2) << 8) | b.get(i * 2 + 1));
        }
        return t;
    }

    /** 두 바이트 코드의 UTF-16 글자, 없는 코드는 0. */
    public static char map(int lead, int trail) {
        if (lead < 0x81 || lead > 0xFE || trail < 0x41 || trail > 0xFE) return 0;
        return TABLE[(lead - 0x81) * 190 + (trail - 0x41)];
    }

    /** {@code from}부터 {@code length}바이트를 읽습니다. 없는 코드는 U+FFFD가 되고 0을 만나면 끝납니다. */
    public static String decode(ByteList data, int from, int length) {
        StringBuilder out = new StringBuilder(length);
        for (int i = 0; i < length; i++) {
            int b = data.get(from + i);
            if (b == 0) break;
            if (b < 0x80) {
                out.append((char) b);
                continue;
            }
            if (i + 1 < length) {
                char c = map(b, data.get(from + i + 1));
                if (c != 0) {
                    out.append(c);
                    i++;
                    continue;
                }
            }
            out.append('\uFFFD');
        }
        return out.toString();
    }

    /** UTF-16 글자에서 두 바이트 코드를 찾는 표. 처음 쓸 때 한 번만 만듭니다(클래스 초기화라 스레드에 안전합니다). */
    private static final class Reverse {
        static final char[] CODE = new char[0x10000];

        static {
            for (int i = TABLE_SIZE - 1; i >= 0; i--) {
                if (TABLE[i] != 0) CODE[TABLE[i]] = (char) ((0x81 + i / 190) << 8 | (0x41 + i % 190));
            }
        }
    }

    /** CP949로 바꿉니다. 결과는 글자 하나에 바이트 하나를 담은 문자열이고, 없는 글자는 '?'가 됩니다. */
    public static String encode(String text) {
        StringBuilder out = new StringBuilder(text.length() * 2);
        for (int i = 0; i < text.length(); i++) {
            char c = text.charAt(i);
            char code = Reverse.CODE[c];
            if (c < 0x80) {
                out.append(c);
            } else if (code == 0) {
                out.append('?');
            } else {
                out.append((char) (code >> 8)).append((char) (code & 0xFF));
            }
        }
        return out.toString();
    }
}
