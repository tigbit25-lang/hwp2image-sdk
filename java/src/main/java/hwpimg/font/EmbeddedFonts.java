// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.HwpException;
import hwpimg.io.FileUtil;
import hwpimg.util.ByteList;

/** jar에 들어 있는 글꼴. 처음 쓸 때 한 번만 읽습니다. */
public final class EmbeddedFonts {
    public static final int SERIF_REGULAR = 0;
    public static final int SERIF_BOLD = 1;
    public static final int SANS_REGULAR = 2;
    public static final int SANS_BOLD = 3;
    public static final int FALLBACK = 4; // 다른 글꼴에 없는 한자와 기호
    public static final int ROLE_COUNT = 5;

    private static final String[] FILES = {"NanumMyeongjo-Regular.ttf", "NanumMyeongjo-Bold.ttf",
            "NanumGothic-Regular.ttf", "NanumGothic-Bold.ttf", "NotoSerifKR-Fallback.ttf"};
    private static final TrueTypeFont[] LOADED = new TrueTypeFont[ROLE_COUNT];
    private static final boolean[] ATTEMPTED = new boolean[ROLE_COUNT];

    private EmbeddedFonts() {}

    /** 역할마다 쓰는 글꼴 파일 이름. */
    public static String fileName(int role) { return role < 0 || role >= ROLE_COUNT ? "" : FILES[role]; }

    /** {@code role}의 글꼴, jar에 없으면 null. */
    public static TrueTypeFont get(int role) {
        if (role < 0 || role >= ROLE_COUNT) return null;
        synchronized (LOADED) {
            if (ATTEMPTED[role]) return LOADED[role];
            ATTEMPTED[role] = true;
            ByteList data = FileUtil.readResource(EmbeddedFonts.class, "/hwpimg/fonts/" + FILES[role]);
            if (data == null) return null;
            try {
                LOADED[role] = TrueTypeFont.load(data, 0);
            } catch (HwpException e) {
                return null;
            }
            return LOADED[role];
        }
    }
}
