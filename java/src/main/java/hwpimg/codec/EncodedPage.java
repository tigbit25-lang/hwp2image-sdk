// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.util.ByteList;

import java.util.ArrayList;

/**
 * [한글] 압축까지 끝났지만 아직 파일에 붙이지 않은 쪽 하나.
 *
 * A page compressed for a multi-page file but not yet placed in it. Compressing does not depend
 * on the other pages, so several pages can be compressed at once and then appended in order.
 */
public final class EncodedPage {
    public int width = 0;
    public int height = 0;
    public int rowsPerPart = 0; // TIFF: rows in each strip
    public ArrayList<ByteList> parts = new ArrayList<>(); // TIFF: the strips; PDF: one image stream
}
