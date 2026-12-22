// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.model.BorderFill;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.LineSeg;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.Paragraph;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;
import hwpimg.util.BoolList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.Maps;

import java.util.ArrayList;

/**
 * [한글] 표 배치 계산, 쪽 경계에서 자를 위치 계산, 표 그리기.
 *
 * Draws a table: column and row boundaries are solved from the cell sizes,
 * then cell backgrounds, cell paragraphs (with vertical alignment) and
 * borders. A range of rows can be drawn on its own for tables split across
 * pages.
 */
public final class TableRenderer {
    private interface PropagateFn {
        void call();
    }

    private interface BoxFn {
        void call(TableCell c, double[] cx, double[] cy, double[] cw, double[] ch);
    }

    private static DoubleList solve(int count, IntList starts, IntList spans, IntList sizes, double total,
            IntList emptyRows) {
        // Boundaries 0..count; each cell fixes the distance between two of them.
        DoubleList[] b = {new DoubleList(count + 1, 0.0)};
        BoolList[] known = {new BoolList(count + 1, false)};
        b[0].set(0, 0);
        known[0].set(0, true);
        // Single-span cells first: they give the most direct constraints.
        IntList order = new IntList(starts.size());
        for (int i = 0; i < order.size(); i++) {
            order.set(i, i);
        }
        order.sort((a, b2) -> spans.get(a) < spans.get(b2));
        PropagateFn propagate = () -> {
            boolean changed = true;
            for (int pass = 0; changed && pass <= count + 1; pass++) {
                changed = false;
                for (int k2 = 0; k2 < order.size(); k2++) {
                    int i = order.get(k2);
                    if (sizes.get(i) <= 0) continue;
                    int a = starts.get(i);
                    int e = starts.get(i) + spans.get(i);
                    if (a < 0 || e > count) continue;
                    if (known[0].get(a) && !known[0].get(e)) {
                        b[0].set(e, b[0].get(a) + sizes.get(i));
                        known[0].set(e, true);
                        changed = true;
                    } else if (!known[0].get(a) && known[0].get(e)) {
                        b[0].set(a, b[0].get(e) - sizes.get(i));
                        known[0].set(a, true);
                        changed = true;
                    }
                }
            }
        };
        propagate.call();
        boolean none = true; // no cell from the top stores a height
        for (int i = 1; i <= count; i++) {
            none = none && !known[0].get(i);
        }
        // A row whose cells all store no height stops the boundaries from the top. It is taken as
        // empty so that the rows below follow on (when they then all have their place); its content
        // and what the table's height leaves give it its height later. When the very first row is
        // such a row, nothing else would keep the heights the rows below store, so then any number
        // of them may be taken as empty.
        boolean topEmpty = none && sizes.any(v -> v > 0);
        if (emptyRows != null) {
            DoubleList saved = b[0].copy();
            BoolList savedKnown = known[0].copy();
            // 행마다 칸이 있는지(rowAny), 모두 높이 없는 한 칸짜리인지(rowZero) 미리 센다.
            ArrayList<Character> rowAny = Lists.filled(count, () -> (char) 0);
            ArrayList<Character> rowZero = Lists.filled(count, () -> (char) 1);
            for (int k = 0; k < starts.size(); k++) {
                if (starts.get(k) < 0 || starts.get(k) >= count) continue;
                rowAny.set(starts.get(k), (char) 1);
                if (!(sizes.get(k) <= 0 && spans.get(k) == 1)) {
                    rowZero.set(starts.get(k), (char) 0);
                }
            }
            for (int i = 1; i <= count; i++) {
                if (known[0].get(i)) continue;
                if (!known[0].get(i - 1)) break;
                if (!topEmpty && (emptyRows.size() + 1) * 3 > count) break; // 어차피 되돌린다
                boolean any = rowAny.get(i - 1) != 0;
                boolean zero = rowZero.get(i - 1) != 0;
                if (!any || !zero) break;
                b[0].set(i, b[0].get(i - 1));
                known[0].set(i, true);
                emptyRows.add(i - 1);
                propagate.call();
            }
            boolean all = true;
            BoolList items = known[0];
            for (int k2 = 0; k2 < items.size(); k2++) {
                boolean k = items.get(k2);
                all = all && k;
            }
            // Only for a few such rows, with the stored rows inside the table's height.
            if (!all || (!topEmpty && emptyRows.size() * 3 > count) || b[0].get(count) > total + 1) {
                b[0] = saved;
                known[0] = savedKnown;
                emptyRows.clear();
            }
        }
        if (!known[0].get(count)) {
            b[0].set(count, total);
            known[0].set(count, true);
            // When the top rows store no height at all, the cells at the bottom fix the boundaries
            // above them and the rows that store none share what is left.
            if (none) {
                propagate.call();
            }
        }
        // Unknown boundaries: interpolate between known neighbours.
        // 빈 구간마다 끝(hi)을 한 번만 찾아 고르게 나눈다 (행이 수만 개여도 선형 시간).
        for (int i = 1; i < count; i++) {
            if (known[0].get(i)) continue;
            int lo = i - 1;
            int hi = i + 1;
            while (!known[0].get(hi)) {
                hi++;
            }
            double step = (b[0].get(hi) - b[0].get(lo)) / (hi - lo);
            for (int k = i; k < hi; k++) {
                b[0].set(k, b[0].get(lo) + step * (k - lo));
                known[0].set(k, true);
            }
            i = hi;
        }
        for (int i = 1; i <= count; i++) {
            if (b[0].get(i) < b[0].get(i - 1)) {
                b[0].set(i, b[0].get(i - 1));
            }
        }
        return b[0];
    }

