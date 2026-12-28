// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.HwpException;
import hwpimg.io.FileUtil;
import hwpimg.util.ByteList;

import java.util.concurrent.atomic.AtomicIntegerArray;

/** jar에 들어 있는 글꼴. 처음 쓸 때 한 번만 읽습니다. */
public final class EmbeddedFonts {
    public static final int SERIF_REGULAR = 0;
    public static final int SERIF_BOLD = 1;
    public static final int SANS_REGULAR = 2;
    public static final int SANS_BOLD = 3;
    public static final int FALLBACK = 4; // 다른 글꼴에 없는 한자와 기호
    // [한글] 배포할 수 없는 글꼴을 대신하는 비슷한 오픈소스 글꼴 (글자와 숫자만, 기호는 위의 글꼴에서 찾는다).
    // Open-source look-alikes of fonts that cannot be shipped (letters and digits only).
    public static final int GOTHIC_REGULAR = 5;  // 돋움, 굴림, 중고딕 ...
    public static final int GOTHIC_BOLD = 6;
    public static final int HEADLINE = 7;        // HY헤드라인M, HY견고딕 ...
    public static final int ARIAL_REGULAR = 8;   // the four Latin families: bold is regular + 1
    public static final int ARIAL_BOLD = 9;
    public static final int TIMES_REGULAR = 10;
    public static final int TIMES_BOLD = 11;
    public static final int CALIBRI_REGULAR = 12;
    public static final int CALIBRI_BOLD = 13;
    public static final int COURIER_REGULAR = 14;
    public static final int COURIER_BOLD = 15;
    public static final int ROLE_COUNT = 16;

    // [한글] 역할(명조/고딕 x 보통/굵게, 예비, 비슷한 글꼴)별 글꼴 파일 이름. 비슷한 글꼴은 JAR 안 fonts/substitute 에 있다.
    private static final String[] FILES = {"NanumMyeongjo-Regular.ttf", "NanumMyeongjo-Bold.ttf",
            "NanumGothic-Regular.ttf", "NanumGothic-Bold.ttf", "NotoSerifKR-Fallback.ttf",
            "HwpSubGothic-Regular.ttf", "HwpSubGothic-Bold.ttf", "HwpSubHeadline.ttf",
            "HwpSubArial-Regular.ttf", "HwpSubArial-Bold.ttf", "HwpSubTimes-Regular.ttf", "HwpSubTimes-Bold.ttf",
            "HwpSubCalibri-Regular.ttf", "HwpSubCalibri-Bold.ttf", "HwpSubCourier-Regular.ttf", "HwpSubCourier-Bold.ttf"};
    private static final TrueTypeFont[] LOADED = new TrueTypeFont[ROLE_COUNT];
    /** 읽기를 마친 역할. 켜져 있으면 LOADED를 잠금 없이 읽어도 됩니다(그 뒤로는 바뀌지 않음). */
    private static final AtomicIntegerArray READY = new AtomicIntegerArray(ROLE_COUNT);

    private EmbeddedFonts() {}

    /** 역할마다 쓰는 글꼴 파일 이름. */
    public static String fileName(int role) { return role < 0 || role >= ROLE_COUNT ? "" : FILES[role]; }

    private static String resourcePath(int role) {
        return (role >= GOTHIC_REGULAR ? "/hwpimg/fonts/substitute/" : "/hwpimg/fonts/") + FILES[role];
    }

    /** jar에 들어 있는지. 글꼴을 읽지 않고 파일이 있는지만 봅니다. */
    public static boolean available(int role) {
        return role >= 0 && role < ROLE_COUNT && EmbeddedFonts.class.getResource(resourcePath(role)) != null;
    }

    /** 굵은 글꼴인지. 글꼴 파일에 적힌 굵기와 같은 값을 적어 두어, 읽지 않고도 가짜 굵게가 필요한지 압니다. */
    public static boolean isBold(int role) {
        switch (role) {
            case SERIF_BOLD:
            case SANS_BOLD:
            case GOTHIC_BOLD:
            case ARIAL_BOLD:
            case TIMES_BOLD:
            case CALIBRI_BOLD:
            case COURIER_BOLD:
                return true;
            default:
                return false;
        }
    }

    /** {@code role}의 글꼴, jar에 없으면 null. */
    public static TrueTypeFont get(int role) {
        if (role < 0 || role >= ROLE_COUNT) return null;
        if (READY.get(role) != 0) return LOADED[role];
        synchronized (LOADED) {
            if (READY.get(role) != 0) return LOADED[role];
            ByteList data = FileUtil.readResource(EmbeddedFonts.class, resourcePath(role));
            if (data != null) {
                try {
                    LOADED[role] = TrueTypeFont.load(data, 0);
                } catch (HwpException e) {
                    LOADED[role] = null;
                }
            }
            READY.set(role, 1);
            return LOADED[role];
        }
    }
}
