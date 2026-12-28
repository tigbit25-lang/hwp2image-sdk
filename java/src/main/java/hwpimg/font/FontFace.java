// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

/**
 * [한글] 글꼴 한 개 (글리프와 너비).
 *
 * A font plus the synthetic styles to apply when the requested weight
 * or slant is missing (for example bold Hanja drawn from a regular-only font).
 */
public final class FontFace {
    private TrueTypeFont font;
    private int role = -1;
    private int id;
    private boolean syntheticBold;
    private boolean syntheticItalic;

    public FontFace(TrueTypeFont font, int id, boolean syntheticBold, boolean syntheticItalic) {
        this.font = font;
        this.id = id;
        this.syntheticBold = syntheticBold;
        this.syntheticItalic = syntheticItalic;
    }

    /**
     * A font built into the library (EmbeddedFonts role), read when it is first needed: most
     * documents never reach the fallback fonts.
     */
    public static FontFace embedded(int role, int id, boolean syntheticBold, boolean syntheticItalic) {
        FontFace face = new FontFace(null, id, syntheticBold, syntheticItalic);
        face.role = role;
        return face;
    }

    public TrueTypeFont font() { return font != null ? font : EmbeddedFonts.get(role); }

    /** Identifies the underlying font in glyph cache keys. */
    public int id() { return id; }

    public boolean syntheticBold() { return syntheticBold; }
    public boolean syntheticItalic() { return syntheticItalic; }
}
