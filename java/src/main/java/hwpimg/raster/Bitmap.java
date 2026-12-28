// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.raster;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;

/**
 * [한글] ARGB 비트맵.
 *
 * 32-bit ARGB image (0xAARRGGBB per pixel, not premultiplied), rows top to bottom.
 * Stored as int so it maps directly to a Java int[].
 */
public final class Bitmap {
    /** Largest bitmap the engine will allocate (about 400 MB of pixels). */
    public static final long MAX_PIXELS = 100L * 1000 * 1000;

    private int width;
    private int height;
    private IntList pixels = new IntList();
    private ByteList jpeg;

    private Bitmap() {}

    public int width() { return width; }
    public int height() { return height; }
    public int get(int x, int y) { return pixels.get(y * width + x); }

    public void set(int x, int y, int argb) {
        jpeg = null;
        pixels.set(y * width + x, argb);
    }

    public IntList pixels() { return pixels; }

    /** Writable pixels: the bitmap no longer matches its JPEG source afterwards. */
    public IntList editPixels() {
        jpeg = null;
        return pixels;
    }

    /**
     * The JPEG file this bitmap was decoded from, when it can be embedded in a PDF as it is
     * (8-bit greyscale or YCbCr); null otherwise or once the pixels were changed.
     */
    public ByteList jpegSource() { return jpeg; }

    public void setJpegSource(ByteList jpegValue) {
        ByteList[] jpeg = {jpegValue};
        this.jpeg = jpeg[0];
    }

    /** Packs 0..255 components into 0xAARRGGBB as a signed int (Java int). */
    public static int argb(int a, int r, int g, int b) {
        long v = ((long) (a & 0xFF) << 24) | ((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF);
        return (int) (v >= 0x80000000L ? v - 0x100000000L : v);
    }

    public Bitmap(int width, int height, int fillArgb) {
        this.width = width;
        this.height = height;
        if (width <= 0 || height <= 0 || (long) width * height > MAX_PIXELS) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Bitmap size out of range");
        }
        pixels.assign(width * height, fillArgb);
    }

    /** True when every pixel has alpha 0xFF. */
    public boolean isOpaque() {
        // Row by row: the alpha bits of a whole row are and-ed together before looking at them.
        int[] px = pixels.a;
        for (int from = 0; from < pixels.size(); from += width) {
            int all = -1;
            for (int i = from; i < from + width; i++) {
                all &= px[i];
            }
            if (((all >> 24) & 0xFF) != 0xFF) return false;
        }
        return true;
    }

    /** Deep copy (C++ value semantics). */
    public Bitmap copy() {
        Bitmap c = new Bitmap();
        c.width = width;
        c.height = height;
        c.pixels = pixels.copy();
        c.jpeg = jpeg;
        return c;
    }
}
