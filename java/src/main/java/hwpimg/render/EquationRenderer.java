// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.equation.EqBox;
import hwpimg.equation.EqItem;
import hwpimg.equation.EqLayout;
import hwpimg.equation.EqNode;
import hwpimg.equation.EqParser;
import hwpimg.font.FontSet;
import hwpimg.model.EquationControl;

/**
 * [한글] 수식을 그린다.
 *
 * Draws an equation object: parses its script, lays it out and fits the
 * result into the object's box with the stored baseline.
 */
public final class EquationRenderer {
    private static final String EQUATION_FACE = "바탕"; // 바탕: serif, like the Hancom equation font

    public static void draw(RenderContext ctx, Device dev, EquationControl eq, double x, double y) {
        double w = eq.placement.width;
        double h = eq.placement.height;
        if (eq.script.isEmpty() || w <= 0 || h <= 0) return;
        FontSet roman = ctx.fonts().resolve(EQUATION_FACE, false, false);
        FontSet italic = ctx.fonts().resolve(EQUATION_FACE, false, true);
        FontSet bold = ctx.fonts().resolve(EQUATION_FACE, true, false);
        EqNode tree = EqParser.parse(eq.script);
        EqLayout layout = new EqLayout(roman, italic, bold);
        double size = eq.fontSize > 0 ? eq.fontSize : 1000;
        EqBox box = layout.layout(tree, size, 0);
        if (box.width <= 0) return;
        // Fit into the stored box: shrink when taller, then adjust the width a little
        // (the Hancom equation font is narrower or wider than the bundled serif).
        double s = box.height() > h * 1.05 ? Math.max(0.5, h / box.height()) : 1.0;
        double sx = Math.max(0.6, Math.min(1.15, w / (box.width * s))) * s;
        double baseline = eq.baseline > 0 && eq.baseline <= 100 ? y + h * eq.baseline / 100.0 : y + box.ascent * s;
        double left = x + (w - box.width * sx) / 2;
        int color = RenderContext.colorRef(eq.color);
        for (EqItem it : box.items) {
            int ink = it.color >= 0 ? 0xFF000000 | it.color : color;
            if (it.kind == EqItem.GLYPH) {
                FontSet set = it.style == EqNode.STYLE_ITALIC ? italic : it.style == EqNode.STYLE_BOLD ? bold : roman;
                // A vertically stretched glyph is drawn larger and narrowed back to its width.
                double stretch = it.scaleY > 0 ? it.scaleY : 1.0;
                dev.drawChar(set, it.codePoint, left + it.x * sx, baseline + it.y * s, it.size * s * stretch,
                        sx / s / stretch, ink, 0);
            } else {
                dev.drawLine(left + it.x * sx, baseline + it.y * s, left + it.x2 * sx, baseline + it.y2 * s,
                        it.width * s, ink, Device.LINE_SOLID);
            }
        }
    }

    private EquationRenderer() {}
}
