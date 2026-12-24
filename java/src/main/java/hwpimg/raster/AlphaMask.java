// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.raster;

import hwpimg.util.ByteList;

/**
 * [한글] 오려내기용 투명도 가면.
 *
 * 8-bit coverage image placed at (x, y) in device pixels. Produced by the
 * rasterizer and composited onto a Bitmap by Canvas.
 */
public final class AlphaMask {
    private int x;
    private int y;
    private int width;
    private int height;
    private ByteList alpha = new ByteList();

    public AlphaMask() {
        x = 0;
        y = 0;
        width = 0;
        height = 0;
    }

    public AlphaMask(int x, int y, int width, int height) {
        this.x = x;
        this.y = y;
        this.width = width;
        this.height = height;
        alpha = new ByteList(width * height, 0);
    }

    public int x() { return x; }
    public int y() { return y; }
    public int width() { return width; }
    public int height() { return height; }
    public boolean isEmpty() { return width <= 0 || height <= 0; }

    /** Coverage 0..255. */
    public int get(int px, int py) { return alpha.get(py * width + px) & 0xFF; }

    public void set(int px, int py, int value) { alpha.set(py * width + px, value & 0xFF); }
}
