// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

/**
 * [한글] 글꼴 한 개 (글리프와 너비).
 *
 * A loaded font plus the synthetic styles to apply when the requested weight
 * or slant is missing (for example bold Hanja drawn from a regular-only font).
 */
public final class FontFace {
    private TrueTypeFont font;
    private int id;
    private boolean syntheticBold;
    private boolean syntheticItalic;

    public FontFace(TrueTypeFont font, int id, boolean syntheticBold, boolean syntheticItalic) {
        this.font = font;
        this.id = id;
        this.syntheticBold = syntheticBold;
        this.syntheticItalic = syntheticItalic;
    }

    public TrueTypeFont font() { return font; }

    /** Identifies the underlying font in glyph cache keys. */
    public int id() { return id; }

    public boolean syntheticBold() { return syntheticBold; }
    public boolean syntheticItalic() { return syntheticItalic; }
}
