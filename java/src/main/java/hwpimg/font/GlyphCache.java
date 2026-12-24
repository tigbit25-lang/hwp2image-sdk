// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.raster.AlphaMask;
import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.util.MathUtil;

import java.util.HashMap;
import java.util.Map;

/**
 * [한글] 글리프 윤곽 캐시.
 *
 * Rasterized glyph masks keyed by font, glyph, pixel size, horizontal scale,
 * quarter-pixel horizontal offset and synthetic style. Mask positions are
 * relative to the pen position (integer x, baseline y).
 */
public final class GlyphCache {
    public static final int SUBPIXEL_STEPS = 4;
    /** Cache is cleared when its masks exceed this many bytes. */
    public static final long MAX_BYTES = 64L * 1024 * 1024;
    private static final double ITALIC_SHEAR = 0.21; // about 12 degrees
    private static final double BOLD_STRENGTH = 0.035; // fraction of the em
    private static final int CLIP = 1 << 24;

    private Object lock = new Object();
    private Map<Long, AlphaMask> map = new HashMap<>();
    private long bytes = 0;

    /** Extra advance added by synthetic bold, in pixels. */
    public static double syntheticBoldAdvance(double sizePx) { return sizePx * BOLD_STRENGTH; }

    /** Builds the outline of a glyph in pixels (y down, origin at the pen). */
    public static Path glyphPath(FontFace face, int glyph, double sizePx, double scaleX, double offsetX) {
        Path outline = new Path();
        face.font().appendOutline(glyph, outline);
        double s = sizePx / face.font().unitsPerEm();
        double shear = face.syntheticItalic() ? ITALIC_SHEAR * s : 0.0;
        // x' = s*scaleX*x + shear*y + offsetX ; y' = -s*y
        Path p = outline.transformed(s * scaleX, 0, shear, -s, offsetX, 0);
        if (!face.syntheticBold()) return p;
        // Union with a horizontally shifted copy (nonzero fill keeps it solid).
        Path shifted = outline.transformed(s * scaleX, 0, shear, -s, offsetX + syntheticBoldAdvance(sizePx), 0);
        p.append(shifted);
        return p;
    }

    /** `subpixel` is 0..SUBPIXEL_STEPS-1 (offset subpixel/SUBPIXEL_STEPS px). */
    public AlphaMask get(FontFace face, int glyph, double sizePx, double scaleX, int subpixel) {
        long sizeQ = MathUtil.lround(sizePx * 16) & 0x3FFFF; // 18 bits
        long scaleQ = MathUtil.lround(scaleX * 100) & 0x3FF; // 10 bits
        long key = ((long) (face.id() & 0xFFF) << 48) | ((long) (glyph & 0xFFFF) << 32) | (sizeQ << 14)
                | (scaleQ << 4) | ((subpixel & 3) << 2) | (face.syntheticBold() ? 2 : 0) | (face.syntheticItalic() ? 1
                : 0);
        {
            synchronized (lock) {
                boolean itFound = map.containsKey(key);
                AlphaMask it = map.get(key);
                if (itFound) return it;
            }
        }
        Path path = glyphPath(face, glyph, sizePx, scaleX, (double) subpixel / SUBPIXEL_STEPS);
        AlphaMask mask = Rasterizer.fill(path, Rasterizer.NONZERO, -CLIP, -CLIP, CLIP, CLIP);
        synchronized (lock) {
            long size = (long) mask.width() * mask.height() + 64;
            if (bytes + size > MAX_BYTES) {
                map.clear();
                bytes = 0;
            }
            map.put(key, mask);
            bytes += size;
            return mask;
        }
    }
}
