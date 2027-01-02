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
import hwpimg.model.ObjectPlacement;
import hwpimg.util.MathUtil;

/**
 * [한글] 수식을 그린다.
 *
 * Draws an equation object: parses its script, lays it out and fits the
 * result into the object's box with the stored baseline.
 */
public final class EquationRenderer {
    private static final String EQUATION_FACE = "바탕"; // 바탕: serif, like the Hancom equation font
    // [한글] 조판한 크기에 대한 한글의 상자 크기 (저장된 수식 33,452개의 가운데 값).
    // Hancom's box sizes relative to ours (medians over 33,452 stored equations).
    private static final double BOX_WIDTH = 1.03;
    private static final double BOX_HEIGHT = 0.98;

    /**
     * [한글] 줄 배치가 저장되지 않은 문단의 수식은 한글이 크기를 다시 잰다. 저장된 상자가 글에 맞지 않으면 조판한 크기로 바꾼 상자를
     * ctx 에 적어 두고, 아니면 저장된 상자를 그대로 쓴다. 너비는 다시 잰 값을 따르고, 높이는 저장된 값이 더 클 때만 줄어든다.
     *
     * Hancom measures equations again in paragraphs without stored lines. A stored box that does not suit
     * the script is replaced by the laid-out size, kept in the context. The width follows the measured one;
     * a stored height only shrinks.
     */
    public static ObjectPlacement refit(RenderContext ctx, EquationControl eq) {
        ObjectPlacement known = ctx.refitted(eq);
        if (known != null) return known;
        ObjectPlacement box = eq.placement.copy();
        double ascent = 0;
        if (!eq.script.isEmpty() && box.width > 0 && box.height > 0) {
            FontSet roman = ctx.fonts().resolve(EQUATION_FACE, false, false);
            FontSet italic = ctx.fonts().resolve(EQUATION_FACE, false, true);
            FontSet bold = ctx.fonts().resolve(EQUATION_FACE, true, false);
            EqNode tree = EqParser.parse(eq.script);
            EqBox own = new EqLayout(roman, italic, bold).layout(tree, eq.fontSize > 0 ? eq.fontSize : 1000, 0);
            double w = own.width * BOX_WIDTH;
            double h = own.height() * BOX_HEIGHT;
            if (w > 0 && (box.width > w * 1.25 || box.width < w * 0.7)) box.width = (int) MathUtil.lround(w);
            if (h > 0 && box.height > h * 1.12) {
                box.height = (int) MathUtil.lround(h);
                ascent = own.ascent * BOX_HEIGHT;
            }
        }
        return ctx.keepRefitted(eq, box, ascent);
    }

    public static void draw(RenderContext ctx, Device dev, EquationControl eq, double x, double y) {
        ObjectPlacement fitted = ctx.refitted(eq);
        boolean changed = fitted != null && fitted.height != eq.placement.height;
        double w = fitted != null ? fitted.width : eq.placement.width;
        double h = fitted != null ? fitted.height : eq.placement.height;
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
        // [한글] 다시 재는 문단에서 상자가 아주 작게 적혀 있으면 상자를 무시하고 제 크기로 위 끝에서부터 그린다.
        // In a paragraph measured again a box far too small is ignored: the equation is drawn at its own size from the top.
        boolean overflows = fitted != null && h < box.height() * 0.7;
        double s = !overflows && box.height() > h * 1.05 ? Math.max(0.5, h / box.height()) : 1.0;
        // [한글] 한글은 상자가 낮아도 글자를 줄이지 않는다 (줄 사이와 분수·괄호 높이가 우리보다 낮을 뿐). 세로 자리만 줄이고
        // 글자 크기는 지키되, 상자가 아주 낮으면 (70% 아래) 글자도 함께 줄인다.
        // Hancom does not shrink the characters: its rows, fractions and brackets are only lower than ours. Positions
        // close up vertically and the characters keep their size, unless the box is far lower.
        final double g = Math.min(1.0, s / 0.7);
        double sx = Math.max(0.6, Math.min(1.15, w / (box.width * g))) * g;
        double baseline = !changed && !overflows && eq.baseline > 0 && eq.baseline <= 100
                ? y + h * eq.baseline / 100.0 : y + box.ascent * s;
        double left = x + (w - box.width * sx) / 2;
        int color = RenderContext.colorRef(eq.color);
        for (EqItem it : box.items) {
            int ink = it.color >= 0 ? 0xFF000000 | it.color : color;
            if (it.kind == EqItem.GLYPH) {
                FontSet set = it.style == EqNode.STYLE_ITALIC ? italic : it.style == EqNode.STYLE_BOLD ? bold : roman;
                // A vertically stretched glyph is drawn larger and narrowed back to its width.
                double stretch = it.scaleY > 0 ? it.scaleY : 1.0;
                final double size1 = stretch > 1.01 ? s : g; // 늘린 괄호는 줄인 높이를 따른다
                dev.drawChar(set, it.codePoint, left + it.x * sx, baseline + it.y * s, it.size * size1 * stretch,
                        sx / size1 / stretch, ink, 0);
            } else {
                dev.drawLine(left + it.x * sx, baseline + it.y * s, left + it.x2 * sx, baseline + it.y2 * s,
                        it.width * s, ink, Device.LINE_SOLID);
            }
        }
    }

    private EquationRenderer() {}
}