    /** Cell padding (the table's when the cell has none). */
    public static int[] padding(TableControl table, TableCell cell) {
        int[] pad = cell.padding;
        if (pad[0] == 0 && pad[1] == 0 && pad[2] == 0 && pad[3] == 0) {
            pad = table.padding;
        }
        return pad;
    }

    /**
     * How far pictures and drawings placed above and below the text of a cell reach: the cell
     * grows to hold them (Hancom does, even when the stored cell height is smaller).
     */
    private static double pictureExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        boolean any = false;
        for (Paragraph p : paras) {
            for (Control c : p.controls) {
                if (c.kind() != ControlKind.PICTURE && c.kind() != ControlKind.SHAPE) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                if (pl != null && !pl.treatAsChar() && pl.vertRelTo() == 2 && pl.textWrap() == 1) {
                    any = true;
                }
            }
        }
        if (!any) return 0;
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, paras, width, null);
        DoubleList anchors = ParagraphRenderer.floatTops(ctx, paras, width, tops);
        double bottom = 0;
        for (int k = 0; k < paras.size(); k++) {
            for (Control c : paras.get(k).controls) {
                if (c.kind() != ControlKind.PICTURE && c.kind() != ControlKind.SHAPE) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
                bottom = Math.max(bottom, anchors.get(k) + Math.max(0, pl.vertOffset) + pl.height
                        + pl.outerMargin[3]);
            }
        }
        return bottom;
    }

    /**
     * Boundaries from the stored cell sizes; rows grow where a cell's text needs more height.
     * Cached per table in the context.
     */
    // namespace
    public static TableGeometry geometry(RenderContext ctx, TableControl table) {
        TableGeometry cached = ctx.tableGeometries.get(table);
        if (cached != null) return cached;
        IntList cs = new IntList();
        IntList csp = new IntList();
        IntList cw = new IntList();
        IntList rs = new IntList();
        IntList rsp = new IntList();
        IntList rh = new IntList();
        int cols = table.cols;
        int rows = table.rows;
        for (TableCell c : table.cells) {
            cols = Math.max(cols, c.col + c.colSpan);
            rows = Math.max(rows, c.row + c.rowSpan);
            cs.add(c.col);
            csp.add(c.colSpan);
            cw.add(c.width);
            rs.add(c.row);
            rsp.add(c.rowSpan);
            rh.add(c.height);
        }
        TableGeometry g = new TableGeometry();
        g.colX = solve(Math.max(1, cols), cs, csp, cw, table.placement.width, null);
        IntList emptyRows = new IntList();
        g.rowY = solve(Math.max(1, rows), rs, rsp, rh, table.placement.height, emptyRows);
        // Grow rows whose text does not fit (stored heights can be stale); single-row cells first.
        int nRows = g.rowY.size() - 1;
        int nCols = g.colX.size() - 1;
        // Cells whose pictures reach below their stored height grow only when the table's own stored
        // height says the rows were taller (cell heights saved before the pictures were placed).
        double pictureSlack = emptyRows.isEmpty() ? table.placement.height - g.rowY.back() : 0.0;
        for (int pass = 0; pass < 2; pass++) {
            for (TableCell c : table.cells) {
                if ((pass == 0 ? 1 : 0) != (c.rowSpan == 1 ? 1 : 0)) continue;
                if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                int r0 = Math.min(c.row, nRows);
                int r1 = Math.min(c.row + c.rowSpan, nRows);
                int c0 = Math.min(c.col, nCols);
                int c1 = Math.min(c.col + c.colSpan, nCols);
                if (r1 <= r0) continue;
                int[] pad = padding(table, c);
                double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                double textNeed = ParagraphRenderer.listHeight(ctx, list, innerW) + pad[2] + pad[3];
                double need = textNeed;
                if (pictureSlack > 1) {
                    need = Math.max(need, pictureExtent(ctx, list, innerW) + pad[2] + pad[3]);
                }
                double have = g.rowY.get(r1) - g.rowY.get(r0);
                if (need > have + 1) {
                    double extra = need - have;
                    if (need > textNeed) {
                        // Pictures grow the row only as far as the table's stored height allows.
                        double fromText = Math.max(0.0, textNeed - have);
                        extra = fromText + Math.min(extra - fromText, pictureSlack);
                        pictureSlack -= extra - fromText;
                    }
                    for (int r = r1; r <= nRows; r++) {
                        g.rowY.a[r] += extra;
                    }
                }
            }
        }
        // A table of one row placed as a character whose own height is larger than the row stores
        // (the row grew with its text after the cell height was saved): the row takes the table's
        // height.
        if (nRows == 1 && emptyRows.isEmpty() && table.placement.treatAsChar()
                && table.placement.height > g.rowY.back() + 1) {
            g.rowY.set(g.rowY.size() - 1, table.placement.height);
        }
        // Rows that store no height share what the table's height leaves.
        double left = table.placement.height - g.rowY.back();
        if (!emptyRows.isEmpty() && left > 1) {
            double each = left / (double) emptyRows.size();
            DoubleList add = new DoubleList(g.rowY.size(), 0.0);
            for (int k = 0; k < emptyRows.size(); k++) {
                int r = emptyRows.get(k);
                for (int i = r + 1; i < add.size(); i++) {
                    add.a[i] += each;
                }
            }
            for (int i = 0; i < add.size(); i++) {
                g.rowY.a[i] += add.get(i);
            }
        }
        return Maps.emplace(ctx.tableGeometries, table, g);
    }

    /** Draws the whole table with its top-left corner at (x, y). */
    public static void draw(RenderContext ctx, Device dev, TableControl table, double x, double y) {
        drawSlice(ctx, dev, table, x, y, 0, geometry(ctx, table).rowY.back());
    }

    /**
     * Height of the title rows repeated at the top of each continued part: the leading rows
     * made only of header cells, when the table repeats them; 0 otherwise.
     */
    public static double headerHeight(RenderContext ctx, TableControl table) {
        if (!table.repeatHeader) return 0;
        TableGeometry g = geometry(ctx, table);
        int nRows = g.rowY.size() - 1;
        int rows = 0;
        int end = 0;
        for (int r = 0; r < nRows; r++) {
            // A row is a title row when one of its cells is marked as a header cell: Hancom repeats
            // it even when only its first cell carries the mark. Rows still covered by a title
            // cell spanning down belong to the title block too.
            boolean covered = r < end;
            boolean header = false;
            for (TableCell c : table.cells) {
                if (c.row != r) continue;
                header = header || c.header;
                end = Math.max(end, c.row + c.rowSpan);
            }
            if (!header && !covered) break;
            if (end == r + 1) {
                rows = r + 1;
            }
        }
        if (rows <= 0 || rows >= nRows) return 0;
        return g.rowY.get(rows);
    }

    /**
     * Where to end a slice that starts at `from` and may be `space` tall: the last row
     * boundary that fits, or inside a row too tall for a page, between two text lines.
     */
    public static double cut(RenderContext ctx, TableControl table, double from, double space, double pageHeight) {
        TableGeometry g = geometry(ctx, table);
        double limit = from + space;
        double total = g.rowY.back();
        if (limit >= total) return total;
        double best = from;
        for (int k2 = 0; k2 < g.rowY.size(); k2++) {
            double b = g.rowY.get(k2);
            if (b > from + 1 && b <= limit) {
                best = b;
            }
        }
        // Tables that split inside rows continue from the first text line that does not fit.
        // A row taller than a whole page must split anyway, so it starts filling this page.
        boolean hugeNext = false;
        if (pageHeight > 0) {
            int next = Lists.upperBound(g.rowY, best);
            hugeNext = next < g.rowY.size() && g.rowY.get(next) - best > pageHeight;
        }
        if (best > from && table.pageBreak != 2 && !hugeNext) return best;
        // One row taller than the space: cut between text lines of the cells crossing the limit.
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        // A part that continues inside a row starts with the cells' top padding again.
        if (!g.rowY.contains(from)) {
            double topPad = 0;
            for (TableCell c : table.cells) {
                int r0 = Math.min(c.row, nRows);
                int r1 = Math.min(c.row + c.rowSpan, nRows);
                if (g.rowY.get(r0) < from && g.rowY.get(r1) > from) {
                    topPad = Math.max(topPad, (double) padding(table, c)[2]);
                }
            }
            limit -= topPad;
        }
        double cutAt = limit;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double top = g.rowY.get(r0);
            double bottom = g.rowY.get(r1);
            if (!(top < cutAt && bottom > cutAt)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            double contentTop = top + pad[2];
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
            for (int k = 0; k < list.size(); k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    // The cell keeps its bottom padding below the last line on the page.
                    // A line taller than a page is cut through instead.
                    if (pageHeight > 0 && b - a > pageHeight) continue;
                    if (a < cutAt && b > cutAt - pad[3] && a > from + 1) {
                        cutAt = a;
                    }
                }
                // Floating objects that would cross the cut start the next part, unless taller than a page.
                double paraTop = contentTop + anchors.get(k);
                for (ParagraphRenderer.FloatSpot s : ParagraphRenderer.floatSpots(ctx, list.get(k), paraTop, 0,
                        innerW)) {
                    if (!s.stacked && s.y <= top + pad[2] + 1) continue;
                    if (pageHeight > 0 && s.height > pageHeight) continue;
                    if (s.y < cutAt && s.y + s.height > cutAt && s.y > from + 1) {
                        cutAt = s.y;
                    }
                }
            }
        }
        return cutAt > from + 1 ? cutAt : limit;
    }

    /**
     * Draws the part of the table between sliceTop and sliceBottom (table coordinates)
     * with sliceTop at page position y.
     */
    public static void drawSlice(RenderContext ctx, Device dev, TableControl table, double x, double y,
            double sliceTop, double sliceBottom) {
        TableGeometry g = geometry(ctx, table);
        int rows = g.rowY.size() - 1;
        double total = g.rowY.back();
        sliceTop = Math.max(0.0, sliceTop);
        if (sliceBottom < 0 || sliceBottom > total) {
            sliceBottom = total;
        }
        if (sliceBottom <= sliceTop) return;
        boolean partial = sliceTop > 0 || sliceBottom < total;
        double dy = y - sliceTop;
        double sliceH = sliceBottom - sliceTop;
        double width = g.colX.back();
        double borderSlack = 60; // keep border lines on the table's outer edges visible
        if (partial) {
            double top = sliceTop > 0 ? y : y - borderSlack;
            double bottom = sliceBottom < total ? y + sliceH : y + sliceH + borderSlack;
            dev.pushClip(x - borderSlack, top, width + 2 * borderSlack, bottom - top);
        }
        ArrayList<TableCell> visible = new ArrayList<>();
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, rows);
            int r1 = Math.min(c.row + c.rowSpan, rows);
            if (g.rowY.get(r1) <= sliceTop || g.rowY.get(r0) >= sliceBottom) continue;
            visible.add(c);
        }
        BoxFn box = (c, cx, cy, cw, ch) -> {
            int c0 = Math.min(c.col, g.colX.size() - 1);
            int c1 = Math.min(c.col + c.colSpan, g.colX.size() - 1);
            int r0 = Math.min(c.row, rows);
            int r1 = Math.min(c.row + c.rowSpan, rows);
            cx[0] = x + g.colX.get(c0);
            cw[0] = g.colX.get(c1) - g.colX.get(c0);
            cy[0] = dy + g.rowY.get(r0);
            ch[0] = g.rowY.get(r1) - g.rowY.get(r0);
        };
        for (TableCell c : visible) {
            BorderFill bf = ctx.borderFill(c.borderFillId);
            if (bf == null) continue;
            double[] cx = {0};
            double[] cy = {0};
            double[] cw = {0};
            double[] ch = {0};
            box.call(c, cx, cy, cw, ch);
            BorderPainter.fill(ctx, dev, bf, cx[0], cy[0], cw[0], ch[0]);
        }
        // Cell zones: their backgrounds cover the cells inside them.
        for (TableControl.Zone z : table.zones) {
            BorderFill bf = ctx.borderFill(z.borderFillId);
            if (bf == null) continue;
            for (TableCell c : visible) {
                if (c.row < z.row0 || c.col < z.col0 || c.row + c.rowSpan - 1 > z.row1 || c.col + c.colSpan
                        - 1 > z.col1) {
                    continue;
                }
                double[] cx = {0};
                double[] cy = {0};
                double[] cw = {0};
                double[] ch = {0};
                box.call(c, cx, cy, cw, ch);
                BorderPainter.fill(ctx, dev, bf, cx[0], cy[0], cw[0], ch[0]);
            }
        }
        for (TableCell c : visible) {
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            double[] cx = {0};
            double[] cy = {0};
            double[] cw = {0};
            double[] ch = {0};
            box.call(c, cx, cy, cw, ch);
            int[] pad = padding(table, c);
            double innerW = Math.max(0.0, cw[0] - pad[0] - pad[1]);
            double innerH = ch[0] - pad[2] - pad[3];
            // Pictures placed above and below the text count too: a cell holding one taller than
            // the cell starts it at the top.
            double contentH = Math.max(ParagraphRenderer.listHeight(ctx, list, innerW),
                    ParagraphRenderer.floatExtent(ctx, list, innerW));
            double top = cy[0] + pad[2];
            if (contentH < innerH) {
                if (c.vertAlign == 1) {
                    top += (innerH - contentH) / 2;
                } else if (c.vertAlign == 2) {
                    top += innerH - contentH;
                }
            }
            dev.pushClip(cx[0], cy[0], cw[0], ch[0]);
            ParagraphRenderer.drawList(ctx, dev, list, cx[0] + pad[0], top, innerW);
            dev.popClip();
        }
        for (TableCell c : visible) {
            BorderFill bf = ctx.borderFill(c.borderFillId);
            if (bf == null) continue;
            double[] cx = {0};
            double[] cy = {0};
            double[] cw = {0};
            double[] ch = {0};
            box.call(c, cx, cy, cw, ch);
            BorderPainter.borders(dev, bf, cx[0], cy[0], cw[0], ch[0]);
        }
        if (partial) {
            dev.popClip();
        }
    }

    private TableRenderer() {}
}
