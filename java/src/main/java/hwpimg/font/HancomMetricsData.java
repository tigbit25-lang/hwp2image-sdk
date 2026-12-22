// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.io.FileUtil;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;

import java.util.ArrayList;

/**
 * 한컴 오피스가 줄을 나눌 때 쓰는 글꼴들의 글자 폭(1/1000 em). 한컴이 만든 PDF의 폭 배열에서 뽑은 값이며
 * 글자 모양은 들어 있지 않습니다. 자료는 jar의 {@code hancom-metrics.txt}에 있습니다.
 */
final class HancomMetricsData {
    static final int FONT_COUNT;
    static final String[] FONT_NAMES;
    static final int[] HANGUL_WIDTH;
    static final int[] OFFSETS;
    static final int[] CODE_POINTS;
    static final int[] WIDTHS;
    static final int ALIAS_COUNT;
    static final String[] ALIAS_FACES;
    static final int[] ALIAS_REGULAR;
    static final int[] ALIAS_BOLD;

    static {
        ArrayList<String> names = new ArrayList<>();
        IntList hangul = new IntList();
        IntList offsets = IntList.values(0);
        IntList codes = new IntList();
        IntList widths = new IntList();
        ArrayList<String> faces = new ArrayList<>();
        IntList regular = new IntList();
        IntList bold = new IntList();
        ByteList data = FileUtil.readResource(HancomMetricsData.class, "hancom-metrics.txt");
        String text = data == null ? "" : data.utf8(0, data.size());
        for (String line : text.split("\r?\n")) {
            String[] f = line.split("\t");
            if (f[0].equals("font")) {
                names.add(f[1]);
                hangul.add(Integer.parseInt(f[2]));
                for (String pair : f.length > 3 ? f[3].split(" ") : new String[0]) {
                    int c = pair.indexOf(':');
                    codes.add(Integer.parseInt(pair.substring(0, c)));
                    widths.add(Integer.parseInt(pair.substring(c + 1)));
                }
                offsets.add(codes.size());
            } else if (f[0].equals("alias")) {
                faces.add(f[1]);
                regular.add(Integer.parseInt(f[2]));
                bold.add(Integer.parseInt(f[3]));
            }
        }
        FONT_COUNT = hangul.size();
        FONT_NAMES = names.toArray(new String[0]);
        HANGUL_WIDTH = hangul.a;
        OFFSETS = offsets.a;
        CODE_POINTS = codes.a;
        WIDTHS = widths.a;
        ALIAS_COUNT = faces.size();
        ALIAS_FACES = faces.toArray(new String[0]);
        ALIAS_REGULAR = regular.a;
        ALIAS_BOLD = bold.a;
    }

    private HancomMetricsData() {}
}
