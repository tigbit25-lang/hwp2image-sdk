// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.model.BorderFill;
import hwpimg.model.Caption;
import hwpimg.model.Control;
import hwpimg.model.Document;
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
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] 표 배치 계산, 쪽 경계에서 자를 위치 계산, 표 그리기.
 *
 * Draws a table: column and row boundaries are solved from the cell sizes,
 * then cell backgrounds, cell paragraphs (with vertical alignment) and
 * borders. A range of rows can be drawn on its own for tables split across
 * pages.
 */
public final class TableRenderer {
    // [한글] 줄 아래 자리가 칸 아래 여백보다 이만큼 더 있어도 저장된 배치를 따른다.
    // Room beyond the bottom padding within which the stored layout still decides.
    private static final double TIGHT_SLACK = 100;

    private interface LowestAboveFn {
        double call(int at);
    }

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
                        double v = b[0].get(a) + sizes.get(i);
                        // [한글] 옛 높이가 남은 걸친 칸은 아래 경계를 이미 정한 위쪽 경계보다 위로 올리지 않는다
                        // (한 행짜리 칸의 높이를 지킨다, C++ solve 와 같음)
                        if (spans.get(i) > 1) {
                            for (int k = 0; k < e; k++) {
                                if (known[0].get(k)) v = Math.max(v, b[0].get(k));
                            }
                        }
                        b[0].set(e, v);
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
        // [한글] 칸들이 저장한 높이가 서로 맞지 않으면(같은 행 구간을 지나는 두 열의 칸 높이 합이 다름) 위에서는
        // 먼저 만난 칸이 경계를 정해 다른 열의 칸이 저장 높이보다 작아질 수 있다. 행의 경계를 모든 칸이 자기
        // 저장 높이를 갖도록 내려 잡은 결과가 표의 저장 높이와 같으면, 한컴 2024도 그렇게 배치한 것이므로
        // 그 경계를 쓴다 (C++ TableRenderer::solve 와 같음). 표 높이와 다르면 원래 경계를 둔다.
        // 열도 같다: 모든 칸이 자기 폭을 갖도록 오른쪽으로 민 끝 경계가 표 폭과 같으면 그 경계를 쓴다.
        // Inconsistent stored cell heights: when pushing every boundary down far enough for each cell
        // to get its stored height gives exactly the table's stored height, use those boundaries.
        // Columns likewise, against the table's width.
        // [한글] 표가 쪽을 넘어가 저장 높이가 첫 쪽 조각 높이뿐인 경우(저장 높이 < 행 높이 합)도 같은 방법으로
        // 내려 잡아 본다. 내려 잡은 뒤에도 표의 저장 높이가 어느 행 경계와 같으면(첫 조각 경계가 그대로면)
        // 한컴 2024도 걸친 칸의 저장 높이를 지켜 그 아래 행들을 늘린 것이므로 그 경계를 쓴다 (C++ 와 같음).
        // A table split over pages stores only its first part's height: when pushing keeps that height
        // on a row boundary, the spanning cells below it keep their stored heights.
        final boolean partStored = total > 0 && b[0].get(count) > total + 1;
        if (total > 0 && (b[0].get(count) < total - 1 || partStored)) {
            DoubleList pushed = new DoubleList(count + 1, 0.0);
            for (int i = 0; i <= count; i++) {
                pushed.set(i, b[0].get(i));
            }
            for (int e = 1; e <= count; e++) {
                double need = pushed.get(e);
                for (int i = 0; i < starts.size(); i++) {
                    if (sizes.get(i) <= 0 || starts.get(i) < 0 || starts.get(i) + spans.get(i) != e) {
                        continue;
                    }
                    need = Math.max(need, pushed.get(starts.get(i)) + sizes.get(i));
                }
                double d = need - pushed.get(e);
                if (d > 1) {
                    for (int k = e; k <= count; k++) {
                        pushed.set(k, pushed.get(k) + d);
                    }
                }
            }
            boolean keepsPart = false;
            for (int i = 0; i <= count && partStored; i++) keepsPart = keepsPart || Math.abs(pushed.get(i) - total) <= 1;
            if (Math.abs(pushed.get(count) - total) <= 1 || keepsPart) {
                b[0] = pushed;
            }
        }
        // [한글] 안쪽 경계가 서로 어긋난 칸들도 같다: 앞에서부터 모든 칸이 자기 저장 크기를
        // 갖도록 경계를 잡은 끝이 표 크기와 같으면 그 경계를 쓴다 (한컴 2024: 과세 서식처럼 행마다 열을 다르게 나눈 표).
        // The same for conflicting inner boundaries: placing each boundary just far
        // enough for every cell to get its stored size, if that ends at the table's size.
        if (total > 0) {
            DoubleList least = new DoubleList(count + 1, 0.0);
            ArrayList<IntList> endingAt = new ArrayList<>();
            for (int e = 0; e <= count; e++) endingAt.add(new IntList());
            for (int i = 0; i < starts.size(); i++) {
                int e = starts.get(i) + spans.get(i);
                if (sizes.get(i) > 0 && starts.get(i) >= 0 && spans.get(i) > 0 && e <= count) endingAt.get(e).add(i);
            }
            boolean usable = true;
            for (int e = 1; e < least.size() && usable; e++) {
                least.set(e, least.get(e - 1));
                IntList ending = endingAt.get(e);
                for (int q = 0; q < ending.size(); q++) {
                    int i = ending.get(q);
                    least.set(e, Math.max(least.get(e), least.get(starts.get(i)) + sizes.get(i)));
                }
                usable = !ending.isEmpty();
            }
            // (끝 경계가 지금과 같을 때도: 안쪽 경계만 달라진다. / Also when the end stays where it is.)
            // (저장 값의 반올림 차이로 표 크기와 0.2pt 까지는 어긋날 수 있다. / Rounding leaves up to 0.2 pt.)
            if (usable && (Math.abs(least.back() - total) <= 20 || Math.abs(least.back() - b[0].back()) <= 1)) b[0] = least;
        }
        return b[0];
    }

    /**
     * [한글] 글이 세로쓰기로 그려지는 칸인지 (개체를 품은 칸은 가로로 그린다).
     * Whether a cell's text is drawn vertically (cells holding objects are drawn horizontally).
     */
    private static boolean verticalCell(TableCell cell, ArrayList<Paragraph> list) {
        if (cell.textDirection == 0) return false;
        for (Paragraph p : list) {
            for (Control c : p.controls) {
                if (Document.isObjectKind(c.kind())) return false;
            }
        }
        return true;
    }

    /**
     * [한글] 행 높이를 정할 때 쓰는 칸 글의 높이. 세로쓰기 칸은 글이 칸 높이에 맞춰 놓이므로 행을 키우지 않는다.
     * Text height of a cell for its row: vertical text fits the cell's height and does not grow it.
     */
    private static double textHeight(RenderContext ctx, TableCell cell, ArrayList<Paragraph> list, double width) {
        return verticalCell(cell, list) ? 0 : ParagraphRenderer.listHeight(ctx, list, width);
    }

    /**
     * [한글] 칸 배경의 가장자리를 화소 경계에 맞춘다. 화소 중간에서 맞닿은 두 배경은 경계 화소가 둘 다 옅게 칠해져
     * 같은 색 칸 사이에 흰 실금이 보인다 (C++ drawSlice 의 fillCell).
     * Cell backgrounds end on pixel edges.
     */
    private static void fillCell(RenderContext ctx, Device dev, BorderFill bf, double cx, double cy, double cw, double ch) {
        double x0 = dev.snap(cx);
        double x1 = dev.snap(cx + cw);
        double y0 = dev.snap(cy);
        double y1 = dev.snap(cy + ch);
        boolean wide = x1 > x0; // 한 화소보다 좁은 칸은 그대로 옅게 칠한다
        boolean tall = y1 > y0;
        BorderPainter.fill(ctx, dev, bf, wide ? x0 : cx, tall ? y0 : cy, wide ? x1 - x0 : cw, tall ? y1 - y0 : ch);
    }

    /**
     * [한글] 쪽에서 나뉘는 표가 조각마다 비우는 아래 캡션의 자리 (캡션 높이 + 간격).
     * Room each part of a split table leaves for a caption below it.
     */
    public static double captionRoom(RenderContext ctx, TableControl table) {
        Caption cap = table.caption;
        if (table.pageBreak != 2 || cap.side != 3 || cap.list < 0 || cap.list >= table.lists.size()) return 0;
        return ParagraphRenderer.listHeight(ctx, table.lists.get(cap.list), table.placement.width) + cap.gap;
    }

    /** Cell padding (the table's when the cell has none). */
    public static int[] padding(TableControl table, TableCell cell) {
        int[] pad = cell.padding;
        // [한글] 칸 여백이 모두 0이면 표 안쪽 여백을 쓴다. 단, 칸 자체 여백을 쓴다고 표시한 칸(hasMargin="1")은
        // 0 여백을 그대로 쓴다 (C++ TableRenderer::padding 과 같음).
        if (pad[0] == 0 && pad[1] == 0 && pad[2] == 0 && pad[3] == 0 && !cell.ownMargins) {
            pad = table.padding;
        }
        return pad;
    }

    /** [한글] 글 없이 개체 문자(와 공백)만 있는 문단인지 (칸 속 표를 감싸는 문단). */
    private static boolean onlyObjects(Paragraph para) {
        boolean any = false;
        for (int k = 0; k < para.text.length(); k++) {
            char ch = para.text.charAt(k);
            if (ch == Document.OBJECT_CHAR) {
                any = true;
            } else if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') return false;
        }
        return any;
    }

    // [한글] 행 높이를 정할 때 세는 칸 속 개체. An object of a cell that counts for its row's height.
    private static boolean holdsInCell(Control c, boolean all) {
        if (!Document.isObjectKind(c.kind())) return false;
        ObjectPlacement pl = LineLayout.placementOf(c);
        return pl != null && !pl.treatAsChar() && pl.vertRelTo() == 2 && (all || pl.flowWithText());
    }

    // [한글] 칸 안의 문단 기준 개체(표, 그림, 도형)가 닿는 아래 끝. 한컴은 '쪽 영역 안으로 제한'한 개체를 배치 방법(어울림, 위아래,
    // 글 앞, 글 뒤)과 관계없이 칸에 담는다: 저장된 칸 높이가 작아도 행이 개체에 맞춰 커진다 (71352의 한컴 2024 PDF: 칸 속 표가
    // 잘리지 않고 다음 쪽으로 이어진다). `all` 이면 제한하지 않은 개체도 센다 (행을 줄일 때만).
    // How far the objects anchored to a cell's paragraphs reach. Hancom keeps every object restricted to the page body inside
    // its cell, whatever its wrapping: the row grows to hold it even when the stored cell height is smaller. `all` also counts
    // objects without that restriction (used only to limit shrinking).
    private static double heldExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width, boolean all) {
        boolean any = false;
        for (Paragraph p : paras) {
            for (Control c : p.controls) {
                any = any || holdsInCell(c, all);
            }
        }
        if (!any) return 0;
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, paras, width, null);
        DoubleList anchors = ParagraphRenderer.floatTops(ctx, paras, width, tops);
        double bottom = 0;
        for (int k = 0; k < paras.size(); k++) {
            for (Control c : paras.get(k).controls) {
                if (!holdsInCell(c, all)) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                double h = pl.height;
                if (c.kind() == ControlKind.TABLE) {
                    h = Math.max(h, geometry(ctx, (TableControl) c).rowY.back());
                }
                // [한글] 개체 위나 아래에 달린 캡션도 칸 안에 담는다 (간장 기증자 보고서 24쪽의 한컴 PDF).
                // A caption above or below the object takes room in the cell too.
                h += ParagraphRenderer.captionHeight(ctx, c);
                // [한글] 칸 속 개체는 칸 위 끝보다 위로 나가지 않는다 (ParagraphRenderer.floatSpots 의 listTop).
                bottom = Math.max(bottom, Math.max(0.0, anchors.get(k) + pl.vertOffset + pl.outerMargin[2]) + h
                        + pl.outerMargin[3]);
            }
        }
        return bottom;
    }

    // [한글] 표의 y 위치에 걸친 행이 글만 담은(칸 안에 개체 없음) 한 쪽보다 짧은 행이면 그 행의 위
    // 경계, 아니면 -1. 칸 속 표를 쪽 끝에서 자를 때 쓴다 (TableRenderer.cut).
    // Top of the row crossing `y` when every cell covering it holds only text and the row is shorter
    // than a page; -1 otherwise.
    // [한글] y 에 걸친 칸 가운데 가운데·아래 정렬로 내용이 칸 위에서 떨어져 그려지는 칸이 있는가.
    // Whether a cell crossing y has its content lowered by middle or bottom alignment.
    public static boolean alignedCellAt(RenderContext ctx, TableControl table, double y) {
        TableGeometry g = geometry(ctx, table);
        int nRows = g.rowY.size() - 1;
        int nCols = g.colX.size() - 1;
        for (TableCell c : table.cells) {
            if (c.vertAlign == 0) continue;
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double top = g.rowY.get(r0);
            double bottom = g.rowY.get(r1);
            if (!(top < y && bottom > y)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            double innerH = bottom - top - pad[2] - pad[3];
            if (ParagraphRenderer.listHeight(ctx, table.lists.get(c.listIndex), innerW) < innerH - 1) return true;
        }
        return false;
    }

    /**
     * [한글] y 에 칸 속 줄(위쪽 정렬 기준 자리)이 걸치는 칸이 있는가. 한 쪽보다 높은 줄은 세지 않는다.
     * Whether a line of some cell (at its top-aligned place) crosses y.
     */
    public static boolean lineCrosses(RenderContext ctx, TableControl table, double y) {
        TableGeometry g = geometry(ctx, table);
        int nRows = g.rowY.size() - 1;
        int nCols = g.colX.size() - 1;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            if (!(g.rowY.get(r0) < y && g.rowY.get(r1) > y)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            double contentTop = g.rowY.get(r0) + pad[2];
            for (int k = 0; k < list.size(); k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (b - a >= ctx.bodyHeight) continue;
                    if (a < y - 0.5 && b > y + 0.5) return true;
                }
            }
        }
        return false;
    }

    // [한글] 표의 y 위치에 걸친 행이 글과 글자처럼 놓인 그림만 담은(칸 안에 다른 개체 없음) 한 쪽보다 짧은 행이면 그 행의 위
    // 경계, 아니면 -1. 칸 속 표를 쪽 끝에서 자를 때 쓴다 (TableRenderer.cut).
    // Top of the row crossing `y` when every cell covering it holds only text and inline pictures and the row is shorter
    // than a page; -1 otherwise.
    private static double textRowTop(RenderContext ctx, TableControl table, double y, double pageHeight) {
        TableGeometry g = geometry(ctx, table);
        int nRows = g.rowY.size() - 1;
        int next = Lists.upperBound(g.rowY, y);
        if (next == 0 || next == g.rowY.size()) return -1;
        double top = g.rowY.get(next - 1);
        double bottom = g.rowY.get(next);
        if (bottom - top >= pageHeight) return -1;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            if (!(g.rowY.get(r0) < y && g.rowY.get(r1) > y)) continue;
            if (g.rowY.get(r1) - g.rowY.get(r0) >= pageHeight) return -1;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            for (Paragraph p : table.lists.get(c.listIndex)) {
                for (Control k : p.controls) {
                    final ObjectPlacement pl = LineLayout.placementOf(k);
                    if (pl == null) continue;
                    // [한글] 글자처럼 놓인 그림은 글줄과 같다: 그림을 가로질러 자르지 않는다 (n088 18쪽).
                    // An inline picture is a line like any other and is not cut through.
                    if (pl.treatAsChar() && (k.kind() == ControlKind.PICTURE || k.kind() == ControlKind.SHAPE)) continue;
                    return -1;
                }
            }
            // [한글] 여러 행에 걸친 칸(소기능 이름 등)은 그 칸 맨 위까지 올리지 않는다. 한컴 2024는 걸친 칸을
            // 나누고 자르는 위치에 걸친 행의 위 경계에서 자른다.
            // A cell spanning several rows does not move the cut to its own top: Hancom splits it.
            if (r1 - r0 > 1) continue;
            top = Math.min(top, g.rowY.get(r0));
        }
        return top;
    }

    /**
     * Boundaries from the stored cell sizes; rows grow where a cell's text needs more height.
     * Cached per table in the context.
     */
    /**
     * [한글] 행 r 을 덮는 칸들에 저장된 줄 배치가 그 행이 쪽에 나뉘어 저장되었음을 보이는지. 쪽이 바뀌면 칸의
     * 줄 세로 위치가 다시 0 근처에서 시작하므로, 한 칸 안에서 다음 줄의 세로 위치가 앞 줄보다 작아지면 나뉜 것이다.
     * 저장된 줄 배치가 하나도 없으면 알 수 없으므로 나뉜 것으로 친다 (예전 규칙 그대로).
     * Whether the stored lines of the cells covering row r show it was saved split across pages.
     */
    public static boolean rowSavedSplit(TableControl table, int r) {
        boolean anyLines = false;
        for (TableCell c : table.cells) {
            if (c.row > r || c.row + c.rowSpan <= r) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            int prev = -1;
            for (Paragraph para : table.lists.get(c.listIndex)) {
                for (LineSeg seg : para.lineSegs) {
                    anyLines = true;
                    if (seg.vertPos < prev) return true;
                    prev = seg.vertPos;
                }
            }
        }
        return !anyLines;
    }

    /** [한글] 칸 문단 가운데 저장된 줄 배치(LineSeg)가 있는 것이 하나라도 있는지. */
    public static boolean hasStoredLines(TableControl table) {
        for (TableCell c : table.cells) {
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            for (Paragraph para : table.lists.get(c.listIndex)) {
                if (!para.lineSegs.isEmpty()) return true;
            }
        }
        return false;
    }

    /**
     * [한글] 줄을 직접 나눈 문단에서 글자처럼 놓인 표의 높이. 칸에도 저장된 줄 배치가 없으면 표의 저장 높이는 낡은 값이라
     * 행 높이 합을 쓴다.
     * Height of a table set as a character in a line broken here. Without stored lines in its cells the
     * table's stored height is stale and the sum of its rows counts.
     */
    public static double inlineHeight(RenderContext ctx, TableControl table) {
        double rows = geometry(ctx, table).rowY.back();
        return hasStoredLines(table) ? Math.max(table.placement.height, rows) : rows;
    }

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
        // A row is as tall as the tallest one-row cell in it: cells of one row may store different
        // heights (one 100 shorter than the others), and taking the first would shrink the row.
        // [한글] 한 행의 한 행짜리 칸들이 서로 다른 높이를 저장한 경우(한 칸만 100 작게 저장 등)
        // 한컴 2024처럼 가장 큰 높이를 행 높이로 쓴다. 처음 만난 칸의 높이를 쓰면 행이 줄어 쪽마다
        // 행이 더 들어간다.
        {
            Map<Integer, Integer> tallest = new TreeMap<>();
            for (int i = 0; i < rs.size(); i++) {
                if (rsp.get(i) == 1 && rh.get(i) > 0) {
                    tallest.put(rs.get(i), Math.max(tallest.getOrDefault(rs.get(i), 0), rh.get(i)));
                }
            }
            for (int i = 0; i < rs.size(); i++) {
                if (rsp.get(i) == 1 && rh.get(i) > 0) {
                    rh.set(i, tallest.getOrDefault(rs.get(i), 0));
                }
            }
        }
        TableGeometry g = new TableGeometry();
        g.colX = solve(Math.max(1, cols), cs, csp, cw, table.placement.width, null);
        // [한글] 표 폭보다 좁게 저장된 행의 칸이 끝 열 경계를 먼저 정해 마지막 열이 좁아졌으면, 표 전체 폭에
        // 걸친 칸과 마지막 열에서 끝나는 칸이 함께 표 폭을 가리킬 때 끝 경계를 표 폭으로 되돌린다 (한컴 2024는
        // 표 폭을 따른다; 마지막 열이 좁으면 칸 글이 잘린다).
        // A narrower row that set the end boundary first: when a cell spanning the whole table and a
        // cell ending at the last column both give the table's width, the end boundary takes it.
        if (cols > 1 && g.colX.size() == cols + 1 && table.placement.width > 0
                && Math.abs(g.colX.back() - table.placement.width) > 1) {
            boolean whole = false;
            boolean last = false;
            for (int i = 0; i < cs.size(); i++) {
                if (cs.get(i) == 0 && csp.get(i) == cols && Math.abs(cw.get(i) - table.placement.width) <= 1) {
                    whole = true;
                }
                if (csp.get(i) < cols && cs.get(i) + csp.get(i) == cols && cs.get(i) > 0
                        && Math.abs(g.colX.get(cs.get(i)) + cw.get(i) - table.placement.width) <= 1) {
                    last = true;
                }
            }
            if (whole && last && g.colX.get(cols - 1) < table.placement.width) {
                g.colX.set(g.colX.size() - 1, table.placement.width);
            }
        }
        // [한글] 칸 폭을 다 더해도 표 폭에 조금(1% 이내) 모자라면 마지막 열이 표 폭까지 늘어난다 (한컴 2024).
        // Columns that fall slightly short of the table's width: the last one reaches it.
        if (cols > 1 && table.placement.width > g.colX.back()
                && table.placement.width - g.colX.back() <= table.placement.width * 0.01) {
            g.colX.set(g.colX.size() - 1, table.placement.width);
        }
        IntList emptyRows = new IntList();
        g.rowY = solve(Math.max(1, rows), rs, rsp, rh, table.placement.height, emptyRows);
        final double storedRows = g.rowY.back(); // 저장된 칸 높이로 정한 행 높이의 합
        // Grow rows whose text does not fit (stored heights can be stale); single-row cells first.
        int nRows = g.rowY.size() - 1;
        int nCols = g.colX.size() - 1;
        // [한글] 여러 행에 걸친 칸은 적게 걸친 칸부터 본다. 많이 걸친 칸을 먼저 키우면, 그 안의 적게 걸친 칸이 나중에
        // 다른 행을 또 키워서 표가 필요한 것보다 커진다 (한컴 2024는 겹쳐 키우지 않는다).
        // Cells spanning fewer rows come first, so that the growth they cause also serves the cells
        // spanning more rows around them.
        final ArrayList<Integer> growOrder = new ArrayList<>();
        // [한글] '크기 고정'한 표는 저장된 행 높이를 지킨다: 글이 넘쳐도 행을 키우지 않는다 (m068의 한컴 2024 PDF).
        // A table with a protected size keeps its stored row heights even when the text runs over.
        final boolean keepRows = table.placement.sizeProtected() && emptyRows.isEmpty() && storedRows > 0
                && Math.abs(storedRows - table.placement.height) <= 1;
        g.keptRows = keepRows;
        for (int i = 0; i < table.cells.size() && !keepRows; i++) growOrder.add(i);
        growOrder.sort((a, b) -> Integer.compare(table.cells.get(a).rowSpan, table.cells.get(b).rowSpan)); // 안정 정렬
        for (int pass = 0; pass < 2; pass++) {
            for (int cellIndex : growOrder) {
                TableCell c = table.cells.get(cellIndex);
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
                double need = Math.max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW, false))
                        + pad[2] + pad[3];
                double have = g.rowY.get(r1) - g.rowY.get(r0);
                // [한글] 여러 행에 걸친 칸(둘째 단계)의 저장 높이가 그 행들보다 크면 마지막 행이 나머지를 갖는다. 이렇게 더한 높이는
                // 쪽에서 나뉠 때 다시 줄일 수 있어 따로 적어 둔다 (settleSpans).
                // A spanning cell (second pass) stored taller than its rows gives the rest to its last row.
                double spare = 0;
                if (pass == 1 && c.height > Math.max(need, have) + 1) {
                    spare = c.height - Math.max(need, have);
                    need = c.height;
                }
                if (need > have + 1) {
                    double extra = need - have;
                    for (int r = r1; r <= nRows; r++) {
                        g.rowY.a[r] += extra;
                    }
                    if (spare > 0) {
                        if (g.spare.size() < nRows) g.spare.resize(nRows, 0.0);
                        g.spare.set(r1 - 1, g.spare.get(r1 - 1) + spare);
                    }
                }
            }
        }
        // [한글] 여러 행에 걸친 칸의 저장 높이를 맞추느라 어떤 행이 자기 칸들보다 크게 잡혔는데, 위의
        // 단계에서 그 칸이 걸친 다른 행들이 내용 때문에 커졌다면, 그 행은 커진 만큼 다시 줄인다.
        // (저장된 행 높이가 옛 여백 기준이라 한컴 2024가 행을 다시 키우면, 걸친 칸의 저장 높이는 이미
        // 채워지므로 마지막 행에 몰린 여분이 남을 이유가 없다.) 줄이는 양은 그 행을 지나는 모든 걸친 칸이
        // 저장 높이와 내용 높이를 여전히 채우는 범위로 제한한다.
        // A row made taller than its own cells only to reach a spanning cell's stored height gives the
        // extra back once the other rows of the span grew with their text.
        {
            DoubleList own = new DoubleList(nRows, -1.0);
            DoubleList ownText = new DoubleList(nRows, 0.0);  // 한 행짜리 칸 전부의 내용 높이
            DoubleList spanNeed = new DoubleList(table.cells.size(), 0.0);
            DoubleList spanText = new DoubleList(table.cells.size(), 0.0);  // 저장 높이를 빼고 내용만으로 본 높이
            for (int i = 0; i < table.cells.size(); i++) {
                TableCell c = table.cells.get(i);
                int r0 = Math.min(c.row, nRows);
                int r1 = Math.min(c.row + c.rowSpan, nRows);
                if (r1 <= r0) continue;
                double need = c.height;
                if (c.listIndex >= 0 && c.listIndex < table.lists.size()) {
                    int[] pad = padding(table, c);
                    int c0 = Math.min(c.col, nCols);
                    int c1 = Math.min(c.col + c.colSpan, nCols);
                    double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                    ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                    spanText.set(i, Math.max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW, false)) + pad[2] + pad[3]);
                    need = Math.max(need, spanText.get(i));
                }
                spanNeed.set(i, need);
                if (r1 - r0 == 1 && c.height > 0) {
                    own.set(r0, Math.max(own.get(r0), need));
                }
                if (r1 - r0 == 1) ownText.set(r0, Math.max(ownText.get(r0), need));
            }
            // [한글] 높이를 저장한 칸이 있는 행이면, 높이가 0이나 음수로 저장된 같은 행의 한 행짜리 칸도 내용 높이만큼은
            // 행 높이로 친다. 그렇지 않으면 그 칸의 마지막 줄이 줄어든 행 아래로 잘려 어느 쪽에도 보이지 않는다
            // (한컴 2024는 그 칸의 글을 모두 보인다).
            // A row with a stored height also keeps the text height of its one-row cells stored with
            // zero or negative heights; otherwise their last line is cut below the shrunk row.
            for (int r = 0; r < nRows; r++) {
                if (own.get(r) >= 0) own.set(r, Math.max(own.get(r), ownText.get(r)));
            }
            for (int r = nRows - 1; r >= 0; r--) {
                // [한글] 걸친 칸만 있는 행은 걸친 칸들이 채워지는 데까지 줄인다 (m008 9쪽의 한컴 2024 PDF).
                // A row with spanning cells only shrinks as far as those cells stay filled.
                if (own.get(r) < 0 && ownText.get(r) > 0) continue;
                double h = g.rowY.get(r + 1) - g.rowY.get(r);
                double excess = h - Math.max(0.0, own.get(r));
                if (excess <= 1) continue;
                double allowed = excess;
                boolean spanned = false;
                for (int i = 0; i < table.cells.size(); i++) {
                    TableCell c = table.cells.get(i);
                    int r0 = Math.min(c.row, nRows);
                    int r1 = Math.min(c.row + c.rowSpan, nRows);
                    if (r1 - r0 <= 1 || r0 > r || r1 <= r) continue;
                    spanned = true;
                    double sum = g.rowY.get(r1) - g.rowY.get(r0);
                    allowed = Math.min(allowed, sum - spanNeed.get(i));
                }
                if (!spanned || allowed <= 1) continue;
                for (int k = r + 1; k <= nRows; k++) {
                    g.rowY.a[k] -= allowed;
                }
                if (!g.spare.isEmpty()) g.spare.set(r, Math.max(0.0, g.spare.get(r) - allowed));
            }
            // [한글] 높이를 저장하지 않은 행이 섞여 있으면 그 아래 행의 저장 높이를 자리로 바꾸지 못하고 고르게 나눈다. 모든 행을
            // 저장 높이와 내용 높이 가운데 큰 값으로 잡은 합이 표의 저장 높이와 같으면 그 행 높이가 맞다 (한컴 2024).
            // With rows that store no height, the stored heights below them are lost to an even split. When
            // every row at the larger of its stored and its content height adds up to the table's height, use those.
            DoubleList natural = new DoubleList(nRows + 1, 0.0);
            final int[] unstored = new int[nRows + 1];  // 그 행 앞까지 높이 없는 행의 수
            boolean everyRow = true;
            for (int r = 0; r < nRows; r++) {
                unstored[r + 1] = unstored[r] + (own.get(r) < 0 ? 1 : 0);
                everyRow = everyRow && ownText.get(r) > 0;
                natural.set(r + 1, natural.get(r) + ownText.get(r));
            }
            // [한글] 높이 없는 행을 둘 이상 지나는 걸친 칸의 저장 높이는 그 행들을 넣기 전의 것이라 내용 높이만 채우면 된다
            // (한컴 2020 PDF: 62행 평가표). 그런 표는 다른 걸친 칸이 모자라면 마지막 행을 키운다.
            // The stored height of a cell spanning two or more rows without a height is stale: its text has to fit, no
            // more. In such a table the other spanning cells make their last row taller when they fall short.
            boolean anyStale = false;
            for (TableCell c : table.cells) {
                anyStale = anyStale || staleSpan(c, Math.min(c.row, nRows), Math.min(c.row + c.rowSpan, nRows), unstored);
            }
            for (int k = 0; k < table.cells.size() && everyRow; k++) {
                final int i = anyStale && !growOrder.isEmpty() ? growOrder.get(k) : k;
                TableCell c = table.cells.get(i);
                int r0 = Math.min(c.row, nRows);
                int r1 = Math.min(c.row + c.rowSpan, nRows);
                if (r1 <= r0) continue;
                final double more = (staleSpan(c, r0, r1, unstored) ? spanText.get(i) : spanNeed.get(i)) - (natural.get(r1) - natural.get(r0));
                if (more <= 1) continue;
                everyRow = anyStale;
                for (int r = r1; r <= nRows && anyStale; r++) natural.set(r, natural.get(r) + more);
            }
            // [한글] 쪽을 넘는 표는 첫 조각의 높이만 저장하므로 합을 견줄 수 없다. 높이 없는 행이 있고 합이 한 쪽보다 길면
            // 마찬가지로 저장 높이와 내용 높이 가운데 큰 값을 쓴다 (n061 449쪽의 한컴 2024 PDF).
            // A table crossing pages stores only its first part's height, so its sum cannot be compared.
            // [한글] 저장된 첫 조각의 높이가 어느 행의 끝과 맞아도 그 행 높이가 맞다 (71352 21쪽의 한컴 2024 PDF).
            // The stored height of the first part falling on the end of a row confirms the heights as well.
            boolean anyZero = false;
            for (TableCell c : table.cells) anyZero = anyZero || c.height <= 0;
            // (나누지 않는 표도 한 쪽보다 길면 나뉜다. / A table set not to split does split when it is longer than a page.)
            boolean split = (table.pageBreak == 2 || (natural.back() > ctx.bodyHeight && ctx.bodyHeight > 0)) && anyZero;
            boolean onRowEdge = false;
            for (int k = 0; k < natural.size(); k++) {
                onRowEdge = onRowEdge || Math.abs(natural.get(k) - table.placement.height) <= 1;
            }
            boolean crossesPages = split && ((natural.back() > ctx.bodyHeight && ctx.bodyHeight > 0
                    && table.placement.height <= ctx.bodyHeight)
                    || onRowEdge);
            if (!keepRows && everyRow && (crossesPages || Math.abs(natural.back() - table.placement.height) <= 1)) {
                g.rowY = natural;
            }
        }
        // [한글] 칸 안에서 쪽을 나누는 표(쪽 경계에서 셀 나눔)에서는, 옛 버전이 행을 여러 쪽에 나눠 놓을 때
        // 앞 쪽 끝에 남은 빈 자리까지 행 높이에 더해 저장한다. 한컴 2024는 이 높이를 쓰지 않고 내용으로
        // 행을 다시 잡으므로(편람류 문서의 쪽 위치로 확인), 그런 행은 내용이 필요한 높이로 줄인다.
        // 다음 경우만 해당한다: 행의 모든 칸이 한 행짜리이고 위쪽 정렬이며, 내용이 어느 정도 길고
        // (10000 HWPUNIT 이상), 남는 높이가 내용 높이를 넘지 않는다. 일부러 크게 잡은 빈 행이나
        // 서식용 작은 행, 가운데/아래 정렬 칸은 저장된 높이를 그대로 쓴다.
        // Tables that split inside cells: older versions saved a row that crossed a page with the
        // empty space left at the bottom of that page added to its height. Hancom 2024 lays such rows
        // out from their content, so a long top-aligned row of single-row cells whose extra height is
        // at most its content height shrinks to what its content needs.
        // 글자처럼 놓인 표의 저장 높이가 본문 한 쪽에 들어가면 행을 쪽에 나눠 저장한 일이 없으므로
        // 저장된 행 높이를 그대로 쓴다 (한컴 2024: 한 쪽짜리 그림 상자 표의 아래 행이 저장 높이를 지킨다).
        boolean fitsPage = table.placement.treatAsChar() && table.placement.height > 0 && table.placement.height <= ctx.bodyHeight;
        // [한글] 표 칸 안의 표는 저장된 행 높이를 그대로 쓴다 (한컴 2024: 칸 속 1행 표가 내용보다 큰 저장 높이를
        // 지킨다). 앞 쪽 끝 빈 자리를 더해 저장하는 일은 본문에서 쪽을 넘는 표에만 있다.
        // A table inside a cell keeps its stored row heights.
        boolean nestedKeep = ctx.nestedInCell(table);
        if (table.pageBreak == 2 && !fitsPage && !nestedKeep) {
            double minContent = 10000;
            for (int r = nRows - 1; r >= 0; r--) {
                double need = 0;
                boolean plain = true;
                boolean any = false;
                for (TableCell c : table.cells) {
                    int r0 = Math.min(c.row, nRows);
                    int r1 = Math.min(c.row + c.rowSpan, nRows);
                    if (r1 <= r || r0 > r) continue;
                    any = true;
                    if (r1 - r0 != 1 || c.vertAlign != 0 || c.listIndex < 0 || c.listIndex >= table.lists.size()) {
                        plain = false;
                        break;
                    }
                    int[] pad = padding(table, c);
                    int c0 = Math.min(c.col, nCols);
                    int c1 = Math.min(c.col + c.colSpan, nCols);
                    double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                    ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                    // [한글] 칸 속 문단 기준 개체(글 뒤·글 앞 포함)가 닿는 높이도 필요한 높이로 친다. 글 뒤 그림으로
                    // 만든 표지·순서도 칸은 저장된 높이를 지킨다 (한컴 2024).
                    // Objects behind or in front of the text count as needed height too.
                    need = Math.max(need, Math.max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW,
                            true)) + pad[2] + pad[3]);
                }
                if (!any || !plain || need < minContent) continue;
                double h = g.rowY.get(r + 1) - g.rowY.get(r);
                double excess = h - need;
                if (excess <= 1 || excess > need) continue;
                // [한글] 칸에 저장된 줄 배치가 있는데 어느 칸에서도 줄의 세로 위치가 되돌아가지 않으면(쪽 나눔 흔적
                // 없음) 이 행은 쪽에 나뉘어 저장된 적이 없다. 앞 쪽 끝 빈 자리가 더해졌을 리 없으므로 한컴 2024처럼
                // 저장된 높이를 지킨다 (내용 아래 빈 자리가 마지막 조각에 그려진다).
                // A row whose stored lines never restart at the top keeps its stored height.
                if (r == nRows - 1 || !rowSavedSplit(table, r)) continue;
                for (int k = r + 1; k <= nRows; k++) {
                    g.rowY.a[k] -= excess;
                }
            }
        }
        // [한글] 높이를 저장하지 않은 행(칸 높이가 모두 0)은 표 전체 높이에서 남는 만큼을 받는다.
        // 다른 행이 내용 때문에 커져 표가 저장된 높이보다 길어지면, 그 행은 늘어난 만큼 다시 줄인다
        // (자기 내용 높이 아래로는 줄이지 않는다). 그렇지 않으면 그림 표의 설명 행이 쪽 절반만큼 커진다.
        // Rows that store no height and took what the table's height left give back what other rows grew.
        int zeroRows = 0;
        for (int r = 0; r < nRows; r++) {
            boolean any = false;
            boolean allZero = true;
            for (TableCell c : table.cells) {
                if (c.row != r) continue;
                any = true;
                allZero = allZero && c.height <= 0;
            }
            if (any && allZero) {
                zeroRows++;
            }
        }
        // (높이 없는 행이 여러 개여도 같다. 각 행은 자기 내용 높이 아래로는 줄지 않는다.)
        if (emptyRows.isEmpty() && nRows > 1 && zeroRows >= 1 && g.rowY.back() > table.placement.height + 1) {
            double over = g.rowY.back() - table.placement.height;
            for (int r = nRows - 1; r >= 0 && over > 1; r--) {
                boolean zero = false;
                boolean other = false;
                double need = 0;
                for (TableCell c : table.cells) {
                    if (c.row != r) continue;
                    if (c.rowSpan != 1 || c.height > 0) {
                        other = true;
                        break;
                    }
                    zero = true;
                    if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                    int[] pad = padding(table, c);
                    int c0 = Math.min(c.col, nCols);
                    int c1 = Math.min(c.col + c.colSpan, nCols);
                    double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                    ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                    need = Math.max(need, Math.max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW,
                            false)) + pad[2] + pad[3]);
                }
                if (!zero || other) continue;
                // 다른 행의 칸이 이 행까지 걸쳐 있으면 건드리지 않는다.
                boolean spanned = false;
                for (TableCell c : table.cells) {
                    spanned = spanned || (c.row < r && c.row + c.rowSpan > r);
                }
                if (spanned) continue;
                double h = g.rowY.get(r + 1) - g.rowY.get(r);
                double cut = Math.min(over, h - need);
                if (cut <= 1) continue;
                for (int k = r + 1; k <= nRows; k++) {
                    g.rowY.a[k] -= cut;
                }
                over -= cut;
            }
        }
        // [한글] 저장된 칸 높이로 정한 행 높이의 합이 표의 저장 높이보다 크면(칸 높이가 옛 배치 그대로 남은 경우), 한컴
        // 2024는 표 높이에 맞게 마지막 행을 그 칸들의 내용 높이까지 줄인다. 한 행짜리 칸만 있고, 걸친 칸이나
        // 개체가 없는 행이어야 한다.
        // Stored rows that add up to more than the table's stored height (stale cell heights): the last
        // row, when taller than its content, shrinks until the table has its stored height.
        // 조금(표 높이의 5% 이하) 넘친 경우만, 개체 없이 글만 담은 행만 줄인다.
        // Only for a small excess (at most 5% of the height), and only rows holding text alone.
        // [한글] 표의 저장 높이가 저장된 칸 높이의 합보다 크면, 저장할 때 이미 내용으로 커진 행까지 넣어 잰 높이다. 행이
        // 내용으로 커진 합이 그 높이를 넘으면 한컴 2024는 마지막 행의 남는 자리에서 그만큼 줄여 저장 높이에 맞춘다.
        // A stored height above the sum of the stored rows already counts rows grown by their text:
        // what the grown rows add beyond it comes out of the last row's spare room.
        final boolean grownInside = storedRows < table.placement.height - 1 && table.placement.height <= ctx.bodyHeight;
        if (emptyRows.isEmpty() && nRows > 1 && !table.placement.treatAsChar() && table.placement.height > 0
                && ((storedRows > table.placement.height + 1
                        && storedRows - table.placement.height <= table.placement.height * 0.05) || grownInside)
                && g.rowY.back() > table.placement.height + 1) {
            // 내용 때문에 커진 만큼은 그대로 두고, 저장된 칸 높이가 표 높이를 넘은 만큼만 줄인다.
            double over = (grownInside ? g.rowY.back() : Math.min(g.rowY.back(), storedRows)) - table.placement.height;
            // 마지막 행만 줄인다 (한컴 2020은 위쪽의 큰 행은 줄이지 않고 표를 나눈다).
            // Only the last row (Hancom 2020 splits the table rather than shrink a taller row above).
            for (int r = nRows - 1; r >= nRows - 1 && over > 1; r--) {
                double need = 0;
                boolean any = false;
                boolean spanned = false;
                for (TableCell c : table.cells) {
                    int r0 = Math.min(c.row, nRows);
                    int r1 = Math.min(c.row + c.rowSpan, nRows);
                    if (r1 <= r || r0 > r) continue;
                    if (r1 - r0 != 1) {
                        spanned = true;
                        break;
                    }
                    any = true;
                    if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                    int[] pad = padding(table, c);
                    int c0 = Math.min(c.col, nCols);
                    int c1 = Math.min(c.col + c.colSpan, nCols);
                    double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                    ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                    for (Paragraph lp : list) {
                        for (Control k : lp.controls) {
                            spanned = spanned || LineLayout.placementOf(k) != null;
                        }
                    }
                    need = Math.max(need, textHeight(ctx, c, list, innerW) + pad[2] + pad[3]);
                }
                if (!any || spanned) continue;
                double h = g.rowY.get(r + 1) - g.rowY.get(r);
                double cut = Math.min(over, h - need);
                if (cut <= 1) continue;
                for (int k = r + 1; k <= nRows; k++) {
                    g.rowY.a[k] -= cut;
                }
                over -= cut;
            }
        }
        // A table of one row placed as a character whose own height is larger than the row stores
        // (the row grew with its text after the cell height was saved): the row takes the table's
        // height.
        // [한글] 칸 문단에 저장된 줄 배치가 하나도 없으면(다른 프로그램이 고쳐 쓴 문서) 표의 저장 높이는
        // 믿을 수 없다: 한컴도 칸 내용으로 행 높이를 다시 잰다. 그때는 표 높이로 늘리지 않는다.
        if (nRows == 1 && emptyRows.isEmpty() && table.placement.treatAsChar() && hasStoredLines(table)
                && table.placement.height > g.rowY.back() + 1) {
            g.rowY.set(g.rowY.size() - 1, table.placement.height);
        }
        // [한글] 글자처럼 취급한 여러 행 표의 저장 높이가 행 높이 합보다 크면 행들을 같은 비율로 늘린다 (C++ 와 같음).
        // A multi-row character table taller than its rows: the rows grow in proportion.
        if (nRows > 1 && emptyRows.isEmpty() && table.placement.treatAsChar() && hasStoredLines(table)
                && table.placement.height > g.rowY.back() + 1 && g.rowY.back() > 0) {
            // [한글] 여러 행에 걸친 칸의 저장 높이가 그 행들의 합보다 크면, 모자란 만큼을 먼저 걸친 마지막 행이 갖는다.
            // A spanning cell that stores more than its rows add up to: its last row takes the difference first.
            for (int cellIndex : growOrder) {
                TableCell c = table.cells.get(cellIndex);
                int r0 = Math.min(c.row, nRows);
                int r1 = Math.min(c.row + c.rowSpan, nRows);
                if (r1 - r0 < 2) continue;
                double have = g.rowY.get(r1) - g.rowY.get(r0);
                double extra = Math.min(c.height - have, table.placement.height - g.rowY.back());
                if (extra <= 1) continue;
                for (int r = r1; r <= nRows; r++) g.rowY.a[r] += extra;
            }
            double scale = table.placement.height / g.rowY.back();
            for (int i = 1; i < g.rowY.size(); i++) g.rowY.set(i, g.rowY.get(i) * scale);
        }
        // Rows that store no height share what the table's height leaves.
        double left = table.placement.height - g.rowY.back();
        if (!emptyRows.isEmpty() && left > 1) {
            double each = left / (double) emptyRows.size();
            DoubleList add = new DoubleList(g.rowY.size(), 0.0);
            for (int k2 = 0; k2 < emptyRows.size(); k2++) {
                int r = emptyRows.get(k2);
                for (int i = r + 1; i < add.size(); i++) {
                    add.a[i] += each;
                }
            }
            for (int i = 0; i < add.size(); i++) {
                g.rowY.a[i] += add.get(i);
            }
        }
        // [한글] 그림만 담은 한 행짜리 표가 쪽 끝에서 나뉘어 저장되면, 저장된 칸 높이에는 앞 쪽에 남긴 빈 자리까지 들어 있다. 그림이 다음
        // 쪽에 통째로 놓이면 행은 그림과 캡션의 높이다 (간장 기증자 보고서 24쪽의 한컴 PDF와 저장된 줄 위치).
        // A one-row table holding only a picture, saved split at the page's end, stores a cell height that includes the empty room left
        // on the first page: the row takes the height of the picture and its caption.
        if (nRows == 1 && table.cells.size() == 1 && table.pageBreak == 2 && !table.placement.treatAsChar()
                && table.placement.height > 0 && table.placement.height < g.rowY.back() - 1000
                && ctx.bodyHeight > 0) {
            TableCell c = table.cells.get(0);
            if (c.listIndex >= 0 && c.listIndex < table.lists.size()) {
                ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                int[] pad = padding(table, c);
                double innerW = Math.max(0.0, g.colX.back() - g.colX.get(0) - pad[0] - pad[1]);
                boolean picture = list.size() == 1 && onlyObjects(list.get(0)) && list.get(0).controls.size() == 1
                        && list.get(0).controls.get(0).kind() != ControlKind.TABLE;
                double held = picture ? heldExtent(ctx, list, innerW, false) : 0;
                double need = held + pad[2] + pad[3];
                if (held > table.placement.height && need < g.rowY.back() - 1 && need <= ctx.bodyHeight) {
                    g.rowY.set(g.rowY.size() - 1, need);
                }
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
    /** 행 경계 y 를 여러 행을 합친 칸이 가로지르는지. Whether a cell spanning rows crosses boundary y. */
    private static boolean crossedBySpan(TableControl table, TableGeometry g, double y) {
        int rows = g.rowY.size() - 1;
        for (TableCell c : table.cells) {
            if (c.rowSpan <= 1) continue;
            int r0 = Math.min(c.row, rows);
            int r1 = Math.min(c.row + c.rowSpan, rows);
            if (g.rowY.get(r0) < y - 1 && g.rowY.get(r1) > y + 1) return true;
        }
        return false;
    }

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
        // [한글] 행 단위로 나누는 표(셀 단위 나눔이 아닌 표)는 여러 행을 합친 칸 안에서 자르지 않는다.
        // 자르는 행 경계를 합친 칸이 가로지르면, 그보다 위에서 어떤 합친 칸도 가로지르지 않는 마지막 행
        // 경계로 올린다 (합친 칸은 통째로 다음 쪽으로 간다). 그런 경계가 조각 시작보다 위에 없으면
        // (합친 칸이 쪽보다 길면) 원래 경계에서 자른다. 한컴 2024와 같다.
        // Tables split at row boundaries never cut through a cell that spans rows.
        if (best > from && table.pageBreak == 1 && !hugeNext && crossedBySpan(table, g, best)) {
            for (int r = g.rowY.size() - 1; r >= 0; r--) {
                double y = g.rowY.get(r);
                if (y >= best || y <= from + 1) continue;
                if (!crossedBySpan(table, g, y)) {
                    best = y;
                    break;
                }
            }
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
                    // [한글] 이 쪽보다 아래까지 이어지는 행이면 내려온 만큼을 다 치고, 아니면 칸 위 여백까지만 친다.
                    // The whole shift counts only in a row that goes on past this page.
                    final double shift = continuedShift(ctx, table, g, c, from);
                    final boolean goesOn = r1 - r0 == 1 && g.rowY.get(r1) > from + space;
                    topPad = Math.max(topPad, goesOn ? shift : 0.0);
                }
            }
            limit -= topPad;
        }
        double keepDown = -1; // bottom of the lowest tall line kept in this part
        double cutAt = limit;
        boolean spanCut = false; // the cut was moved up by a line of a cell spanning rows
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
                // [한글] 칸 맨 위에 개체 문자만 있는 문단으로 놓인 칸 속 셀 나눔 표(여러 행, 한 쪽보다 짧음)는 그 표의 규칙대로
                // 줄 사이에서 자른다. 그 문단의 줄(개체 높이로 잡힌 줄)로는 자르지 않는다 (C++ 와 같음).
                // A cell-split table of several rows (shorter than a page) at the very top of the cell, in a
                // paragraph holding only object characters, is cut between its own lines.
                ParagraphRenderer.FloatSpot topNested = null;
                ArrayList<ParagraphRenderer.FloatSpot> spots = ParagraphRenderer.floatSpots(ctx, list.get(k),
                        contentTop + anchors.get(k), 0, innerW, contentTop);
                if (k == 0 && table.pageBreak == 2 && onlyObjects(list.get(k))) {
                    for (ParagraphRenderer.FloatSpot s : spots) {
                        if (s.stacked || s.control.kind() != ControlKind.TABLE) continue;
                        TableControl inner = (TableControl) s.control;
                        if (inner.pageBreak != 2 || inner.rows < 2 || (pageHeight > 0 && s.height > pageHeight)) continue;
                        if (s.y > top + pad[2] + Math.max(0, inner.placement.outerMargin[2]) + 1) continue;
                        topNested = s;
                        break;
                    }
                }
                for (int i = 0; i < segs.size(); i++) {
                    if (topNested != null) break;
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    // The cell keeps its bottom padding below the last line on the page, measured from
                    // the page's limit (not from a cut already moved up, which would push the lines above
                    // it off the page one after another). Lines crossing a moved cut follow it.
                    // A line taller than a page is cut through instead.
                    // [한글] 쪽 끝 줄 아래에는 칸의 아래 여백이 남아야 한다. 이 검사는 쪽 한계 기준이다.
                    // 이미 위로 옮겨진 자르는 위치를 기준으로 하면 그 위 줄들이 연달아 다음 쪽으로 밀려
                    // 쪽마다 한두 줄씩 덜 들어간다. 옮겨진 위치에 걸치는 줄은 그 위치를 따라 함께 넘어간다.
                    if (pageHeight > 0 && b - a > pageHeight) continue;
                    // [한글] 이어지는 조각(앞 쪽에서 넘어온 조각)에서는 칸의 마지막 줄 아래에 그 줄의 줄 간격까지
                    // 들어갈 자리가 있어야 그 줄을 이 쪽에 둔다 (칸 아래 여백 대신 줄 간격을 본다). 한컴 2024가
                    // 이어지는 조각의 마지막 줄을 쪽 끝에 붙이지 않고 다음 쪽으로 넘기는 것과 같다. 첫 조각과
                    // 칸 가운데 줄은 전과 같다.
                    // In a continuation part the last line of a cell stays only when its line spacing also
                    // fits above the limit.
                    // [한글] 칸이 여럿인 표(열 2개 이상)에서는 칸 안에서 두 줄 이상인 문단의 끝 줄도 같다 (개체를
                    // 품은 문단은 빼고). 한 줄짜리 문단과 한 칸짜리 표는 칸의 마지막 줄만 본다.
                    final boolean lastLine = k + 1 == list.size() && i + 1 == segs.size();
                    final boolean paraEnd = nCols > 1 && i > 0 && i + 1 == segs.size() && !holdsObjectPara(list.get(k))
                            && !storedPartEnd(ctx, list, k, segs.get(i));
                    // [한글] 칸의 첫 줄은 줄 아래 끝만 본다 (쪽 끝에서 새로 시작하는 행의 첫 줄은 이 쪽에 둔다).
                    final boolean firstLine = k == 0 && i == 0;
                    // [한글] 이 조각에서 시작하는 행의 칸은 줄 아래 끝만 본다: 줄 간격이 넘쳐도 마지막 줄을 이 쪽에 두고 행을 쪽
                    // 끝에 맞춰 줄인다 (n029 220쪽의 한컴 2024 PDF). 줄 간격까지 보는 것은 앞 쪽에서 넘어온 칸뿐이다.
                    final boolean spacingOut = from > 0 && top < from - 1 && (lastLine || paraEnd) && !firstLine
                            && b + Math.max(0, segs.get(i).lineSpacing) > limit;
                    // [한글] 다른 칸의 줄 때문에 위로 옮겨진 위치에 걸렸지만 쪽 끝 안에는 온전히 들어가는, 표나 그림을 담은 높은 줄은
                    // 이 조각에 둔다 (issue9379 14쪽의 한컴 2020 PDF). 자르는 위치는 아래에서 그 줄 아래로 내린다.
                    // A tall line holding a table or picture that fits above the page's end stays in this part even when another
                    // cell's line moved the cut up: the cut goes back below it afterwards.
                    if (a < cutAt && b > cutAt && b <= limit - pad[3] && !spacingOut && segs.get(i).lineHeight > 5000
                            && holdsObjectPara(list.get(k))) {
                        keepDown = Math.max(keepDown, b);
                        continue;
                    }
                    // [한글] 여러 행을 합친 칸의 줄 때문에 옮겨진 위치에 걸렸지만 쪽 끝 안에 들어가는 한 행짜리 칸의 첫 줄도 이 조각에 둔다.
                    // So does the first line of a one-row cell when a line of a cell spanning rows moved the cut up.
                    if (spanCut && r1 - r0 == 1 && firstLine && a < cutAt && b > cutAt && b <= limit - pad[3]) {
                        keepDown = Math.max(keepDown, b);
                        continue;
                    }
                    if (a < cutAt && (b > cutAt || b > limit - pad[3] || spacingOut) && a > from + 1) {
                        // [한글] 여러 행에 걸친 칸의 줄이 걸리고 그 줄 위와 자르는 위치 사이에 행 경계가 있으면 그
                        // 경계에서 자른다. 다른 칸의 행은 이 조각에 두고, 걸린 줄만 다음 조각 맨 위로 넘어간다
                        // (drawSlice 가 나뉜 칸의 걸친 줄을 다음 조각에서 그린다). 한컴 2024와 같다.
                        // A line of a cell spanning rows that crosses the cut: cut at the last row
                        // boundary below the line's top; only that line moves on to the next part.
                        double edge = -1;
                        if (r1 - r0 > 1 && !holdsObjectPara(list.get(k))) {
                            for (int r = r0 + 1; r < r1; r++) {
                                double y = g.rowY.get(r);
                                if (y > a && y <= cutAt && y > from + 1) {
                                    edge = y;
                                }
                            }
                        }
                        cutAt = edge > 0 ? edge : a;
                        spanCut = spanCut || r1 - r0 > 1;
                    }
                }
                // Floating objects that would cross the cut start the next part, unless taller than a page.
                if (topNested != null) {
                    ParagraphRenderer.FloatSpot s = topNested;
                    if (s.y < cutAt && s.y + s.height > cutAt) {
                        final TableControl inner = (TableControl) s.control;
                        final double keep = pad[3] + Math.max(0, inner.placement.outerMargin[3]);
                        final double at = nestedCut(ctx, inner, Math.min(cutAt, limit - keep) - s.y, pageHeight);
                        if (at > 1 && at < cutAt - s.y + 1 && s.y + at > from + 1) cutAt = s.y + at;
                        else if (s.y > from + 1) cutAt = s.y;
                    }
                    continue;
                }
                for (ParagraphRenderer.FloatSpot s : spots) {
                    // [한글] 칸 맨 위에 놓인 그림이 쪽 끝에 걸리면 반으로 자르지 않고 행을 다음 쪽에서 시작한다 (8688 98쪽의 한컴 PDF).
                    // A picture at the very top of the cell that crosses the page's end is not cut in half: the row starts on
                    // the next page.
                    boolean topPicture = s.control.kind() != ControlKind.TABLE && pageHeight > 0
                            && s.height <= pageHeight && top > from - 1;
                    if (!s.stacked && s.y <= top + pad[2] + 1 && !topPicture) continue;
                    if (pageHeight > 0 && s.height > pageHeight) {
                        // A table in the cell taller than a page splits at its own row boundaries
                        // where the row crossing the cut holds only text and is shorter than a page.
                        // Rows holding tables of their own are still cut through, as before.
                        // [한글] 칸 안의 표가 한 쪽보다 길면, 자르는 위치에 걸친 그 표의 행이 글만 담고
                        // 한 쪽보다 짧을 때 그 행 위 경계에서 자른다. 한컴은 칸 속 표의 글 행을 쪽 끝에서
                        // 가로질러 자르지 않고 다음 쪽으로 넘긴다. 표를 품은 행은 전처럼 자른다.
                        if (s.control.kind() == ControlKind.TABLE && s.y < cutAt && s.y + s.height > cutAt) {
                            TableControl inner = (TableControl) s.control;
                            double at = textRowTop(ctx, inner, cutAt - s.y, pageHeight);
                            // [한글] 칸 속 표가 행 안에서 나뉘는 표(셀 단위 나눔, pageBreak 2)면 그 표의 규칙대로 줄 사이에서
                            // 자른다 (한컴 2024). 위에서 찾은 글 행 경계가 있을 때만(at >= 0) 그보다 아래로 옮기고, 표를 품은
                            // 행이라 원래 가로질러 자르던 경우는 그대로 둔다. 행 단위로만 나뉘는 표는 글 행을 통째로 넘긴다.
                            // A table in the cell that splits inside rows (pageBreak 2) is cut between its lines
                            // below the text row edge found above.
                            if (inner.pageBreak == 2 && at >= 0) {
                                double inside = cut(ctx, inner, 0, cutAt - s.y, pageHeight);
                                // [한글] 자르는 위치에 걸친 그 표의 칸이 가운데·아래 정렬이어도 줄 사이에서 자른다. 칸 속 표는
                                // 조각마다 나눠 그리므로(ObjectRenderer 가 drawSlice 로 그림) 나뉜 정렬 칸은 조각 안에서 다시
                                // 정렬된다 (한컴 2024: 칸 속 표의 행을 줄 사이에서 나눔).
                                // A crossing cell aligned to the middle or the bottom is cut between lines too.
                                if (inside > at && inside < cutAt - s.y + 1) at = inside;
                            }
                            if (at >= 0 && s.y + at < cutAt && s.y + at > from + 1) {
                                cutAt = s.y + at;
                            }
                        }
                        continue;
                    }
                    // [한글] 칸 속 표가 한 행짜리 상자(글 상자처럼 쓰는 표)이고 나뉘어도 되면(pageBreak 1, 2) 통째로
                    // 넘기지 않고 그 안의 줄 사이에서 자른다 (한컴 2024). 여러 행 표는 전처럼 통째로 넘긴다.
                    // 그 표의 첫 줄도 안 들어가면 표 위에서 자른다.
                    // A one-row table in the cell (a box) that may split is cut between its lines;
                    // tables of several rows still move whole.
                    if (s.control.kind() == ControlKind.TABLE && s.y < cutAt && s.y + s.height > cutAt
                            && s.y > from + 1) {
                        TableControl inner = (TableControl) s.control;
                        // [한글] 셀 단위로 나뉘는 표(pageBreak 2)는 여러 행이어도 쪽 끝에서 나눈다 (n098). 표 아래에는 그 표의
                        // 아래 바깥 여백과 칸 아래 여백이 남아야 한다 (n075).
                        if (inner.pageBreak == 2 || (inner.pageBreak != 0 && inner.rows == 1)) {
                            final double keep = pad[3] + Math.max(0, inner.placement.outerMargin[3]);
                            final double at = nestedCut(ctx, inner, Math.min(cutAt, limit - keep) - s.y, pageHeight);
                            if (at > 1 && at < cutAt - s.y + 1) {
                                cutAt = s.y + at;
                                continue;
                            }
                        }
                    }
                    if (s.y < cutAt && s.y + s.height > cutAt && (s.y > from + 1 || (topPicture && from <= 0))) {
                        cutAt = Math.max(s.y, from + 2);
                    }
                }
            }
        }
        if (keepDown > cutAt) return keepDown;
        // [한글] 한 행 안에서 자를 때, 자르는 위치 아래의 줄(걸친 줄이든 그 아래 줄이든)이 쪽 한계 안에 다
        // 들어가면 그 줄 아래까지 이 조각에 둔다. 한컴 2024는 나뉜 행의 칸마다 쪽에 들어가는 줄까지 그리고,
        // 행의 앞 부분은 그중 가장 아래 줄에서 끝난다. 한 칸의 걸친 줄 때문에 위로 옮겨진 자르는 위치에
        // 맞춰 다른 칸의 줄까지 줄이지 않는다 (칸마다 따로 채운다). 이어지는 조각에서 칸의 마지막 줄은 그
        // 줄(여러 열 표는 두 줄 이상 문단의 끝 줄도)의 줄 간격까지 쪽 한계 안에 들어가야 한다 (위 자르기 규칙과 같음). 그 아래에 걸치는 다른 칸의 줄은 다음 조각 맨 위로
        // 넘어가므로(drawSlice), 넘어간 줄과 그 아래 줄들이 행 안에 다 들어갈 때만 늘린다. 개체를 품은
        // 칸이나 여러 행에 걸친 칸이 걸리면 늘리지 않는다.
        // Cutting inside one row: any line below the cut (crossing it or not) that fits within the page limit
        // stays in this part, and the part ends below the lowest such line.
        if (cutAt > from + 1 && cutAt < limit) {
            int at = Lists.upperBound(g.rowY, cutAt);
            boolean inside = at != 0 && at != g.rowY.size() && g.rowY.get(at - 1) < cutAt - 1;
            // 칸마다 줄 위치 (위에서부터 채운 위치: 나뉜 칸은 정렬을 쓰지 않는다)
            ArrayList<CellLines> cells = new ArrayList<>();
            for (TableCell c : table.cells) {
                if (!inside) break;
                int r0 = Math.min(c.row, nRows);
                int r1 = Math.min(c.row + c.rowSpan, nRows);
                double top = g.rowY.get(r0);
                double bottom = g.rowY.get(r1);
                if (!(top < cutAt && bottom > cutAt)) continue;
                if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                int[] pad = padding(table, c);
                int c0 = Math.min(c.col, nCols);
                int c1 = Math.min(c.col + c.colSpan, nCols);
                double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
                CellLines cl = new CellLines(bottom, pad[2], pad[3]);
                for (int k = 0; k < list.size() && inside; k++) {
                    if (holdsObjectPara(list.get(k))) {
                        inside = false;
                        break;
                    }
                    ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                    for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                        double a = top + pad[2] + tops.get(k).get(i);
                        cl.firsts.add(a);
                        cl.seconds.add(a + segs.get(i).lineHeight);
                        boolean lastLine = k + 1 == list.size() && i + 1 == segs.size();
                        boolean paraEnd = nCols > 1 && i > 0 && i + 1 == segs.size() && !storedPartEnd(ctx, list, k, segs.get(i)); // 개체를 품은 칸은 위에서 이미 뺐다
                        cl.spaced.add(from > 0 && top < from - 1 && (lastLine || paraEnd) ? Math.max(0, segs.get(i).lineSpacing) : 0.0);
                    }
                }
                cells.add(cl);
            }
            double newCut = cutAt;
            if (inside) {
                for (CellLines cl : cells) {
                    for (int i = 0; i < cl.firsts.size(); i++) {
                        double f = cl.firsts.get(i);
                        double sc = cl.seconds.get(i);
                        double sp = cl.spaced.get(i);
                        if (sp > 0 && sc + sp > limit) continue;
                        if (sc > cutAt && f > from + 1 && sc <= limit - cl.padBottom) {
                            newCut = Math.max(newCut, sc);
                        }
                    }
                }
            }
            if (newCut > cutAt + 0.5) {
                // 새 위치에 걸치는 줄은 다음 조각 맨 위(위 여백 아래)로 내려간다. 그 칸의 나머지 줄이 행 안에 다 들어가야 한다.
                boolean fits = true;
                for (CellLines cl : cells) {
                    double shift = 0;
                    double last = 0;
                    for (int i = 0; i < cl.firsts.size(); i++) {
                        double f = cl.firsts.get(i);
                        double sc = cl.seconds.get(i);
                        last = Math.max(last, sc);
                        if (shift <= 0 && f < newCut - 0.5 && sc > newCut + 0.5) {
                            shift = newCut + cl.padTop - f;
                        }
                    }
                    if (shift > 0 && last + shift > cl.rowBottom - cl.padBottom + 0.5) {
                        fits = false;
                    }
                }
                if (fits) {
                    cutAt = newCut;
                }
            }
        }
        // [한글] 자르는 위치가 행의 위 여백 안(그 행의 첫 줄도 안 들어감)이면 행 위 경계에서 자른다.
        // 위 여백만 앞 쪽(앞 단)에 남기면 그 행의 첫 줄 글자 윗부분이 앞 조각 끝에도 찍혀 같은 행이
        // 두 번 보인다. 한컴 2024는 그 행을 통째로 다음 쪽(다음 단)으로 넘긴다.
        // A cut inside a row's top padding (not even its first line fits) moves to the row's top,
        // so the row is not drawn at the end of both parts.
        if (cutAt > from + 1) {
            int at = Lists.upperBound(g.rowY, cutAt);
            if (at != 0) {
                double rowTop = g.rowY.get(at - 1);
                double topPad = 0;
                for (TableCell c : table.cells) {
                    int r0 = Math.min(c.row, nRows);
                    if (g.rowY.get(r0) == rowTop) {
                        topPad = Math.max(topPad, (double) padding(table, c)[2]);
                    }
                }
                if (rowTop > from + 1 && cutAt > rowTop && cutAt <= rowTop + topPad + 1) {
                    cutAt = rowTop;
                }
                // [한글] 행 안에서 자를 때, 걸친 칸마다 줄이 하나뿐이고 그 줄을 칸 정렬(가운데·아래)대로 놓은
                // 자리에서 어느 칸의 줄도 자르는 위치 위에 온전히 들어가지 않으면 행을 통째로 다음 쪽으로
                // 넘긴다. 한컴 2024는 한 줄짜리 가운데 정렬 행이 쪽 끝에 걸치면 나누지 않고 넘긴다. 줄이 여럿인
                // 칸, 개체를 품은 칸, 여러 행에 걸친 칸이 걸리면 그대로 둔다 (줄 사이에서 나눔).
                // Cutting inside a row whose crossing cells hold one line each: when no such line, placed
                // with the cell's vertical alignment, fits above the cut, the whole row moves on.
                double rowBottom = at != g.rowY.size() ? g.rowY.get(at) : rowTop;
                if (rowTop > from + 1 && cutAt > rowTop + 1 && rowBottom > cutAt) {
                    boolean anyFits = false;
                    boolean simple = true;
                    int rowCells = 0; // 이 행에서 시작하는 한 행짜리 칸 수
                    for (TableCell c : table.cells) {
                        int r0 = Math.min(c.row, nRows);
                        int r1 = Math.min(c.row + c.rowSpan, nRows);
                        double top = g.rowY.get(r0);
                        double bottom = g.rowY.get(r1);
                        if (!(top < cutAt && bottom > cutAt)) continue;
                        // [한글] 위 행에서 시작해 이 행까지 걸친 칸은 어차피 이 행 위 경계에서 나뉘므로 보지 않는다.
                        // A cell spanning down from a row above is split at this row's top anyway.
                        if (r1 - r0 != 1 && top < rowTop - 1) continue;
                        // [한글] 이 행에서 시작해 아래로 걸친 칸은 줄이 여럿이어도 첫 줄(칸 맨 위에 둔 자리)만 본다.
                        // A cell starting here and spanning down: only its first line, placed at the top.
                        boolean spannedHere = r1 - r0 != 1;
                        if (!spannedHere) rowCells++;
                        if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                        ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                        if (list.isEmpty()) continue;
                        int[] pad = padding(table, c);
                        int c0 = Math.min(c.col, nCols);
                        int c1 = Math.min(c.col + c.colSpan, nCols);
                        double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                        // 줄이 둘 이상이거나 개체를 품은 칸이 걸리면 줄 사이에서 나눌 수 있으므로 이 규칙을 쓰지 않는다.
                        int lineCount = 0;
                        for (Paragraph para : list) {
                            if (holdsObjectPara(para)) {
                                simple = false;
                            }
                            lineCount += ctx.lineSegs(para, innerW).size();
                        }
                        if ((lineCount > 1 && !spannedHere) || !simple) {
                            simple = false;
                            break;
                        }
                        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
                        ArrayList<LineSeg> segs = ctx.lineSegs(list.get(0), innerW);
                        if (segs.isEmpty() || tops.isEmpty() || tops.get(0).size() == 0) continue;
                        double firstBottom = top + pad[2] + tops.get(0).get(0) + segs.get(0).lineHeight;
                        if (firstBottom <= cutAt + 0.5) {
                            anyFits = true;
                            break;
                        }
                    }
                    if (simple && !anyFits && rowCells > 0) {
                        cutAt = rowTop;
                    }
                }
                // [한글] 행 안에서 자를 때 이 행에서 시작하는 칸의 첫 줄이 하나도 자르는 위치 위에 들어가지 않으면 행 위
                // 경계에서 자른다 (C++ 와 같음). Nothing of the row drawn: cut at the row's top.
                if (rowTop > from + 1 && cutAt > rowTop + 1 && rowBottom > cutAt) {
                    boolean drawn = false; // 이 행에서 시작하는 칸의 첫 줄이 이 조각에 그려진다
                    boolean any = false; // 줄이 있는 칸이 걸린다
                    boolean plain = true; // 개체를 품은 칸이 없다
                    for (TableCell c : table.cells) {
                        int r0 = Math.min(c.row, nRows);
                        int r1 = Math.min(c.row + c.rowSpan, nRows);
                        double top = g.rowY.get(r0);
                        double bottom = g.rowY.get(r1);
                        if (!(top < cutAt && bottom > cutAt)) continue;
                        if (top < rowTop - 1) continue; // 위 행에서 내려온 칸
                        if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                        ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                        if (list.isEmpty()) continue;
                        int[] pad = padding(table, c);
                        int c0 = Math.min(c.col, nCols);
                        int c1 = Math.min(c.col + c.colSpan, nCols);
                        double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                        for (Paragraph para : list) {
                            if (holdsFloat(para)) plain = false;
                        }
                        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
                        ArrayList<LineSeg> segs = ctx.lineSegs(list.get(0), innerW);
                        if (segs.isEmpty() || tops.isEmpty() || tops.get(0).size() == 0) continue;
                        any = true;
                        if (top + pad[2] + tops.get(0).get(0) + segs.get(0).lineHeight <= cutAt + 0.5) drawn = true;
                    }
                    if (plain && any && !drawn) cutAt = rowTop;
                }
            }
        }
        // [한글] 한 행이 여러 쪽에 걸칠 때, 앞 쪽에서 넘어온 줄을 맨 위로 내려 그린 만큼 이 조각의 줄도 내려온다. 자르는 위치 위의
        // 마지막 줄이 내려온 자리까지 조각 끝을 내린다. 그러지 않으면 자리가 있는데도 그 줄이 다음 쪽으로 밀린다.
        // Inside one row going on over several pages the lines sit lower than their stored place by the
        // shift of the carried line: the part ends below the last line where it is drawn.
        if (cutAt > from + 1) {
            final int row = Lists.upperBound(g.rowY, cutAt);
            if (row != 0 && row != g.rowY.size() && g.rowY.get(row - 1) < from - 1) {
                double lowered = cutAt;
                for (TableCell c : table.cells) {
                    final int r0 = Math.min(c.row, nRows);
                    final int r1 = Math.min(c.row + c.rowSpan, nRows);
                    final double top = g.rowY.get(r0);
                    if (!(top < from - 1 && g.rowY.get(r1) > cutAt + 1)) continue;
                    if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                    final double shift = continuedShift(ctx, table, g, c, from);
                    final int[] pad = padding(table, c);
                    if (shift <= pad[2]) continue;
                    final int c0 = Math.min(c.col, nCols);
                    final int c1 = Math.min(c.col + c.colSpan, nCols);
                    final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                    final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
                    final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
                    for (int k = 0; k < list.size(); k++) {
                        final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                        for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                            final double b = top + pad[2] + tops.get(k).get(i) + segs.get(i).lineHeight;
                            if (b <= cutAt + 0.5) lowered = Math.max(lowered, b + shift);
                        }
                    }
                }
                if (lowered <= from + space && lowered < g.rowY.get(row) - 1) cutAt = lowered;
            }
        }
        return cutAt > from + 1 ? cutAt : limit;
    }

    /** 한 칸의 줄 위치들 (cut 의 행 안 자르기에서 쓴다). Line positions of one cell. */
    private static final class CellLines {
        final double rowBottom;
        final int padTop;
        final int padBottom;
        final DoubleList firsts = new DoubleList();
        final DoubleList seconds = new DoubleList();
        final DoubleList spaced = new DoubleList(); // 이어지는 조각에서 칸의 마지막 줄이면 그 줄 간격 (아니면 0)

        CellLines(double rowBottom, int padTop, int padBottom) {
            this.rowBottom = rowBottom;
            this.padTop = padTop;
            this.padBottom = padBottom;
        }
    }

    /** 표·그림 등 개체를 품은 문단인지 (그런 줄은 개체가 줄 밖으로 나올 수 있어 따로 다룬다). */
    /** A table inside a cell whose title rows repeat at the top of a continued part. */
    /** Tables inside cells whose title rows repeat at the top of a continued part (one per cell at most). */
    public static final class NestedHeader {
        public static final class Title {
            public TableControl table = null; // the table inside the cell
            public double x = 0;              // its left edge, from the outer table's left edge
            public double height = 0;         // its title rows' height
            Title(TableControl table, double x, double height) { this.table = table; this.x = x; this.height = height; }
        }
        public ArrayList<Title> titles = new ArrayList<>();
        public double height = 0; // the tallest title (0 = nothing repeats)
    }

    /**
     * The title rows of a table inside a cell that a part starting at `sliceTop` cuts through,
     * when that table repeats them and they lie wholly above the cut (Hancom 2024).
     * [한글] 칸 속 표가 제목 행 반복을 켜 두었고 조각 위 경계가 그 표를 가로지르면(제목 행은 앞 조각에
     * 다 있음), 이어지는 조각 맨 위에 그 표의 제목 행을 다시 그린다. 나란한 칸에 반복 표가 하나씩 있으면 모두 반복하고,
     * 내용은 가장 높은 제목 행만큼 내린다 (n075 25쪽).
     */
    public static NestedHeader nestedHeader(RenderContext ctx, TableControl table, double sliceTop) {
        NestedHeader out = new NestedHeader();
        if (sliceTop <= 1) return out;
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double top = g.rowY.get(r0);
            double bottom = g.rowY.get(r1);
            if (!(top < sliceTop - 1 && bottom > sliceTop + 1)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            double contentTop = top + pad[2];
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
            for (int k = 0; k < list.size(); k++) {
                for (ParagraphRenderer.FloatSpot s : ParagraphRenderer.floatSpots(ctx, list.get(k),
                        contentTop + anchors.get(k), g.colX.get(c0) + pad[0], innerW)) {
                    if (s.control.kind() != ControlKind.TABLE) continue;
                    TableControl inner = (TableControl) s.control;
                    double head = headerHeight(ctx, inner);
                    if (head <= 0 || s.y + head > sliceTop + 1 || s.y + s.height <= sliceTop + 1) continue;
                    out.titles.add(new NestedHeader.Title(inner, s.x, head));
                    out.height = Math.max(out.height, head);
                }
            }
        }
        return out;
    }

    /** [한글] 개체를 품은 문단인지. 글자처럼 놓인 수식은 줄 안에 있으므로 글로 본다. / An equation set in the line counts as text. */
    private static boolean holdsObjectPara(Paragraph para) {
        for (Control ctl : para.controls) {
            if (ctl == null || !Document.isObjectKind(ctl.kind())) continue;
            final ObjectPlacement pl = LineLayout.placementOf(ctl);
            if (ctl.kind() != ControlKind.EQUATION || pl == null || !pl.treatAsChar()) return true;
        }
        return false;
    }

    /**
     * [한글] 앞 쪽에서 이어진 칸의 줄이 이 조각에서 아래로 내려오는 양. 조각의 첫 줄은 조각 위 끝에서 칸 위 여백만큼 아래에
     * 놓이므로, 첫 줄이 이미 조각 위 끝보다 아래에 있으면(칸 높이에 남은 자리가 없는 칸) 그만큼 덜 내려온다.
     * 줄을 앞 쪽에 다 그린 칸은 0, 개체를 품은 칸은 위 여백 그대로다.
     * How far the lines of a cell continued from the page before move down in this part.
     */
    private static double continuedShift(RenderContext ctx, TableControl table, TableGeometry g, TableCell c, double from) {
        final int[] pad = padding(table, c);
        final double whole = pad[2];
        if (c.listIndex < 0 || c.listIndex >= table.lists.size()) return whole;
        final int nCols = g.colX.size() - 1;
        final int nRows = g.rowY.size() - 1;
        final int c0 = Math.min(c.col, nCols);
        final int c1 = Math.min(c.col + c.colSpan, nCols);
        final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
        final double contentTop = g.rowY.get(Math.min(c.row, nRows)) + pad[2];
        final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
        final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
        for (int k = 0; k < list.size(); k++) {
            if (holdsObjectPara(list.get(k))) return whole;
            final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                final double a = contentTop + tops.get(k).get(i);
                if (a + segs.get(i).lineHeight <= from + 1) continue;
                // 칸이 하나뿐인 표에서 앞 조각의 마지막 줄이 위 여백까지 걸친 것 (oneCellPart). / Drawn in the part before.
                if (table.pageBreak == 2 && table.cells.size() == 1 && a + segs.get(i).lineHeight <= from + whole + 0.5) continue;
                // 한 쪽보다 높은 줄은 가로질러 자르므로 내려오지 않는다. / A line taller than a page is cut through.
                if (segs.get(i).lineHeight >= ctx.bodyHeight) return whole;
                return Math.max(0.0, from + whole - a);
            }
        }
        return 0;
    }

    /** [한글] 글자처럼 놓이지 않은 개체를 품은 문단인지. / Whether a paragraph anchors a floating object. */
    private static boolean holdsFloat(Paragraph para) {
        for (Control ctl : para.controls) {
            final ObjectPlacement pl = ctl != null ? LineLayout.placementOf(ctl) : null;
            if (pl != null && !pl.treatAsChar()) return true;
        }
        return false;
    }

    /**
     * [한글] 문단의 끝 줄 다음에 저장된 줄 위치가 위로 돌아가면, 한컴이 그 끝 줄까지 앞 쪽에 넣고 쪽을 나눈 것이다. 이때는 줄 간격이
     * 쪽 끝을 넘어도 그 줄을 이 쪽에 둔다 (pps_design_eval 6쪽의 한컴 2024 PDF).
     * The stored positions restart after a paragraph's last line: Hancom kept that line on the page before.
     */
    private static boolean storedPartEnd(RenderContext ctx, ArrayList<Paragraph> list, int k, LineSeg last) {
        if (k + 1 >= list.size() || list.get(k + 1).lineSegs.isEmpty() || ctx.synthesized(list.get(k))
                || ctx.synthesized(list.get(k + 1))) return false;
        return last.vertPos > 0 && list.get(k + 1).lineSegs.get(0).vertPos < last.vertPos;
    }

    /**
     * [한글] 칸 속 표를 `space` 안에서 자를 위치 (cut 에 제목 행과 저장된 쪽 나눔 규칙을 더함). 0 이면 통째로 넘긴다.
     * Where a table inside a cell is cut within `space`; 0 when it moves on whole.
     */
    public static double nestedCut(RenderContext ctx, TableControl table, double space, double pageHeight) {
        double at = cut(ctx, table, 0, space, pageHeight);
        if (at <= 1) return at;
        // [한글] 반복하는 제목 행도 다 들어가지 않으면 표를 통째로 다음 쪽으로 넘긴다 (n075 28쪽).
        // When not even the repeated title rows fit, the whole table moves on.
        if (at < headerHeight(ctx, table) - 1) return 0;
        return storedCut(ctx, table, 0, at);
    }

    /** [한글] 떠 있는 개체 가운데 위 끝이 from ~ to 안에 있는 것이 있는가. */
    private static boolean floatsReach(RenderContext ctx, ArrayList<Paragraph> list, ArrayList<DoubleList> tops, double innerW,
            double contentTop, double from, double to) {
        boolean any = false;
        for (Paragraph p : list) any = any || holdsFloat(p);
        if (!any) return false;
        final DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
        for (int k = 0; k < list.size(); k++) {
            for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, list.get(k), contentTop + anchors.get(k), 0, innerW)) {
                if (f.y >= from && f.y < to) return true;
            }
        }
        return false;
    }

    /** [한글] 문단 첫 줄 위에 두는 간격. 간격을 절반으로 저장하는 문서가 있어 저장된 줄 위치를 넘지 않게 한다. */
    private static double leadingSpace(RenderContext ctx, Paragraph para, LineSeg first) {
        return Math.max(0, Math.min(ctx.paraShape(para.paraShapeId).spacingBefore, first.vertPos));
    }

    /** [한글] 이 조각의 첫 줄이 조각 위 경계와 칸 위 여백 사이에 있으면, 위 여백 아래로 내릴 양 (n112 24쪽). 아니면 0. */
    private static double firstLineDrop(RenderContext ctx, TableControl table, ArrayList<Paragraph> list, ArrayList<DoubleList> tops,
            double innerW, double contentTop, double from, double padTop) {
        // 칸이 하나뿐인 표의 조각은 문단 위 간격 없이 첫 줄 위 여백에서 시작한다 (oneCellPart).
        final boolean byLines = table.pageBreak == 2 && table.cells.size() == 1;
        // 떠 있는 개체는 모두 이 조각 안에서 시작할 때만 글과 함께 내린다 (doc02 50쪽).
        if (floatsReach(ctx, list, tops, innerW, contentTop, -1e18, from - 1)) return 0;
        for (int k = 0; k < list.size(); k++) {
            final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                final double a = contentTop + tops.get(k).get(i);
                if (a + segs.get(i).lineHeight <= from + 0.5) continue;
                final double at = from + padTop + (i == 0 && !byLines ? leadingSpace(ctx, list.get(k), segs.get(0)) : 0);
                return a >= from - 0.5 && a < at - 0.5 ? at - a : 0;
            }
        }
        return 0;
    }

    /** [한글] 앞 조각에서 나뉜 칸 속 표만 이 조각에 남았으면, 칸 위 여백과 그 표의 위 바깥 여백만큼 내릴 양 (n045 7쪽). */
    private static double nestedPartDrop(RenderContext ctx, ArrayList<Paragraph> list, ArrayList<DoubleList> tops, double innerW,
            double contentTop, double from, double padTop) {
        final DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
        double drop = 0;
        for (int k = 0; k < list.size(); k++) {
            final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                if (contentTop + tops.get(k).get(i) + segs.get(i).lineHeight > from + 0.5) return 0;
            }
            for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, list.get(k), contentTop + anchors.get(k), 0, innerW)) {
                if (f.y + f.height <= from + 1) continue;
                if (f.y >= from - 1 || f.control.kind() != ControlKind.TABLE) return 0;
                final TableControl inner = (TableControl) f.control;
                if (inner.pageBreak != 2 || headerHeight(ctx, inner) > 0) return 0;
                drop = Math.max(drop, padTop + Math.max(0, inner.placement.outerMargin[2]));
            }
        }
        return drop;
    }

    /**
     * [한글] 가운데 정렬 칸의 첫 조각이 칸 속 표의 행 경계에서 끊겼으면, 칸 내용을 늘린 조각(room 만큼 아래까지) 가운데로 내릴 양
     * (n088 18쪽의 한컴 2024 PDF). 아니면 0.
     */
    private static double nestedCentreOffset(RenderContext ctx, ArrayList<Paragraph> list, ArrayList<DoubleList> tops, double innerW,
            double contentTop, double end, double room) {
        if (room <= 1) return 0;
        final DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
        boolean atEdge = false;
        for (int k = 0; k < list.size(); k++) {
            for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, list.get(k), contentTop + anchors.get(k), 0, innerW)) {
                if (f.y >= end - 1) continue;
                if (f.control.kind() != ControlKind.TABLE) return 0;
                final TableControl inner = (TableControl) f.control;
                if (inner.pageBreak != 2) return 0;
                if (f.y + f.height <= end + 1) continue;
                final DoubleList rows = geometry(ctx, inner).rowY;
                final double at = end - f.y;
                boolean onRow = false;
                for (int q = 0; q < rows.size(); q++) onRow = onRow || (rows.get(q) > 1 && Math.abs(rows.get(q) - at) <= 1);
                if (!onRow) return 0;
                atEdge = true;
            }
        }
        return atEdge ? room / 2 : 0;
    }

    /** [한글] 이 조각의 첫 줄이 조각 위 경계보다 아래로 적혀 있는지 (oneCellPart). 그 위의 줄은 앞 조각에서 이미 그렸다. */
    private static boolean startsAtLine(double[] carry, int cell, double from) {
        return carry != null && cell < carry.length && carry[cell] >= from - 0.5;
    }

    /**
     * [한글] 칸이 하나뿐인 셀 나눔 표의 조각: 한컴 2024는 마지막 줄 아래에 칸 아래 여백을 두고 끝내고(end), 다음 조각은 첫 줄 위에
     * 칸 위 여백을 두고 시작한다(next). 떠 있는 개체가 걸리면 false 이고 그대로 둔다 (n012, n074 59~62쪽).
     * end[0], next[0]: in/out; carry[0]: the next part's first line when the line above reaches into that part.
     */
    public static boolean oneCellPart(RenderContext ctx, TableControl table, double from, double[] end, double[] next, double[][] carry) {
        final TableGeometry g = geometry(ctx, table);
        if (table.pageBreak != 2 || table.cells.size() != 1 || end[0] >= g.rowY.back() - 1) return false;
        final TableCell c = table.cells.get(0);
        if (c.listIndex < 0 || c.listIndex >= table.lists.size()) return false;
        final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
        final int[] pad = padding(table, c);
        final double innerW = Math.max(0.0, g.colX.back() - g.colX.get(0) - pad[0] - pad[1]);
        final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
        final double cut = storedCut(ctx, table, from, end[0]);
        double last = -1;  // 이 조각의 마지막 줄 아래
        double first = -1; // 다음 조각의 첫 줄 위
        for (int k = 0; k < list.size() && first < 0; k++) {
            final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                final double a = pad[2] + tops.get(k).get(i);
                final double b = a + segs.get(i).lineHeight;
                if (b <= from + pad[2] + 0.5) continue;
                if (holdsFloat(list.get(k))) return false;
                if (b > cut + 0.5) {
                    first = a;
                    break;
                }
                last = b;
            }
        }
        if (first < 0 || last < 0 || first < last - 0.5 || first - pad[2] <= from + 1) return false;
        end[0] = last + pad[3];
        next[0] = first - pad[2];
        // [한글] 나뉜 채 저장한 첫 조각의 높이(표 높이) 바로 아래(아래 여백 안)에서 이어지면 그 높이부터 센다 (n052 3쪽).
        final double stored = table.placement.height;
        if (from <= 0 && stored > end[0] - 1 && next[0] > stored && next[0] - stored <= pad[3]) next[0] = stored;
        // [한글] 줄 사이가 위 여백보다 좁으면 앞 조각의 마지막 줄이 다음 조각에 걸친다. 다음 조각의 첫 줄을 적어 두어 그 줄을
        // 넘어온 줄로 보지 않게 한다 (startsAtLine, n012 2쪽).
        carry[0] = next[0] < last - 0.5 ? new double[] {first} : new double[0];
        return true;
    }

    // [한글] 저장된 줄 위치가 되돌아갔는가. 첫 줄만 앞 쪽에 있던 문단은 둘째 줄도 같은 0에서 다시 시작한다. 단, 개체를 피해
    // 나란히 나뉜 조각은 시작 x가 다르다.
    // Whether a stored line starts over. A paragraph with only its first line on the page before has its second line at the
    // same position; pieces of one line beside an object differ in their start.
    private static boolean goesBack(ArrayList<LineSeg> segs, int i, int before) {
        return segs.get(i).vertPos < before || (i > 0 && segs.get(i).vertPos == segs.get(i - 1).vertPos
                && segs.get(i).columnStart == segs.get(i - 1).columnStart);
    }

    /**
     * [한글] 이 조각의 마지막 줄 아래에 칸 아래 여백이 들어갈 자리가 없고(target 은 늘리는 끝) 저장된 줄 위치가 그 줄에서
     * 되돌아갔으면, 한컴이 그 줄부터 다음 쪽에 둔 것이므로 그 위에서 자른다. 아니면 end.
     */
    public static double tightCut(RenderContext ctx, TableControl table, double from, double end, double target) {
        final TableGeometry g = geometry(ctx, table);
        final int nCols = g.colX.size() - 1;
        final int nRows = g.rowY.size() - 1;
        for (TableCell c : table.cells) {
            final double top = g.rowY.get(Math.min(c.row, nRows));
            final double bottom = g.rowY.get(Math.min(c.row + c.rowSpan, nRows));
            // 앞 쪽에서 넘어온 칸은 줄이 내려 그려져 저장 위치와 맞지 않으므로 보지 않는다.
            // 행 경계에서 끝나도 그 경계가 늘리는 끝보다 아래(바깥 여백 안)이면 함께 본다 (air-traffic 147쪽).
            // A part ending on a row edge counts too when that edge lies in the margin below the filled end.
            if (!(top > from - 1 && top < end - 1 && bottom > (end > target + 1 ? end - 1 : end + 1))) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            final int[] pad = padding(table, c);
            final int c0 = Math.min(c.col, nCols);
            final int c1 = Math.min(c.col + c.colSpan, nCols);
            final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            int before = -1;
            for (int k = 0; k < list.size(); k++) {
                final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    final double b = top + pad[2] + tops.get(k).get(i) + segs.get(i).lineHeight;
                    final boolean restart = !list.get(k).lineSegs.isEmpty() && goesBack(segs, i, before);
                    before = segs.get(i).vertPos;
                    if (restart && b <= end + 0.5 && b > target - pad[3] - TIGHT_SLACK) {
                        return storedCut(ctx, table, from, end);
                    }
                    // [한글] 행의 첫 줄부터 그렇게 빠듯하고 저장된 배치에 그 행을 나눈 흔적이 없으면 행째로 다음 쪽에 둔다.
                    // When even the row's first line is that tight and the row was not stored split, the whole row moves on.
                    if (k == 0 && i == 0 && c.rowSpan == 1 && !list.get(k).lineSegs.isEmpty() && top > from + 1
                            && b <= end + 0.5 && b > target - pad[3] && !rowSavedSplit(table, c.row)) {
                        return top;
                    }
                }
            }
        }
        return end;
    }

    /**
     * [한글] 자르는 위치(at) 바로 위에 저장된 줄의 세로 위치가 되돌아간 줄이 있으면 그 줄 위로 올린 위치, 아니면 at.
     * `at` raised to a line just above it where the stored positions start over; otherwise `at`.
     */
    public static double storedCut(RenderContext ctx, TableControl table, double from, double at) {
        final TableGeometry g = geometry(ctx, table);
        if (at >= g.rowY.back() - 1) return at;
        final int nCols = g.colX.size() - 1;
        final int nRows = g.rowY.size() - 1;
        final DoubleList lineTop = new DoubleList();    // 자르는 위치에 걸친 칸들의 줄
        final DoubleList lineBottom = new DoubleList();
        final BoolList lineRestart = new BoolList();
        for (TableCell c : table.cells) {
            final double top = g.rowY.get(Math.min(c.row, nRows));
            final double bottom = g.rowY.get(Math.min(c.row + c.rowSpan, nRows));
            if (!(top < at - 1 && bottom > at - 1)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            final int[] pad = padding(table, c);
            final int c0 = Math.min(c.col, nCols);
            final int c1 = Math.min(c.col + c.colSpan, nCols);
            final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            int before = -1;
            for (int k = 0; k < list.size(); k++) {
                final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    final double a = top + pad[2] + tops.get(k).get(i);
                    if (a + segs.get(i).lineHeight > at - 3000 && holdsFloat(list.get(k))) return at;
                    lineTop.add(a);
                    lineBottom.add(a + segs.get(i).lineHeight);
                    lineRestart.add(!list.get(k).lineSegs.isEmpty() && goesBack(segs, i, before));
                    before = segs.get(i).vertPos;
                }
            }
        }
        // [한글] 자르는 위치 바로 위(두 줄 안)에 저장된 줄의 세로 위치가 되돌아간 줄이 있으면 한컴이 그 줄부터 다음 쪽에 놓은
        // 것이다. 그 줄 위에서 자르고, 거기에 걸치는 다른 칸의 줄도 같이 넘긴다 (n075 24쪽·30쪽).
        double moved = at;
        for (int q = 0; q < lineTop.size(); q++) {
            if (lineRestart.get(q) && lineTop.get(q) < moved - 1 && lineTop.get(q) > at - 3000) moved = lineTop.get(q);
        }
        if (moved >= at) return at;
        for (boolean again = true; again;) {
            again = false;
            for (int q = 0; q < lineTop.size(); q++) {
                if (lineTop.get(q) < moved - 0.5 && lineBottom.get(q) > moved + 0.5) {
                    moved = lineTop.get(q);
                    again = true;
                }
            }
        }
        return moved > Math.max(from, headerHeight(ctx, table)) + 1 ? moved : at;
    }

    // [한글] `at` 이 칸 속 셀 나눔 표의 행 경계에서 그 칸을 자르면 그 표의 아래 바깥 여백과 칸 아래 여백의 합, 아니면 -1.
    // When `at` cuts a cell at a row edge of a table inside it: that table's bottom outer margin plus the cell's padding, else -1.
    private static double nestedCutGap(RenderContext ctx, TableControl table, double at) {
        TableGeometry g = geometry(ctx, table);
        int nRows = g.rowY.size() - 1;
        int nCols = g.colX.size() - 1;
        double gap = -1;
        for (TableCell c : table.cells) {
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            double top = g.rowY.get(Math.min(c.row, nRows));
            double bottom = g.rowY.get(Math.min(c.row + c.rowSpan, nRows));
            if (top >= at - 1 || bottom <= at + 1) continue;
            int[] pad = padding(table, c);
            double innerW = Math.max(0.0, g.colX.get(Math.min(c.col + c.colSpan, nCols))
                    - g.colX.get(Math.min(c.col, nCols)) - pad[0] - pad[1]);
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, ParagraphRenderer.lineTops(ctx, list,
                    innerW, null));
            for (int k = 0; k < list.size(); k++) {
                for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, list.get(k), top + pad[2]
                        + anchors.get(k), 0, innerW, -1e18)) {
                    if (f.control.kind() != ControlKind.TABLE || f.y >= at - 1 || f.y + f.height <= at + 1) {
                        continue;
                    }
                    TableControl inner = (TableControl) f.control;
                    DoubleList rows = geometry(ctx, inner).rowY;
                    boolean onEdge = false;
                    for (int r = 0; r < rows.size(); r++) onEdge = onEdge || Math.abs(f.y + rows.get(r) - at) <= 1;
                    if (!onEdge) continue;
                    gap = Math.max(gap, (double) (Math.max(0, inner.placement.outerMargin[3]) + pad[3]));
                }
            }
        }
        return gap;
    }

    /**
     * [한글] 늘려 그릴 양(partFill)을 실제로 그리는 양으로 고친다: 한 줄 높이로 저장되어 글에 맞춰 늘어난 행은
     * 쪽 끝이 아니라 마지막 줄과 칸 아래 여백에서 끝난다 (한컴의 신·구조문 표).
     * How far a part is really drawn: a row stored one line high that grew to its text ends
     * below its last line and padding instead of at the page end.
     */
    public static double drawnFill(RenderContext ctx, TableControl table, double sliceTop, double sliceBottom, double fill, double[] carry) {
        final TableGeometry g = geometry(ctx, table);
        if (fill < 0 || table.pageBreak != 2 || sliceBottom < 0 || sliceBottom >= g.rowY.back() - 1) return fill;
        final int rows = g.rowY.size() - 1;
        final int nCols = g.colX.size() - 1;
        double end = -1;
        boolean goesOn = false;
        for (int ci = 0; ci < table.cells.size(); ci++) {
            TableCell c = table.cells.get(ci);
            final double top = g.rowY.get(Math.min(c.row, rows));
            final double bottom = g.rowY.get(Math.min(c.row + c.rowSpan, rows));
            if (top >= sliceBottom - 1 || bottom <= sliceBottom + 1) continue;
            if (c.rowSpan != 1 || c.listIndex < 0 || c.listIndex >= table.lists.size()) return fill;
            final int[] pad = padding(table, c);
            final double innerW = Math.max(0.0, g.colX.get(Math.min(c.col + c.colSpan, nCols)) - g.colX.get(Math.min(c.col, nCols)) - pad[0] - pad[1]);
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            if (list.isEmpty()) return fill;
            // [한글] 저장된 행 높이까지는 늘어난다. / The part is filled as far as the stored row height.
            end = Math.max(end, top + c.height);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            double first = carry != null && ci < carry.length && carry[ci] >= 0 && carry[ci] < sliceTop - 0.5 ? carry[ci] : -1;
            double last = -1;
            boolean more = false;
            for (int k = 0; k < list.size() && !more; k++) {
                if (holdsObjectPara(list.get(k))) return fill;
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    final double a = top + pad[2] + tops.get(k).get(i);
                    final double b = a + segs.get(i).lineHeight;
                    if (first < 0 ? b <= sliceTop + 0.5 : a < first - 0.5) continue;
                    if (first < 0) first = a;
                    final double moved = sliceTop > top + 1 ? Math.max(0.0, sliceTop + pad[2] - first) : 0.0;
                    if (b + moved > sliceBottom + 0.5) {
                        more = true;
                        break;
                    }
                    last = b + moved + pad[3];
                }
            }
            // [한글] 앞 쪽들에서 글이 끝난 칸은 세지 않는다. / A cell whose text ended on a page before does not count.
            if (last < 0) continue;
            goesOn = goesOn || more;
            end = Math.max(end, last);
        }
        return goesOn && end > sliceTop + 1 ? Math.min(fill, end - sliceBottom) : fill;
    }

    /**
     * How far a part of a table that splits inside rows (pageBreak 2) is drawn down below its
     * bottom `partBottom` (absolute) when it continues on the next page: to 1 pt plus the
     * table's bottom outer margin above `limit` (the body bottom, absolute; 0 for none). Only a
     * part ending inside a row, or on a row edge that a cell spanning rows crosses, is filled.
     * [한글] 행 안에서 끊긴 조각(pageBreak 2)을 쪽 끝까지 늘려 그릴 양. 끝은 본문 아래(limit)보다 1pt에 표 아래
     * 바깥 여백을 더한 만큼 위. 행 경계에서 끊긴 조각은 여러 행을 합친 칸이 그 경계를 가로지를 때만 늘린다.
     */
    public static double partFill(RenderContext ctx, TableControl table, double sliceBottom, double partBottom, double limit) {
        // [한글] 셀 단위로 나뉘는 표(pageBreak 2)가 행 안에서 끊겨 다음 쪽으로 이어지면, 한컴 2024는 이 조각의
        // 나뉜 행을 쪽 끝(본문 아래)까지 늘려 그린다 (글은 넘어가는 줄 앞까지만).
        if (table.pageBreak != 2 || sliceBottom < 0 || limit <= 0) return 0;
        TableGeometry g = geometry(ctx, table);
        if (sliceBottom >= g.rowY.back() - 1) return 0;
        boolean insideRow = true;
        for (int i = 0; i < g.rowY.size() && insideRow; i++) {
            if (Math.abs(g.rowY.get(i) - sliceBottom) <= 1) insideRow = false;
        }
        // [한글] 행 경계에서 끊겼어도 여러 행을 합친 칸이 그 경계를 가로지르면 (그 칸이 행 안에서 나뉨)
        // 한컴 2024는 같은 규칙으로 늘려 그린다: 경계 위 행들의 칸과 합친 칸이 쪽 끝까지 내려온다.
        // A cut on a row edge that a cell spanning rows crosses is filled the same way.
        if (!insideRow) {
            int n = g.rowY.size() - 1;
            for (TableCell c : table.cells) {
                int r0 = Math.min(c.row, n);
                int r1 = Math.min(c.row + c.rowSpan, n);
                if (g.rowY.get(r0) < sliceBottom - 1 && g.rowY.get(r1) > sliceBottom + 1) insideRow = true;
            }
        }
        // [한글] 한컴 2024 PDF 에서 늘린 조각의 아래 끝은 본문 아래보다 1pt(100)에 표의 아래 바깥 여백을 더한
        // 만큼 위에 놓인다 (바깥 여백 0·138~141·283 인 여러 문서에서 같은 규칙).
        // The filled part ends 1 pt plus the table's bottom outer margin above the body bottom.
        double gap = partGap(table) + captionRoom(ctx, table) + Math.max(0, table.placement.outerMargin[3]);
        // [한글] 행 경계에서 끊긴 조각이 그 끝보다 아래로 내려오면(여백 안) 한컴 2024는 마지막 행을 그만큼 줄여 그 끝에 맞춘다
        // (n074 14·15쪽, n046 55쪽). 음수를 돌려준다. 자르는 위치와 다음 조각은 그대로다.
        // A part ending on a row edge below that end has its last row shortened to it: a negative fill.
        if (partBottom > limit - gap + 1 && partBottom <= limit + 1) {
            int edge = -1;
            for (int q = 0; q < g.rowY.size(); q++) {
                if (Math.abs(g.rowY.get(q) - sliceBottom) <= 1) {
                    edge = q;
                    break;
                }
            }
            if (edge > 0 && g.rowY.get(edge) - g.rowY.get(edge - 1) > 1000) {
                // [한글] 그 행의 글이 들어갈 높이보다는 줄이지 않는다. / Never below what the row's text needs.
                final int row = edge - 1;
                final int nCols = g.colX.size() - 1;
                double need = 0;
                for (TableCell c : table.cells) {
                    if (c.row != row || c.rowSpan != 1 || c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                    final int[] pad = padding(table, c);
                    final int c0 = Math.min(c.col, nCols);
                    final int c1 = Math.min(c.col + c.colSpan, nCols);
                    final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                    need = Math.max(need, textHeight(ctx, c, table.lists.get(c.listIndex), innerW) + pad[2]);
                }
                return Math.min(0.0, Math.max(limit - gap - partBottom, g.rowY.get(edge - 1) + need - g.rowY.get(edge)));
            }
        }
        double fill = insideRow && limit - gap > partBottom ? limit - gap - partBottom : 0;
        // [한글] 글 앞·글 뒤에 놓인 표의 칸 속 표가 행 경계에서 나뉘면, 한컴 2024는 그 조각을 쪽 끝까지 늘리지 않고 칸 속 표의
        // 아래 바깥 여백과 칸 아래 여백에서 끝낸다 (pr9349-cell-floats 의 한컴 2024 PDF).
        // A table in front of or behind the text whose cell is cut at a row edge of the table inside it is not filled down to
        // the page end: the part ends below that table's outer margin and the cell's padding.
        if (fill > 0 && insideRow && table.placement.textWrap() >= 2) {
            double gapBelow = nestedCutGap(ctx, table, sliceBottom);
            if (gapBelow >= 0) return Math.min(fill, gapBelow);
        }
        // [한글] 한컴이 쪽에 나뉜 채 저장한 표는 표 높이로 첫 쪽 조각의 높이를 저장한다 (칸 높이 합보다 작음). 한컴 2024는
        // 첫 쪽 조각을 그 저장 높이까지만 늘린다. 저장 높이가 이 조각 끝보다 아래이고 표 전체보다 작을 때만 (첫 조각)
        // 그 높이를 넘지 않게 한다 (C++ 와 같음).
        // A table saved split stores its first part's height as the table height; the first part is
        // filled only down to that height.
        if (fill > 0) {
            double stored = table.placement.height;
            boolean first = stored > sliceBottom - 1 && stored < g.rowY.back() - 1 && sliceBottom + fill > stored;
            if (first) fill = Math.max(0.0, stored - sliceBottom);
            // [한글] 칸이 하나뿐인 표(글 상자처럼 쓰는 표)는 저장 높이 규칙이 아니면 쪽 끝까지 늘리지 않는다.
            // A single-cell table is not filled to the page end (Hancom 2024 ends the part below its last line).
            else if (table.cells.size() == 1) fill = 0;
        }
        return fill;
    }

    private static boolean staleSpan(TableCell c, int r0, int r1, int[] unstored) {
        return r1 - r0 > 2 && c.height > 0 && unstored[r1] - unstored[r0] >= 2;
    }

    /**
     * [한글] 배경과 테두리를 그릴 상자: 칸 간격이 있는 표는 칸 자리보다 그만큼 안쪽이다.
     * The box to paint and to border: inside the cell's place by the table's cell spacing.
     */
    private static void inset(TableCell c, double[] cx, double[] cy, double[] cw, double[] ch) {
        cx[0] += c.gap[0];
        cy[0] += c.gap[2];
        cw[0] = Math.max(0.0, cw[0] - c.gap[0] - c.gap[1]);
        ch[0] = Math.max(0.0, ch[0] - c.gap[2] - c.gap[3]);
    }

    /** [한글] 그 행에서 시작하는 칸에 글도 개체도 없는가. / Whether the cells starting in the row hold neither text nor objects. */
    private static boolean blankRow(TableControl table, double rowTop, TableGeometry g) {
        for (TableCell c : table.cells) {
            if (c.row < 0 || c.row >= g.rowY.size() || Math.abs(g.rowY.get(c.row) - rowTop) > 0.5) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            for (Paragraph p : table.lists.get(c.listIndex)) {
                if (!p.controls.isEmpty()) return false;
                for (int i = 0; i < p.text.length(); i++) {
                    if (" \t\r\n".indexOf(p.text.charAt(i)) < 0) return false;
                }
            }
        }
        return true;
    }

    /**
     * Where the next part starts after a part ending at `end`: the bottom of the row that
     * `end` is inside when nothing of that row (no line, no object) is left below `end`.
     * Hancom stores a row it split as tall as the room left on the earlier page, so the rest
     * is empty there. Returns `end` otherwise.
     * [한글] `end` 에서 끝난 조각 다음 조각의 시작 위치. `end` 가 든 행에 그 아래로 남은 줄이나
     * 개체가 없으면 그 행 아래 경계, 아니면 `end`.
     */
    public static double nextPartTop(RenderContext ctx, TableControl table, double end) {
        return nextPartTop(ctx, table, end, false);
    }

    /** spansBlock: 걸친 칸에 그 행 안의 줄이 남으면 건너뛰지 않는다. / A spanning cell's line left in the row blocks the skip. */
    public static double nextPartTop(RenderContext ctx, TableControl table, double end, boolean spansBlock) {
        // [한글] 조각이 행 안에서 끝났는데 그 행에 자르는 위치 아래로 남은 줄이나 개체가 없으면(저장된 행
        // 높이의 남는 자리뿐), 다음 조각은 그 행 아래 경계에서 시작한다. 한컴은 쪽에서 나눈 행을 앞 쪽의
        // 남는 자리까지 넣어 저장하므로 그 나머지는 비어 있다. 빈 자리를 다음 쪽(다음 단) 맨 위에 두면
        // 그 행의 아래 테두리와 글자 끝이 다시 찍히고 행 하나만큼 덜 들어간다.
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        int at = Lists.upperBound(g.rowY, end);
        if (at == g.rowY.size() || at == 0 || g.rowY.get(at - 1) >= end - 1) return end;
        double rowTop = g.rowY.get(at - 1);
        double rowBottom = g.rowY.get(at);
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double top = g.rowY.get(r0);
            double bottom = g.rowY.get(r1);
            if (!(top < end && bottom > end)) continue;
            // [한글] 여러 행에 걸친 칸에 남은 줄은 빈 자리 건너뛰기를 막지 않는다. 한컴은 그 줄을 다음 조각 맨 위부터 놓고, 자리가
            // 모자라면 걸친 마지막 행을 키운다 (growSpans, issue8141 37쪽). 자르는 위치에 걸친 개체가 있을 때만 막는다.
            // 이 행에서 끝나는 칸에 줄이 남았으면 이어 놓을 자리가 없어지므로 건너뛰지 않는다.
            // Lines left in a cell spanning rows do not block the skip: they go on at the top of the next part, and the
            // last spanned row grows when they need more room (growSpans). Only an object across the cut blocks it.
            // Lines left in a cell that ends with this row do block it: they would have no place in the next part.
            final boolean spans = bottom > rowBottom + 1 || top < rowTop - 1;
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
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (spans ? ((spansBlock || bottom <= rowBottom + 1) && b > end && a < rowBottom) : b > end) return end;
                }
                for (ParagraphRenderer.FloatSpot f :
                         ParagraphRenderer.floatSpots(ctx, list.get(k), contentTop + anchors.get(k), 0, innerW)) {
                    if (!spans || (f.y + f.height > end && f.y < rowBottom)) return end;
                }
            }
        }
        // [한글] 가운데 정렬 칸만 걸친 행은 남은 빈 자리가 줄 하나보다 크면 다음 쪽에 그대로 둔다.
        // 표의 마지막 행이면 다음 쪽에 빈 상자만 남으므로 두지 않는다.
        // [한글] 글이 하나도 없는 마지막 행(서식의 빈 행)이 처음부터 남은 높이가 본문 절반에 가까울 만큼 크면 다음 쪽에 그대로 잇는다
        // (한컴 2020 PDF: 둘째 행이 통째로 빈 2행 서식).
        // A last row without any text whose rest is still tall goes on, empty, on the next page.
        if (rowBottom >= g.rowY.back() - 1 && ctx.bodyHeight > 0 && rowBottom - end > ctx.bodyHeight * 0.3 && blankRow(table, rowTop, g)) return end;
        if (rowBottom < g.rowY.back() - 1 && centeredRestCarries(ctx, table, end, rowTop, rowBottom)) return end;
        return rowBottom;
    }

    /**
     * nextPartTop 도움: 조각이 끝난 행의 남은 빈 자리를 다음 쪽에 둘지. 자르는 위치에 걸친 칸이 모두 한 행짜리 가운데
     * 정렬이고, 남은 빈 높이(자르는 위치 ~ 행 아래 경계)가 그 칸들의 줄 하나와 줄 간격(가장 큰 값)보다 크면, 한컴
     * 2024는 그 빈 자리를 다음 쪽(다음 단) 맨 위에 그린다. 남은 자리가 줄 하나보다 작으면 전처럼 건너뛴다.
     */
    private static boolean centeredRestCarries(RenderContext ctx, TableControl table, double end, double rowTop,
            double rowBottom) {
        TableGeometry g = geometry(ctx, table);
        int nRows = g.rowY.size() - 1;
        double pitch = 0;
        boolean any = false;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double top = g.rowY.get(r0);
            double bottom = g.rowY.get(r1);
            if (!(top < end && bottom > end)) continue;
            if (bottom > rowBottom + 1 || top < rowTop - 1) continue;
            if (c.vertAlign != 1) continue;
            any = true;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            for (Paragraph para : table.lists.get(c.listIndex)) {
                for (LineSeg seg : para.lineSegs) pitch = Math.max(pitch, (double) (seg.lineHeight + seg.lineSpacing));
            }
        }
        return any && pitch > 0 && rowBottom - end > pitch;
    }

    /**
     * Where the last part of a table ends when it starts at `from` inside its last row:
     * below the cells' remaining lines instead of at the stored row bottom. Hancom stores the
     * row of a split cell as tall as both parts including the unused room at the bottom of
     * the earlier page; on the new page the row takes only what its remaining lines need.
     * Returns the full table height when `from` is not inside the last row.
     */
    /**
     * Where the part after a filled part (see partFill) starts: at the filled end, within the row,
     * above any line that still has to be drawn at the top of the next part, and by no more than
     * the row's spare height.
     * [한글] 행 안에서 끊긴 조각을 쪽 끝까지 늘려 그리면(partFill), 한컴 2024는 그 늘린 만큼 나뉜 행의 높이를
     * 이 쪽에서 쓴 것으로 친다. 다음 조각은 늘린 아래 끝에서 시작한다. 다만
     *  - 행 아래 경계를 넘지 않는다,
     *  - 다 그리지 못하고 넘어가는 줄은 다음 조각 맨 위에 그려져야 하므로 그 줄 아래 끝보다 위에서 시작한다,
     *  - 행의 저장 높이 가운데 내용(줄 + 아래 여백) 아래 남는 자리보다 많이 쓰지 않는다,
     *  - 여러 행에 걸친 칸이나 개체를 담은 칸이 걸리면 쓰지 않는다,
     *  - 다음 조각 맨 위로 내려 그리는 줄(drawSlice 의 shift)부터 칸 내용 끝까지가 남은 행(시작 ~ 행 아래
     *    경계)에 위 여백과 함께 들어가야 한다. 들어가지 않으면 칸 맨 아래 줄이 아래 테두리에 걸려 잘린다.
     */
    /**
     * 행 안에서 끊긴 조각의 끝(end)이 늘려 그릴 끝(target, partFill 과 같은 자리)보다 아래이면, 이 조각에 그리는 줄이
     * 모두 target 위에서 끝날 때 조각 끝을 target 으로 올린다. 아니면 end 를 그대로 돌려준다.
     */
    public static double pulledPartEnd(RenderContext ctx, TableControl table, double sliceTop, double end, double target) {
        return pulledPartEnd(ctx, table, sliceTop, end, target, null);
    }

    /** lineBelow 가 있으면, 이 조각에 그리는 줄이 target 아래까지 내려와서 올리지 못했을 때 lineBelow[0] 을 true 로 둔다. */
    public static double pulledPartEnd(RenderContext ctx, TableControl table, double sliceTop, double end, double target,
            boolean[] lineBelow) {
        if (lineBelow != null) lineBelow[0] = false;
        // [한글] 셀 단위로 나뉘는 표가 행 안에서 끊길 때, 자르는 위치가 쪽 끝 바로 위(본문 아래에서 1pt + 아래 바깥
        // 여백 안쪽)에 오면 한컴 2024는 그 조각을 늘려 그리는 끝에서 끝내고 다음 조각도 거기서 시작한다. 다음 쪽으로
        // 넘어가는 줄은 다음 조각 맨 위에 그려지므로 자리는 같고, 다음 쪽 첫 행이 그만큼 길어진다. 이 조각에 그리는
        // 줄이 그 끝 아래까지 내려오면 줄이 잘리므로 그대로 둔다. 개체를 품은 칸이 걸리면 그대로.
        if (table.pageBreak != 2 || target >= end - 0.5 || target <= sliceTop + 1) return end;
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        int at = Lists.upperBound(g.rowY, end);
        if (at >= g.rowY.size() || at == 0 || g.rowY.get(at - 1) >= end - 1) return end; // 행 경계에서 끊김
        double rowTop = g.rowY.get(at - 1);
        if (target <= rowTop + 1) return end;
        // 이 행에 남은 것이 없으면(다음 조각이 행 아래에서 시작) 개체를 품은 칸도 막지 않는다 (doc02 72쪽).
        // Cells holding objects do not matter when nothing of the row is left for the next part.
        final boolean restEmpty = nextPartTop(ctx, table, end, true) > end + 0.5;
        double lifted = target;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double cellTop = g.rowY.get(r0);
            double cellBottom = g.rowY.get(r1);
            if (!(cellTop < end && cellBottom > end)) continue;
            // 여러 행에 걸친 칸도 그 칸의 줄이 이 조각에서 target 아래까지 내려오지 않으면 막지 않는다 (아래 줄 검사).
            // 한컴 2024는 왼쪽 항목 칸이 여러 행에 걸친 표도 빈 자리에서 끊긴 조각을 늘려 그리는 끝에서 끝낸다.
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            for (int k = 0; k < list.size(); k++) {
                if (holdsObjectPara(list.get(k)) && !restEmpty) return end;
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double b = cellTop + pad[2] + tops.get(k).get(i) + segs.get(i).lineHeight;
                    // 이 조각에 그리는 줄(end 위에서 끝남)이 target 아래까지 내려오면 올리지 않는다. 3 HU 안은 반올림
                    // 차이로 보고 그 줄 아래 끝까지만 올린다 (n029 129쪽: 2 HU 넘는 줄을 한컴 2024가 이 쪽에 둠).
                    if (b <= end + 0.5 && b > target + 0.5) {
                        if (b <= target + 3) {
                            lifted = Math.max(lifted, b);
                            continue;
                        }
                        if (lineBelow != null) lineBelow[0] = true;
                        return end;
                    }
                }
            }
        }
        return lifted;
    }

    public static double filledPartTop(RenderContext ctx, TableControl table, double end, double fill) {
        return filledPartTop(ctx, table, end, fill, null);
    }

    /** carry: the next part's carried lines (carriedLines), which also have to fit in the rest of the row. */
    public static double filledPartTop(RenderContext ctx, TableControl table, double end, double fill, double[] carry) {
        // [한글] 쪽 끝에 딱 맞게 끊겨 늘릴 것이 없어도(fill 0), 넘어가는 줄 위에 여백까지 두려고 시작을 올리는 일은 필요하다.
        // A part that already ends at the page end (fill 0) may still need an earlier start for the padding above a moved line.
        if (fill < 0 || (fill <= 0 && (table.pageBreak != 2 || table.cells.size() == 1 || carry == null))) return end;
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        int at = Lists.upperBound(g.rowY, end);
        if (at >= g.rowY.size() || at == 0 || g.rowY.get(at - 1) >= end - 1) return end;
        double rowTop = g.rowY.get(at - 1);
        double rowBottom = g.rowY.get(at);
        double floor = rowTop + 1; // 이 조각에 그린 줄의 가장 아래 끝: 다음 조각은 그 위에서 시작하지 않는다
        double need = 1e18;        // 넘어가는 줄 위에 칸 위 여백까지 두려면 여기서 시작해야 한다
        double top = Math.min(end + fill, rowBottom);
        double contentBottom = rowTop; // 칸 내용(위에서부터 채운 줄 + 아래 여백)의 가장 아래
        boolean anyCarried = false; // 다 그리지 못하고 다음 조각으로 넘어가는 줄이 있는 칸이 있는가
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double cellTop = g.rowY.get(r0);
            double cellBottom = g.rowY.get(r1);
            if (!(cellTop < end && cellBottom > end)) continue;
            final boolean spans = cellBottom > rowBottom + 1 || cellTop < rowTop - 1;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            final int ci = cellIndex(table, c);
            final double moved = carry != null && ci < carry.length ? carry[ci] : -1;
            double lead = 0;  // 넘어가는 첫 줄이 새 쪽 맨 위에 두는 문단 위 간격 (저장된 줄 위치)
            double firstA = -1; // 이 조각에서 다 그리지 못한 첫 줄의 위
            double cellBottomContent = cellTop; // 이 칸 내용(줄 + 아래 여백)의 아래
            DoubleList anchorsOf = new DoubleList();
            for (int k = 0; k < list.size(); k++) {
                if (holdsObjectPara(list.get(k))) {
                    // [한글] 자르는 위치를 가로지르는 떠 있는 개체가 있거나 행이 한 쪽 반보다 더 남았으면 쓰지 않는다. 개체가 모두 자르는
                    // 위치 위나 아래에 있으면 글만 있는 칸과 같다 (6712, 10235, 9038의 한컴 PDF).
                    // Not used when a floating object crosses the cut or more than a page and a half of the row is left;
                    // objects wholly above or below the cut change nothing.
                    if (tops.get(k).isEmpty() || rowBottom - end > ctx.bodyHeight * 1.5) return end;
                    boolean past = false;
                    if (anchorsOf.isEmpty()) {
                        anchorsOf = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
                    }
                    for (ParagraphRenderer.FloatSpot s : ParagraphRenderer.floatSpots(ctx, list.get(k),
                            cellTop + pad[2] + anchorsOf.get(k), 0, innerW, -1e18)) {
                        if (s.y < end - 1 && s.y + s.height > end + 0.5) {
                            past = true;
                        }
                    }
                    if (past) return end;
                }
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = cellTop + pad[2] + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (b > end + 0.5) {
                        // [한글] 다음 조각이 넘어가는 줄을 carry 로 받을 수 있으면(이어지는 조각) 시작을 그 줄 아래 끝 위로
                        // 묶지 않는다: 한컴 2024는 늘린 끝에서 시작하고 그 줄을 다음 조각 맨 위에 내려 그린다
                        // (carryCrossing). 첫 조각은 carry 를 넘기지 않으므로 전처럼 그 줄 아래 끝보다 위에서 시작한다.
                        // With a carry list the start is not held above the line; carryCrossing moves the line.
                        // [한글] 글자처럼 놓인 개체의 줄은 내려 그리지 않으므로 그 줄 위 끝보다 아래에서 시작하면 개체가 가려진다 (n084의 그림).
                        // The line of an inline object is not moved, so starting below its top would hide the object.
                        // 남은 행에 그 줄이 넉넉히(2000 이상 남게) 들어가면 다음 조각 맨 위에 놓이므로 괜찮다 (10235). It is fine while the rest of the row still holds the line.
                        boolean stillFits = segs.get(i).lineHeight + 2000 <= rowBottom - Math.min(end + fill,
                                rowBottom);
                        if (holdsObjectPara(list.get(k)) && segs.get(i).lineHeight > 3000 && !stillFits) {
                            top = Math.min(top, Math.max(end, a));
                        } else if (carry == null) {
                            top = Math.min(top, b - 1);
                        }
                        if (firstA < 0 || a < firstA) {
                            firstA = a;
                            lead = i == 0 && k > 0 && !list.get(k - 1).lineSegs.isEmpty() && segs.get(i).vertPos > 0
                                    && segs.get(i).vertPos <= 1000
                                    && segs.get(i).vertPos < Lists.back(list.get(k - 1).lineSegs).vertPos
                                    ? segs.get(i).vertPos : 0;
                        }
                    }
                    // 앞 조각에서 밀려 넘어온 줄(carry)은 이 조각에 그리지 않았으므로 세지 않는다.
                    else if (!(moved >= 0 && a >= moved - 0.5)) floor = Math.max(floor, b);
                    cellBottomContent = Math.max(cellBottomContent, b + pad[3]);
                }
            }
            if (!spans) contentBottom = Math.max(contentBottom, cellBottomContent);
            // [한글] 이 조각에서 밀려 그려지지 않은 줄(carriedLines)도 다음 조각 맨 위에 그려지므로 같이 센다.
            if (moved >= 0 && (firstA < 0 || moved < firstA)) firstA = moved;
            if (firstA >= 0 && !spans) anyCarried = true;
            if (firstA >= 0) {
                // 시작이 그 줄 위보다 아래면 그 줄은 내려 그려진다: 남은 행에 그 줄부터 내용 끝 + 위 여백이 들어가야 한다.
                double fit = cellBottom - (cellBottomContent - firstA) - pad[2] - lead;
                need = Math.min(need, fit);
            }
        }
        // [한글] 넘어가는 줄을 다음 조각 맨 위에 내려 그리는 경우에는 fit 만 따지고, 행의 남는 자리 한도는 두지 않는다.
        if (!(carry != null && anyCarried)) top = Math.min(top, end + Math.max(0.0, rowBottom - contentBottom));
        if (need < top) top = need;
        final double start = Math.max(Math.min(end, floor), top);
        // [한글] 늘릴 것이 없을 때(fill 0)는 여백과 문단 간격만큼만 올린다 (한 쪽보다 긴 줄에서 제자리에 머물지 않게).
        return fill <= 0 && end - start > 1500 ? end : start;
    }

    /**
     * [한글] 줄과 줄 사이의 빈 자리(문단 간격 등)에서 끝난 조각 다음에는, 넘어가는 첫 줄이 새 쪽에서 칸 위 여백과 문단 위
     * 간격만 두고 시작한다. 그 사이 남은 빈 자리는 다음 쪽에 넘기지 않는다 (doc01 5쪽). 떠 있는 개체가 끝을 가로지르면 -1.
     * Start of the part after one that ended in the space between lines at `end`; -1 when an object crosses it.
     */
    public static double gapStart(RenderContext ctx, TableControl table, double end) {
        final TableGeometry g = geometry(ctx, table);
        final int nCols = g.colX.size() - 1;
        final int nRows = g.rowY.size() - 1;
        double start = 1e18;
        for (TableCell c : table.cells) {
            final int r0 = Math.min(c.row, nRows);
            final int r1 = Math.min(c.row + c.rowSpan, nRows);
            final double cellTop = g.rowY.get(r0);
            if (!(cellTop < end && g.rowY.get(r1) > end)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            final int[] pad = padding(table, c);
            final int c0 = Math.min(c.col, nCols);
            final int c1 = Math.min(c.col + c.colSpan, nCols);
            final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            final DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
            for (int k = 0; k < list.size(); k++) {
                // 떠 있는 개체가 끝을 가로지르면 빈 자리가 아니다.
                for (ParagraphRenderer.FloatSpot sp : ParagraphRenderer.floatSpots(ctx, list.get(k), cellTop + pad[2] + anchors.get(k), 0, innerW)) {
                    if (sp.y < end - 1 && sp.y + sp.height > end + 1) return -1;
                }
            }
            for (int k = 0; k < list.size(); k++) {
                if (tops.get(k).isEmpty()) continue;
                boolean found = false;
                for (int i = 0; i < tops.get(k).size() && !found; i++) {
                    final double a = cellTop + pad[2] + tops.get(k).get(i);
                    if (a < end - 0.5) continue;
                    final double lead = i == 0 ? Math.max(0, ctx.paraShape(list.get(k).paraShapeId).spacingBefore) : 0;
                    start = Math.min(start, a - pad[2] - lead);
                    found = true;
                }
                if (found) break;
            }
        }
        return start > end && start - end <= 2000 ? start : end;
    }

    /**
     * Records in {@code carry} the lines crossing {@code end} (or below it) that end above the next
     * part's start {@code top}, so the next part draws them at its top (cells already carried stay).
     * [한글] 다음 조각 시작이 이 조각에서 다 그리지 못한 줄의 아래 끝보다 아래면, 그 줄은 다음 조각의 걸친 줄 규칙으로
     * 찾을 수 없다. 그 줄 위를 carry 에 적어 다음 조각 맨 위에 내려 그리게 한다.
     */
    public static double[] carryCrossing(RenderContext ctx, TableControl table, double end, double top, double[] carry) {
        if (top <= end + 0.5) return carry;
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        carry = sizedCarry(carry, table.cells.size());
        for (int ci = 0; ci < table.cells.size(); ci++) {
            if (carry[ci] >= 0) continue;
            TableCell c = table.cells.get(ci);
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double cellTop = g.rowY.get(r0);
            double cellBottom = g.rowY.get(r1);
            if (!(cellTop < end && cellBottom > top)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            boolean found = false;
            for (int k = 0; k < list.size() && !found; k++) {
                if (holdsObjectPara(list.get(k))) break;
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = cellTop + pad[2] + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (b <= end + 0.5) continue;
                    // 다음 조각 시작(top) 위에서 끝나는 줄은 다음 조각에서 걸친 줄로 잡히지 않으니 carry 로 넘긴다.
                    if (b <= top + 0.5) carry[ci] = a;
                    found = true;
                    break;
                }
            }
        }
        return carry;
    }

    /** [한글] carry 를 칸 수만큼 늘린 배열 (새 칸은 -1). null 은 빈 것으로 본다 (C++ vector::resize 와 같음). */
    static double[] sizedCarry(double[] carry, int n) {
        if (carry != null && carry.length >= n) return carry;
        double[] out = new double[n];
        java.util.Arrays.fill(out, -1.0);
        if (carry != null) System.arraycopy(carry, 0, out, 0, carry.length);
        return out;
    }

    /**
     * [한글] 나뉜 조각이 쪽 끝(본문 아래에서 아래 바깥 여백을 뺀 곳)에서 더 띄우는 만큼: 1pt(100). 자동 조정을 끈 표
     * (noAdjust)는 띄우지 않는다. The gap a part keeps above the page end besides the bottom outer margin.
     */
    public static double partGap(TableControl table) { return table.noAdjust ? 0.0 : 100.0; }

    /**
     * [한글] 행 경계(end)에서 끊긴 조각을 쪽 끝까지 늘리면(fill), 그 경계를 가로지르는 걸친 칸은 늘린 자리에 온전히 들어가는
     * 줄까지 이 쪽에 둔다 (n061 552쪽의 한컴 2024 PDF). 이 칸의 글이 끝나는 자리를 돌려주고, 다음 줄의 위를 next[0] 에 적는다.
     */
    public static double filledCellEnd(RenderContext ctx, TableControl table, int ci, double sliceTop, double end, double fill,
            double[] next) {
        if (table.pageBreak != 2 || fill <= 1 || end <= 0) return end;
        final TableGeometry g = geometry(ctx, table);
        boolean onRow = false;
        for (int q = 0; q < g.rowY.size(); q++) onRow = onRow || Math.abs(g.rowY.get(q) - end) <= 1;
        if (!onRow) return end;
        final int nRows = g.rowY.size() - 1;
        final int nCols = g.colX.size() - 1;
        final TableCell c = table.cells.get(ci);
        final double cellTop = g.rowY.get(Math.min(c.row, nRows));
        final double cellBottom = g.rowY.get(Math.min(c.row + c.rowSpan, nRows));
        if (cellTop < sliceTop - 1 || cellTop >= end - 1 || cellBottom <= end + 1) return end;
        if (c.listIndex < 0 || c.listIndex >= table.lists.size()) return end;
        final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
        for (Paragraph p : list) if (holdsObjectPara(p)) return end;
        final int[] pad = padding(table, c);
        final int c0 = Math.min(c.col, nCols);
        final int c1 = Math.min(c.col + c.colSpan, nCols);
        final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
        final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
        double drawn = end;
        double after = cellBottom; // 남은 줄이 없으면 다음 조각에는 이 칸의 글이 없다
        for (int k = 0; k < list.size() && after >= cellBottom; k++) {
            final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                final double a = cellTop + pad[2] + tops.get(k).get(i);
                final double b = a + segs.get(i).lineHeight;
                if (b <= end + 0.5) continue;
                if (b + pad[3] > end + fill + 0.5) {
                    after = a;
                    break;
                }
                drawn = b;
            }
        }
        if (drawn > end && next != null) next[0] = after;
        return drawn;
    }

    /** [한글] filledCellEnd 로 더 그린 칸마다 다음 조각(top 에서 시작)의 첫 줄을 carry 에 적는다. 늘린 배열을 돌려준다. */
    public static double[] carryFilled(RenderContext ctx, TableControl table, double sliceTop, double end, double fill, double top,
            double[] carry) {
        for (int ci = 0; ci < table.cells.size(); ci++) {
            double[] next = {-1};
            filledCellEnd(ctx, table, ci, sliceTop, end, fill, next);
            if (next[0] < 0) continue;
            carry = sizedCarry(carry, table.cells.size());
            carry[ci] = Math.max(next[0], top);
        }
        return carry;
    }

    /** [한글] end 위에서 시작해 next 를 지나 아래로 걸친 칸이 있는가. / Whether a cell runs from above end to below next. */
    public static boolean spansPast(RenderContext ctx, TableControl table, double end, double next) {
        final TableGeometry g = geometry(ctx, table);
        final int nRows = g.rowY.size() - 1;
        for (TableCell c : table.cells) {
            if (g.rowY.get(Math.min(c.row, nRows)) < end && g.rowY.get(Math.min(c.row + c.rowSpan, nRows)) > next + 1) return true;
        }
        return false;
    }

    /**
     * [한글] 빈 자리를 건너뛰어 행 경계 next 에서 이어지는 표: 걸친 칸에 남은 줄이 다음 조각에 들어가지 않으면 걸친 마지막 행을 키운다.
     * When the next part starts at the row edge next, the last row of a spanning cell grows to hold the lines left in it.
     */
    public static void growSpans(RenderContext ctx, TableControl table, double end, double next, double[] carry) {
        if (next <= end + 0.5) return;
        geometry(ctx, table);
        final TableGeometry g = ctx.tableGeometries.get(table);
        final int nRows = g.rowY.size() - 1;
        final int nCols = g.colX.size() - 1;
        boolean onRow = false;
        for (int q = 0; q < g.rowY.size(); q++) onRow = onRow || Math.abs(g.rowY.get(q) - next) <= 0.5;
        if (next >= g.rowY.back() - 1 || !onRow) return;
        for (int ci = 0; ci < table.cells.size(); ci++) {
            final TableCell c = table.cells.get(ci);
            final int r0 = Math.min(c.row, nRows);
            final int r1 = Math.min(c.row + c.rowSpan, nRows);
            final double cellTop = g.rowY.get(r0);
            final double cellBottom = g.rowY.get(r1);
            if (r1 - r0 < 2 || cellTop >= end || cellBottom <= next + 1) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            final ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            final int[] pad = padding(table, c);
            final int c0 = Math.min(c.col, nCols);
            final int c1 = Math.min(c.col + c.colSpan, nCols);
            final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            final ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            double first = carry != null && ci < carry.length && carry[ci] >= 0 ? carry[ci] : -1;
            double last = -1;
            boolean object = false;
            for (int k = 0; k < list.size() && !object; k++) {
                object = holdsFloat(list.get(k));
                final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    final double a = cellTop + pad[2] + tops.get(k).get(i);
                    final double b = a + segs.get(i).lineHeight;
                    if (first < 0 && b > end + 0.5) first = a;
                    if (first >= 0) last = Math.max(last, b);
                }
            }
            if (object || first < 0) continue;
            final double by = next + pad[2] + (last - first) + pad[3] - cellBottom;
            if (by <= 1 || by > ctx.bodyHeight) continue;
            for (int r = r1; r <= nRows; r++) g.rowY.set(r, g.rowY.get(r) + by);
        }
    }

    /**
     * [한글] 여러 행에 걸친 칸은 저장 높이가 그 행들의 높이 합을 정한다. end 에서 끝난 조각이 쪽 끝까지 늘어났거나(fill)
     * 남은 빈 자리를 건너뛰었으면(next) 그만큼을 이미 쓴 것이므로, 걸친 마지막 행을 그만큼 줄이거나 늘려 합을 맞춘다.
     */
    public static void settleSpans(RenderContext ctx, TableControl table, double end, double next, double fill) {
        geometry(ctx, table);
        final TableGeometry g = ctx.tableGeometries.get(table);
        final int nRows = g.rowY.size() - 1;
        final double extra = end + fill - next;
        if (g.taken.size() < table.cells.size()) g.taken.resize(table.cells.size(), 0.0);
        final java.util.TreeSet<Integer> lasts = new java.util.TreeSet<>();
        for (int i = 0; i < table.cells.size(); i++) {
            final TableCell c = table.cells.get(i);
            final int r0 = Math.min(c.row, nRows);
            final int r1 = Math.min(c.row + c.rowSpan, nRows);
            if (r1 - r0 < 2 || g.rowY.get(r0) >= end - 1 || g.rowY.get(r1) <= next + 1) continue;
            g.taken.set(i, g.taken.get(i) + extra);
            if (g.rowY.get(r1 - 1) >= next - 1) lasts.add(r1 - 1);
        }
        // 그 행을 지나는 걸친 칸 모두의 저장 높이를 지키는 만큼 바꾼다. 줄일 때는 spare 까지만 줄인다.
        for (int r : lasts) {
            double least = -1e18;
            boolean ends = false;
            boolean filledSpan = false;
            for (int i = 0; i < table.cells.size(); i++) {
                final TableCell c = table.cells.get(i);
                final int r0 = Math.min(c.row, nRows);
                final int r1 = Math.min(c.row + c.rowSpan, nRows);
                if (r1 - r0 < 2 || r0 > r || r1 <= r) continue;
                final double over = g.rowY.get(r1) - g.rowY.get(r0) - (c.height - g.taken.get(i));
                least = Math.max(least, -over);
                ends = true;
                if (r1 == r + 1 && Math.abs(over - g.taken.get(i)) <= 2) filledSpan = true;
            }
            if (!ends) continue;
            double spare = g.spare.isEmpty() ? 0 : g.spare.get(r);
            // 행들의 합이 처음부터 걸친 칸의 저장 높이와 같으면 마지막 행이 나머지를 이미 갖고 있는 것이다 (n028 36쪽).
            if (filledSpan) spare = Math.max(spare, g.rowY.get(r + 1) - g.rowY.get(r));
            // [한글] 그 행만의 칸이 저장한 높이와 글이 들어갈 높이보다는 줄이지 않는다 (issue9353 문서: 뒤쪽 행의 글이 가려짐).
            for (TableCell c : table.cells) {
                if (spare <= 0) break;
                if (c.row != r || c.rowSpan != 1 || c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
                final int nCols = g.colX.size() - 1;
                final int[] pad = padding(table, c);
                final int c0 = Math.min(c.col, nCols);
                final int c1 = Math.min(c.col + c.colSpan, nCols);
                final double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
                final double own = Math.max((double) c.height, textHeight(ctx, c, table.lists.get(c.listIndex), innerW) + pad[2] + pad[3]);
                spare = Math.min(spare, Math.max(0.0, g.rowY.get(r + 1) - g.rowY.get(r) - own));
            }
            final double by = Math.max(least, -spare);
            if (Math.abs(by) <= 1) continue;
            if (g.spare.size() < nRows) g.spare.resize(nRows, 0.0);
            g.spare.set(r, Math.max(0.0, g.spare.get(r) + by));
            for (int k = r + 1; k <= nRows; k++) g.rowY.set(k, g.rowY.get(k) + by);
        }
    }

    /** [한글] end 에서 끝난 조각 뒤에 next 에서 이어질 때, 나뉜 마지막 행에서 내용 말고 더 쓴 높이 (used 에 더할 값). */
    public static double usedRest(RenderContext ctx, TableControl table, double from, double end, double fill, double next) {
        final TableGeometry g = geometry(ctx, table);
        final int nRows = g.rowY.size() - 1;
        final double total = g.rowY.back();
        if (nRows <= 0 || end <= g.rowY.get(nRows - 1) + 1 || end >= total - 1) return 0;
        // [한글] 나뉜 채 저장한 표는 첫 조각의 높이를 표 높이로 저장하므로 그 높이까지 쓴 것이다.
        final double stored = table.placement.height;
        double bottom = end + fill;
        if (from <= 0 && stored > end + 1 && stored < total - 1) bottom = Math.max(bottom, stored);
        return Math.max(0.0, bottom - Math.max(end, next));
    }

    /** Index of a cell in table.cells (by identity), or the list size when absent. */
    private static int cellIndex(TableControl table, TableCell c) {
        for (int i = 0; i < table.cells.size(); i++) {
            if (table.cells.get(i) == c) return i;
        }
        return table.cells.size();
    }

    /**
     * [한글] 이 조각에서 앞 조각의 줄을 맨 위로 내려 그리면(drawSlice 의 shift) 그 칸의 줄이 모두 그만큼 밀린다.
     * 밀린 자리가 조각 끝(end) 아래로 나가 그려지지 않는 첫 줄이, 원래 자리로는 end 안이면(그래서 다음 조각의
     * 걸친 줄 규칙으로도 찾지 못하면) 그 줄의 위를 칸마다 돌려준다. 다음 조각은 그 줄부터 맨 위로 내려 그린다.
     * Lines moved down to the top of this part push the cell's later lines down; the first one pushed
     * below `end` though stored above it is returned per cell, for the next part to draw at its top.
     */
    /**
     * The start of the next part, moved up from {@code top} (not above lines {@code end} already
     * drew whole) so that the lines moved down to its top still fit inside their row.
     * [한글] 다음 조각 맨 위로 내려 그릴 줄(앞 조각에서 넘어온 줄, 없으면 시작에 걸친 첫 줄)부터 칸 내용 끝까지가 남은
     * 행에 위 여백과 함께 들어가지 않으면 시작을 그만큼 올린다. 이 조각에서 이미 그린 줄이 다시 그려지면 그대로 둔다.
     */
    public static double carryFitTop(RenderContext ctx, TableControl table, double top, double end, double[] carry) {
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        if (top >= g.rowY.back() - 1 || end > top + 0.5) return top;
        double result = top;
        boolean atEdge = false;
        for (int q = 0; q < g.rowY.size() && top > end + 0.5; q++) atEdge = atEdge || Math.abs(g.rowY.get(q) - top) <= 0.5;
        double grow = 0;         // 들어가지 않는 만큼 (한 행짜리 칸)
        int growRow = -1;
        for (int ci = 0; ci < table.cells.size(); ci++) {
            TableCell c = table.cells.get(ci);
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double cellTop = g.rowY.get(r0);
            double cellBottom = g.rowY.get(r1);
            if (!(cellTop < top - 1 && cellBottom > top + 1)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            double first = carry != null && ci < carry.length && carry[ci] >= 0 && carry[ci] < top - 0.5 ? carry[ci] : -1;
            double contentEnd = -1;
            double lead = 0;     // 첫 줄이 문단의 첫 줄이면 그 문단 위 간격
            for (int k = 0; k < list.size(); k++) {
                if (holdsFloat(list.get(k))) return top;
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = cellTop + pad[2] + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (first < 0 && a < top - 0.5 && b > top + 0.5) first = a;
                    // 시작보다 아래에 있는 첫 줄도 위 여백과 문단 위 간격 아래로 내려 그린다 (firstLineDrop).
                    if (first < 0 && b > top + 0.5 && a >= top - 0.5) {
                        first = a;
                        lead = i == 0 ? leadingSpace(ctx, list.get(k), segs.get(0)) : 0;
                    }
                    contentEnd = Math.max(contentEnd, b);
                }
            }
            if (first < 0 || contentEnd < 0) continue;
            // 내려 그린 뒤 마지막 줄 아래 끝: contentEnd + (top + 위 여백 - first)
            double over = contentEnd + (top + pad[2] + lead - first) + Math.max(0, pad[3]) - cellBottom;
            // 빈 자리를 건너뛰어 행 경계에서 시작하면 여러 행에 걸친 칸은 걸친 마지막 행이 커진다 (growSpans).
            // From a row edge below the cut a cell spanning rows makes its last row grow instead.
            if (r1 - r0 > 1 && atEdge) continue;
            if (over > 0.5) result = Math.min(result, top - over);
            // (시작에 걸쳤지만 넘어온 줄이 아니면 앞 조각에서 이미 그린 줄이므로 세지 않는다. 한 쪽을 넘게 남은 행도 다음 쪽에서 다시 본다)
            final boolean goesOn = (first >= top - 0.5 || (carry != null && ci < carry.length && carry[ci] >= 0))
                    && cellBottom - top <= ctx.bodyHeight;
            if (goesOn && over > grow && r1 - r0 == 1) {
                grow = over;
                growRow = r0;
            }
        }
        if (result >= top - 0.5) return top;
        // [한글] 올린 시작과 이 조각 끝 사이에 이 조각에서 이미 그린 줄(아래 끝이 그 사이)이 있으면 다시 그려지므로 올리지 않는다.
        for (int ci = 0; ci < table.cells.size(); ci++) {
            TableCell c = table.cells.get(ci);
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double cellTop = g.rowY.get(r0);
            double cellBottom = g.rowY.get(r1);
            if (!(cellTop < top + 1 && cellBottom > result - 1)) continue;
            if (cellTop > result - 1) return top;  // 올린 자리 안에서 시작하는 칸
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            double carried = carry != null && ci < carry.length ? carry[ci] : -1;
            for (int k = 0; k < list.size(); k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = cellTop + pad[2] + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (carried >= 0 && a >= carried - 0.5) continue;  // 넘어온 줄은 이 조각에서 그리지 않았다
                    if (b > result + 0.5 && b <= end + 0.5) {
                        // [한글] 시작을 올릴 수 없으면 그 행을 모자란 만큼 키운다. 그러지 않으면 내려 그린 칸의 마지막 줄이 행 아래
                        // 경계에서 잘린다 (pps_design_eval 15쪽).
                        if (growRow >= 0) {
                            final TableGeometry own = ctx.tableGeometries.get(table);
                            for (int r = growRow + 1; r <= nRows; r++) own.rowY.set(r, own.rowY.get(r) + grow);
                        }
                        return top;
                    }
                }
            }
        }
        return result;
    }

    public static double[] carriedLines(RenderContext ctx, TableControl table, double sliceTop, double end,
            double[] carry) {
        double[] out = new double[table.cells.size()];
        java.util.Arrays.fill(out, -1.0);
        if (sliceTop <= 0) return out;
        TableGeometry g = geometry(ctx, table);
        int nCols = g.colX.size() - 1;
        int nRows = g.rowY.size() - 1;
        for (int ci = 0; ci < table.cells.size(); ci++) {
            TableCell c = table.cells.get(ci);
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            double cellTop = g.rowY.get(r0);
            double cellBottom = g.rowY.get(r1);
            if (!(cellTop < sliceTop - 1 && cellBottom > end + 0.5)) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            boolean object = false;
            for (Paragraph para : list) object = object || holdsObjectPara(para);
            if (object) continue;
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            double contentTop = cellTop + pad[2];
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            // 이 조각에서 맨 위로 내려 그리는 양 (drawSlice 와 같은 규칙)
            double shift = 0;
            if (carry != null && ci < carry.length && carry[ci] >= 0 && carry[ci] < sliceTop - 0.5) {
                shift = sliceTop + pad[2] - carry[ci];
            }
            for (int k = 0; k < list.size() && shift <= 0 && !startsAtLine(carry, ci, sliceTop); k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (b - a >= end - sliceTop) continue;
                    if (a < sliceTop - 0.5 && b > sliceTop + 0.5) {
                        shift = sliceTop + pad[2] - a;
                        break;
                    }
                }
            }
            if (shift <= 0 && !startsAtLine(carry, ci, sliceTop)) shift = firstLineDrop(ctx, table, list, tops, innerW, contentTop, sliceTop, pad[2]);
            if (shift <= 0.5) continue;
            boolean found = false;
            for (int k = 0; k < list.size() && !found; k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (b + shift <= end + 0.5) continue;
                    // 원래 자리로도 end 에 걸치거나 아래면 다음 조각의 걸친 줄 규칙이 찾는다.
                    if (b <= end + 0.5 && a + shift > sliceTop) out[ci] = a;
                    found = true;
                    break;
                }
            }
        }
        return out;
    }

    public static double tailBottom(RenderContext ctx, TableControl table, double from) {
        return tailBottom(ctx, table, from, null);
    }

    public static double tailBottom(RenderContext ctx, TableControl table, double from, double[] carry) {
        return tailBottom(ctx, table, from, carry, 1e18);
    }

    /**
     * used: how much of the row's stored height the earlier parts took beyond their content; the last part
     * keeps the rest of the stored height. [한글] 한컴 2024는 저장 높이에서 그만큼 뺀 나머지와 남은 줄 높이 가운데 큰 쪽을 쓴다.
     */
    public static double tailBottom(RenderContext ctx, TableControl table, double from, double[] carry, double used) {
        // [한글] 여러 쪽으로 나뉜 마지막 행의 남은 부분 높이. 한컴은 나뉜 칸의 행 높이를 앞 쪽의 남는
        // 자리까지 더해 저장하므로, 새 쪽에서는 남은 줄이 필요한 만큼만 차지하게 줄인다.
        TableGeometry g = geometry(ctx, table);
        double total = g.rowY.back();
        int nRows = g.rowY.size() - 1;
        int nCols = g.colX.size() - 1;
        if (from <= 0 || nRows <= 0) return total;
        double rowTop = g.rowY.get(nRows - 1);
        if (!(from > rowTop + 1 && from < total - 1)) return total;
        double bottom = from;
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, nRows);
            int r1 = Math.min(c.row + c.rowSpan, nRows);
            if (r1 != nRows) continue;
            double top = g.rowY.get(r0);
            if (top >= from) return total; // a cell that starts below the cut: keep the row as stored
            // (쪽에서 나뉜 칸은 정렬과 관계없이 위에서부터 채워진다 — drawSlice 참고)
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            int[] pad = padding(table, c);
            int c0 = Math.min(c.col, nCols);
            int c1 = Math.min(c.col + c.colSpan, nCols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            double contentTop = top + pad[2];
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, innerW, tops);
            // [한글] 앞 조각 끝에 걸쳐 이 조각 맨 위(위 여백 아래)로 내려 그리는 줄이 있으면 그만큼 아래로
            // 밀린 위치로 잰다 (drawSlice 와 같은 규칙). 밀린 만큼 빼고 재면 마지막 줄이 잘린다.
            // Lines moved down to start this part (as drawSlice draws them) are measured where drawn.
            double shift = 0;
            // 앞 조각에서 그리지 못하고 넘어온 줄(carriedLines)이 있으면 그 줄을 맨 위로 내린다 (drawSlice 와 같음).
            int ci = cellIndex(table, c);
            boolean hasCarry = carry != null && ci < carry.length && carry[ci] >= 0;
            if (hasCarry && carry[ci] < from - 0.5) shift = from + pad[2] - carry[ci];
            for (int k = 0; k < list.size() && shift <= 0 && !startsAtLine(carry, ci, from); k++) {
                if (holdsObjectPara(list.get(k))) continue;
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    if (a < from - 0.5 && b > from + 0.5) {
                        shift = from + pad[2] - a;
                        break;
                    }
                }
            }
            if (shift <= 0 && !startsAtLine(carry, ci, from)) shift = firstLineDrop(ctx, table, list, tops, innerW, contentTop, from, pad[2]);
            final double nestedDrop = nestedPartDrop(ctx, list, tops, innerW, contentTop, from, pad[2]);
            shift = Math.max(0.0, shift);
            for (int k = 0; k < list.size(); k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    double a = contentTop + tops.get(k).get(i);
                    double b = a + segs.get(i).lineHeight;
                    boolean carried = hasCarry && a >= carry[ci] - 0.5;
                    if (b > from || carried) {
                        bottom = Math.max(bottom, b + shift + pad[3]);
                    }
                }
                double paraTop = contentTop + anchors.get(k);
                for (ParagraphRenderer.FloatSpot sp : ParagraphRenderer.floatSpots(ctx, list.get(k), paraTop, 0,
                        innerW)) {
                    if (sp.y + sp.height > from) {
                        bottom = Math.max(bottom, sp.y + sp.height + Math.max(nestedDrop, shift) + pad[3]);
                    }
                }
            }
        }
        return Math.min(total, Math.max(bottom, total - used));
    }

    /**
     * Draws the part of the table between sliceTop and sliceBottom (table coordinates)
     * with sliceTop at page position y.
     */
    public static void drawSlice(RenderContext ctx, Device dev, TableControl table, double x, double y,
            double sliceTop, double sliceBottom) {
        drawSlice(ctx, dev, table, x, y, sliceTop, sliceBottom, 0);
    }

    /**
     * [한글] fill: 행 안에서 나뉜 조각을 쪽 끝까지 늘려 그릴 만큼 (글은 sliceBottom 까지만).
     * Draws the part; a part split inside a row is drawn fill further down.
     */
    public static void drawSlice(RenderContext ctx, Device dev, TableControl table, double x, double y,
            double sliceTop, double sliceBottom, double fillIn) {
        drawSlice(ctx, dev, table, x, y, sliceTop, sliceBottom, fillIn, null);
    }

    /**
     * carry: per cell (index in table.cells), the top of the line the previous part did not draw
     * (see carriedLines), drawn at the top of this part; -1 or null = none.
     */
    public static void drawSlice(RenderContext ctx, Device dev, TableControl table, double x, double y,
            double sliceTop, double sliceBottom, double fillIn, double[] carry) {
        drawSlice(ctx, dev, table, x, y, sliceTop, sliceBottom, fillIn, carry, 1e18);
    }

    /** used: see tailBottom. */
    public static void drawSlice(RenderContext ctx, Device dev, TableControl table, double x, double y,
            double sliceTop, double sliceBottom, double fillIn, double[] carry, double used) {
        TableGeometry g = geometry(ctx, table);
        int rows = g.rowY.size() - 1;
        double total = g.rowY.back();
        sliceTop = Math.max(0.0, sliceTop);
        if (sliceBottom < 0 || sliceBottom > total) {
            sliceBottom = total;
        }
        if (sliceBottom <= sliceTop) return;
        boolean partial = sliceTop > 0 || sliceBottom < total;
        // [한글] 행 안에서 나뉜 조각은 쪽 끝(fill 만큼 아래)까지 칸을 늘려 그린다. 글은 sliceBottom 까지만 둔다.
        final double fill = sliceBottom >= total ? 0 : fillIn;
        // [한글] 칸 속 표의 제목 행을 반복하면 조각 내용은 그 높이만큼 아래에 그린다 (nestedHeader).
        final NestedHeader nested = nestedHeader(ctx, table, sliceTop);
        y += nested.height;
        // 마지막 조각이 마지막 행 안에서 시작하면 그 행은 남은 줄 높이만큼만 그린다 (tailBottom).
        // 칸마다 쪽을 나눈 표(layout.CellPager)는 줄과 행의 자리가 이미 조각에 맞춰져 있다.
        // A table split cell by cell already has its lines and rows placed for the parts.
        final boolean planned = ctx.cellPages.containsKey(table);
        double tail = sliceBottom >= total - 1 && sliceTop > 0 && !planned ? tailBottom(ctx, table, sliceTop, carry, used) : total;
        double shrink = total - tail;
        double dy = y - sliceTop;
        double sliceH = sliceBottom - sliceTop;
        double width = g.colX.back();
        ArrayList<RenderContext.CellFloat> pageFloats = new ArrayList<>(); // 칸에서 잘리지 않는 개체 (cellFloats)
        final ArrayList<RenderContext.CellFloat> outerFloats = ctx.cellFloats;
        double borderSlack = 60; // keep border lines on the table's outer edges visible
        if (partial) {
            double top = sliceTop > 0 ? y - nested.height : y - borderSlack;
            double bottom = sliceBottom < total ? y + sliceH + fill : y + sliceH - shrink + borderSlack;
            dev.pushClip(x - borderSlack, top, width + 2 * borderSlack, bottom - top);
        }
        ArrayList<TableCell> visible = new ArrayList<>();
        for (TableCell c : table.cells) {
            int r0 = Math.min(c.row, rows);
            int r1 = Math.min(c.row + c.rowSpan, rows);
            if (g.rowY.get(r1) <= sliceTop || g.rowY.get(r0) >= sliceBottom) continue;
            visible.add(c);
        }
        final double sliceBottomF = sliceBottom;
        BoxFn box = (c, cx, cy, cw, ch) -> {
            int c0 = Math.min(c.col, g.colX.size() - 1);
            int c1 = Math.min(c.col + c.colSpan, g.colX.size() - 1);
            int r0 = Math.min(c.row, rows);
            int r1 = Math.min(c.row + c.rowSpan, rows);
            cx[0] = x + g.colX.get(c0);
            cw[0] = g.colX.get(c1) - g.colX.get(c0);
            cy[0] = dy + g.rowY.get(r0);
            ch[0] = g.rowY.get(r1) - g.rowY.get(r0);
            if (shrink > 0 && r1 == rows) {
                ch[0] -= shrink;
            }
            // 조각 아래 경계에서 나뉜 칸은 쪽 끝까지 늘린다 (배경과 테두리).
            if (fill != 0 && g.rowY.get(r0) < sliceBottomF && g.rowY.get(r1) > sliceBottomF - 1) {
                ch[0] = dy + sliceBottomF + fill - cy[0];
            }
        };
        // [한글] 표 자체의 배경은 칸 배경보다 먼저 표 전체(이 조각)에 칠한다. 칸에 배경이 없는 표가 뒤의 그림을 가린다.
        // The table's own background lies under those of its cells.
        BorderFill tableFill = ctx.borderFill(table.borderFillId);
        if (tableFill != null) {
            double fillTop = dy + sliceTop;
            double fillBottom = sliceBottom < total ? dy + sliceBottom + fill : dy + sliceBottom - shrink;
            if (fillBottom > fillTop) fillCell(ctx, dev, tableFill, x, fillTop, width, fillBottom - fillTop);
        }
        // [한글] 셀 영역 배경은 칸 배경 아래에 칠한다: 자기 배경이 있는 칸은 그 색이 보인다 (한컴 PDF의 그리기 순서).
        // Cell zones: their backgrounds lie under those of the cells, which show over them.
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
                inset(c, cx, cy, cw, ch);
                fillCell(ctx, dev, bf, cx[0], cy[0], cw[0], ch[0]);
            }
        }
        for (TableCell c : visible) {
            BorderFill bf = ctx.borderFill(c.borderFillId);
            if (bf == null) continue;
            double[] cx = {0};
            double[] cy = {0};
            double[] cw = {0};
            double[] ch = {0};
            box.call(c, cx, cy, cw, ch);
            inset(c, cx, cy, cw, ch);
            fillCell(ctx, dev, bf, cx[0], cy[0], cw[0], ch[0]);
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
            // [한글] 세로쓰기 칸: 칸 안 높이를 단 길이로 삼아 단을 오른쪽에서 왼쪽으로 놓는다. 세로 정렬(위·가운데·아래)은
            // 단 묶음을 칸 너비 안에서 오른쪽·가운데·왼쪽에 둔다. 쪽에서 나뉜 칸은 첫 조각에만 그린다.
            // A cell written vertically: columns as long as the cell is high, from right to left; the cell's
            // vertical alignment places them across its width.
            if (verticalCell(c, list)) {
                double partTop = Math.max(cy[0], dy + sliceTop);
                double partBottom = Math.min(cy[0] + ch[0], dy + sliceBottom + fill);
                if (cy[0] < dy + sliceTop - 1) continue;
                double length = Math.max(0.0, partBottom - partTop - pad[2] - pad[3]);
                double room = Math.max(0.0, innerW - ParagraphRenderer.listHeight(ctx, list, length));
                double moved = c.vertAlign == 1 ? room / 2 : c.vertAlign == 2 ? room : 0;
                dev.pushClip(cx[0], partTop, cw[0], partBottom - partTop);
                ParagraphRenderer.drawListVertical(ctx, dev, list, cx[0] + cw[0] - pad[1] - moved, partTop + pad[2], length,
                        c.textDirection);
                dev.popClip();
                continue;
            }
            // Pictures placed above and below the text count too: a cell holding one taller than
            // the cell starts it at the top.
            double contentH = Math.max(ParagraphRenderer.listHeight(ctx, list, innerW),
                    ParagraphRenderer.floatExtent(ctx, list, innerW, true));
            double top = cy[0] + pad[2];
            // [한글] 쪽에서 나뉜 칸(조각 경계에 걸친 칸)은 가운데·아래 정렬이어도 위에서부터 채운다.
            // 한컴은 나뉜 행 높이에 앞 쪽의 남는 자리까지 넣어 저장하므로, 정렬을 적용하면 내용이
            // 아래로 밀려 쪽 끝 줄이 잘린다.
            int cr0 = Math.min(c.row, rows);
            int cr1 = Math.min(c.row + c.rowSpan, rows);
            boolean crossesCut = sliceTop > g.rowY.get(cr0) + 1 || sliceBottom < g.rowY.get(cr1) - 1;
            if (contentH < innerH && !crossesCut) {
                double offset = 0;
                // [한글] 가운데 정렬은 글 뒤·글 앞에 놓인 문단 기준 개체가 닿는 깊이(세로 오프셋 + 높이)까지를 내용으로 보고
                // 가운데에 둔다 (한컴 2024 자체 제작 시험 문서로 확인, C++ 쪽 주석 참고).
                if (c.vertAlign == 1) {
                    offset = Math.max(0.0, (innerH - Math.max(contentH, ParagraphRenderer.layeredExtent(ctx, list, innerW, true))) / 2);
                } else if (c.vertAlign == 2) {
                    offset = innerH - contentH;
                }
                // [한글] 글 뒤·글 앞에 놓인 문단 기준 개체가 정렬로 내린 자리에서 칸 아래를 넘으면, 넘지 않을 만큼만
                // 내린다 (칸보다 크면 위에서부터). 한컴 2024와 같이 개체가 칸 아래로 밀려 잘리지 않는다.
                // Objects behind or in front of the text are not pushed below the cell by the alignment.
                if (offset > 0) {
                    offset = Math.min(offset, Math.max(0.0, innerH - ParagraphRenderer.layeredExtent(ctx, list, innerW, true)));
                }
                top += offset;
            }
            // [한글] 조각 경계에 걸친 칸은 칸마다 온전한 줄까지만 그린다. 아래 경계에 걸친 줄은 이 조각에서
            // 빼고(반쪽 줄을 남기지 않음), 다음 조각에서는 앞 조각에서 빠진 그 줄을 위 여백 아래로 내려
            // 처음부터 그린다. 한컴도 칸마다 마지막 온전한 줄에서 끊고 다음 쪽에서 그 다음 줄부터 잇는다.
            // A cell crossing a part boundary draws whole lines only: a line crossing the bottom is
            // left for the next part, which draws it from below its top padding.
            double clipTop = cy[0];
            double clipBottom = cy[0] + ch[0];
            // [한글] 크기를 고정한 표에서 넘친 글은 칸 아래에서 자르지 않고 아래 행 위에 그대로 그린다 (m068의 한컴 2024 PDF).
            // In a table of protected size, text running over its cell is not clipped at the cell's bottom.
            if (g.keptRows && !crossesCut) clipBottom = Math.max(clipBottom, top + contentH);
            // [한글] 늘린 칸 아래에는 글을 그리지 않는다. 다만 조각 아래 경계에서 끝나는 칸(나뉘지 않음)은 늘린 높이 안에서
            // 정렬한 글을 늘린 아래 끝까지 그린다: 한컴 2024는 그 칸 글을 늘린 칸 가운데에 온전히 그린다. 조각 아래에서
            // 자르면 마지막 줄이 잘리고 다음 조각에도 없어 어느 쪽에도 보이지 않는다.
            // A cell ending at the bottom of a filled part draws its text, aligned in the filled height,
            // down to the filled end; cutting it at the part bottom would lose its last line.
            // 걸친 칸은 늘린 자리에 온전히 들어가는 줄까지 그린다 (filledCellEnd).
            // A spanning cell also draws the lines that fit whole in the filled room.
            final double textBottom = fill > 0 && crossesCut
                    ? filledCellEnd(ctx, table, cellIndex(table, c), sliceTop, sliceBottom, fill, null) : sliceBottom;
            if (fill > 0 && crossesCut) clipBottom = Math.min(clipBottom, dy + textBottom);
            // 반복 제목 행 띠(조각 맨 위) 안에는 앞 조각의 내용을 그리지 않는다.
            if (nested.height > 0 && sliceTop > g.rowY.get(cr0) + 1) clipTop = Math.max(clipTop, dy + sliceTop);
            double nestedDrop = 0;   // 칸 속 표의 나머지를 내려 그리는 양 (nestedPartDrop)
            double nestedCentre = 0; // 나뉜 칸 속 표를 조각 가운데로 내리는 양 (nestedCentreOffset)
            if (crossesCut && !planned) {
                // (개체를 품은 문단의 줄은 개체가 줄 밖으로 나올 수 있어 전처럼 자르기 영역으로만 다룬다.)
                ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
                double contentTop = g.rowY.get(cr0) + pad[2];
                double shift = 0;
                // 개체를 품은 칸은 줄 사이 자르기를 하지 않는다 (개체가 줄 사이 빈 곳에 놓일 수 있음).
                boolean anyObject = false;
                boolean anyFloat = false;
                for (Paragraph para : list) {
                    anyObject = anyObject || holdsObjectPara(para);
                    anyFloat = anyFloat || holdsFloat(para);
                }
                if (sliceTop > g.rowY.get(cr0) + 1) {
                    // [한글] 앞 조각에서 밀려 그리지 못한 줄(carriedLines)이 있으면 그 줄부터 맨 위로 내려 그린다.
                    // A line the previous part did not draw (carriedLines) starts this part.
                    int ci = cellIndex(table, c);
                    if (carry != null && ci < carry.length && carry[ci] >= 0 && carry[ci] < sliceTop - 0.5) {
                        shift = sliceTop + pad[2] - carry[ci];
                    }
                    double held = 0; // 칸 끝에 막혀 덜 내린 양: 첫 줄이 그만큼 위에 있다
                    final boolean atLine = startsAtLine(carry, ci, sliceTop);
                    for (int k = 0; k < list.size() && shift <= 0 && !atLine; k++) {
                        if (holdsObjectPara(list.get(k))) continue;
                        ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                        for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                            double a = contentTop + tops.get(k).get(i);
                            double b = a + segs.get(i).lineHeight;
                            if (b - a >= sliceH) continue;
                            if (a < sliceTop - 0.5 && b > sliceTop + 0.5) {
                                shift = sliceTop + pad[2] - a;
                                break;
                            }
                        }
                    }
                    if (shift <= 0 && !atLine) {
                        shift = firstLineDrop(ctx, table, list, tops, innerW, contentTop, sliceTop, pad[2]);
                        // [한글] 이 조각에서 끝나는 칸은 마지막 줄이 칸 아래로 나가지 않는 만큼만 내린다.
                        final double cellEnd = g.rowY.get(cr1);
                        if (shift > 0 && sliceBottom >= cellEnd - 1) {
                            double lastEnd = contentTop;
                            for (int k = 0; k < list.size(); k++) {
                                final ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                                    lastEnd = Math.max(lastEnd, contentTop + tops.get(k).get(i) + segs.get(i).lineHeight);
                                }
                            }
                            final double room = Math.max(0.0, cellEnd - lastEnd);
                            held = Math.max(0.0, shift - room);
                            shift = Math.min(shift, room);
                        }
                    }
                    nestedDrop = nestedPartDrop(ctx, list, tops, innerW, contentTop, sliceTop, pad[2]);
                    if (nestedDrop > 0) {
                        top += nestedDrop;
                        clipTop = Math.max(clipTop, dy + sliceTop + nestedDrop);
                    } else if (shift > 0) {
                        top += shift;
                        clipTop = Math.max(clipTop, dy + sliceTop + Math.max(0.0, pad[2] - held));
                    } else if (atLine) {
                        clipTop = Math.max(clipTop, dy + carry[ci]);
                    } else {
                        // [한글] 앞 조각에서 끝난 줄(아래가 조각 위 경계 이하)의 글자 아랫부분이 이 조각 맨 위에
                        // 찍히지 않게, 그 줄과 다음 줄 사이(줄 간격 가운데)에서 자른다. 글자는 줄 높이 밖으로
                        // 조금 나올 수 있다.
                        // Glyphs of a line that ended in the previous part can reach a little below the
                        // line; clip between that line and the next one.
                        double prevBottom = -1;
                        double prevHeight = 0;
                        double nextTop = g.rowY.get(cr1);
                        for (int k = 0; k < list.size(); k++) {
                            boolean objectPara = holdsObjectPara(list.get(k));
                            ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                                double a = contentTop + tops.get(k).get(i);
                                double b = a + segs.get(i).lineHeight;
                                // (개체를 품은 문단의 줄은 아래 줄로만 센다: 그 줄을 가리지 않게)
                                if (b <= sliceTop + 0.5) {
                                    if (!objectPara && b > prevBottom) {
                                        prevBottom = b;
                                        prevHeight = segs.get(i).lineHeight;
                                    }
                                } else {
                                    nextTop = Math.min(nextTop, a);
                                }
                            }
                        }
                        if (!anyObject && prevBottom > sliceTop - pad[3] - 1 && nextTop >= prevBottom
                                && nextTop - prevBottom <= prevHeight + 0.5) {
                            clipTop = Math.max(clipTop, dy + (prevBottom + nextTop) / 2);
                        }
                    }
                }
                if (sliceBottom < g.rowY.get(cr1) - 1) {
                    // [한글] 칸이 하나뿐인 표는 줄 단위로 나뉘므로(oneCellPart) 글자처럼 놓인 개체의 줄도 다음 쪽 것이면 가린다.
                    final boolean byLines = table.pageBreak == 2 && table.cells.size() == 1;
                    for (int k = 0; k < list.size(); k++) {
                        if (byLines ? holdsFloat(list.get(k)) : holdsObjectPara(list.get(k))) continue;
                        ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                        for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                            double a = contentTop + Math.max(0.0, shift) + tops.get(k).get(i);
                            double b = a + segs.get(i).lineHeight;
                            if (b - a >= sliceH) continue;
                            if (a < textBottom - 0.5 && b > textBottom + 0.5) {
                                clipBottom = Math.min(clipBottom, dy + a);
                            }
                        }
                    }
                    // [한글] 이 조각에 들어가지 않는 첫 줄(걸친 줄이나 그 아래 줄)의 글자 윗부분이 줄 높이 위로
                    // 조금 나와 조각 끝에 점처럼 찍히지 않게, 그 줄과 바로 위 줄 사이(줄 간격 가운데)에서 자른다.
                    // The first line left for the next part can reach a little above its top: clip
                    // between it and the line above.
                    double nextTop = -1;
                    double prevBottom = -1;
                    double nextHeight = 0;
                    for (int k = 0; k < list.size(); k++) {
                        if (holdsObjectPara(list.get(k))) continue;
                        ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                        for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                            double a = contentTop + Math.max(0.0, shift) + tops.get(k).get(i);
                            double b = a + segs.get(i).lineHeight;
                            if (b - a >= sliceH) continue;
                            if (b > textBottom + 0.5 && (nextTop < 0 || a < nextTop)) {
                                nextTop = a;
                                nextHeight = b - a;
                            }
                        }
                    }
                    if (nextTop >= 0) {
                        // (위 줄은 개체를 품은 문단의 줄도 센다: 그 줄을 가리지 않게)
                        for (int k = 0; k < list.size(); k++) {
                            ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                                double b = contentTop + Math.max(0.0, shift) + tops.get(k).get(i)
                                        + segs.get(i).lineHeight;
                                if (b <= nextTop + 0.5) {
                                    prevBottom = Math.max(prevBottom, b);
                                }
                            }
                        }
                        if (!anyFloat && prevBottom >= 0 && nextTop < textBottom + 0.5
                                && nextTop - prevBottom <= nextHeight + 0.5) {
                            clipBottom = Math.min(clipBottom, dy + (prevBottom + nextTop) / 2);
                        }
                    }
                }
                // [한글] 가운데·아래 정렬 칸이 쪽에서 나뉘면, 한컴 2024는 줄을 위에서부터 조각마다 나눈 뒤 (위 규칙)
                // 조각마다 그 조각에 든 줄들을 조각 안에서 다시 정렬한다. 조각 안 칸 영역은 칸 위(앞 조각이 있으면
                // 조각 위)부터 칸 아래(뒤 조각이 있으면 쪽 끝까지 늘린 조각 아래)까지이고 위아래 여백을 뺀다.
                // A centred or bottom-aligned cell split across parts aligns the lines of each part inside it.
                // 글자처럼 놓인 개체의 줄도 글줄과 같이 정렬한다 (n080 76쪽). 떠 있는 개체가 모두 다음 조각에서 시작하면
                // 이 조각의 글은 정렬한다 (doc02 49쪽).
                if (c.vertAlign != 0 && !floatsReach(ctx, list, tops, innerW, contentTop, -1e18, sliceBottom)) {
                    // 이 조각에서 보이는 범위: 칸 자르기 영역과 조각(앞 조각 아래 ~ 이 조각 아래)의 겹침
                    clipTop = Math.max(clipTop, dy + sliceTop);
                    clipBottom = Math.min(clipBottom, dy + textBottom);
                    double minA = 1e18;
                    double maxB = -1e18;
                    for (int k = 0; k < list.size(); k++) {
                        ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), innerW);
                        for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                            double a = top + tops.get(k).get(i);
                            double b = a + segs.get(i).lineHeight;
                            // [한글] 칸 안 여백이 음수로 저장된 칸의 첫 줄도 이 조각에 든 줄로 센다 (C++ 와 같음).
                            double slackTop = Math.max(0, -pad[2]);
                            double slackBottom = Math.max(0, -pad[3]);
                            if (a < clipTop - 0.5 - slackTop || b > clipBottom + 0.5 + slackBottom) continue;
                            // [한글] 칸의 첫 줄이 이 조각에 있으면 내용 위 끝은 첫 줄 위가 아니라 칸 내용 위(첫 줄 앞
                            // 간격 포함)로 잡는다. 나뉘지 않은 칸의 정렬(내용 높이 = 첫 줄 앞 간격부터 마지막 줄까지)과 같다.
                            // 앞 조각에서 이어진 칸이면 이 조각의 첫 문단 위 간격도 센다 (n029 254쪽).
                            final boolean byLines = table.pageBreak == 2 && table.cells.size() == 1; // 문단 위 간격 없이 시작
                            final double lead = i == 0 && !byLines ? leadingSpace(ctx, list.get(k), segs.get(0)) : 0;
                            minA = Math.min(minA, (k == 0 && i == 0) ? top : a - lead);
                            maxB = Math.max(maxB, b);
                        }
                    }
                    double regionTop = Math.max(cy[0], dy + sliceTop) + pad[2];
                    double regionBottom = Math.min(cy[0] + ch[0], dy + sliceBottom + fill) - pad[3];
                    if (maxB > minA) {
                        double offset = c.vertAlign == 1 ? ((regionTop + regionBottom) - (minA + maxB)) / 2
                                : regionBottom - maxB;
                        if (offset > 0) {
                            top += offset;
                            clipTop += offset;
                            clipBottom = Math.min(clipBottom + offset, cy[0] + ch[0]);
                        }
                    }
                }
                if (c.vertAlign == 1 && fill > 0 && table.placement.textWrap() < 2
                        && sliceTop <= g.rowY.get(cr0) + 1) {
                    nestedCentre = nestedCentreOffset(ctx, list, tops, innerW, contentTop, sliceBottom,
                            fill - pad[3]);
                    top += nestedCentre;
                    clipBottom = Math.min(clipBottom + nestedCentre, cy[0] + ch[0]);
                }
            }
            if (clipBottom > clipTop) {
                dev.pushClip(cx[0], clipTop, cw[0], clipBottom - clipTop);
                ctx.cellListTop = top;
                // [한글] 쪽에서 나뉜 칸이면 칸 속 셀 나눔 표가 조각만 그리도록 조각의 위·아래 끝을 알린다 (ObjectRenderer).
                double winTop = ctx.sliceWinTop;
                double winBottom = ctx.sliceWinBottom;
                double winFill = ctx.sliceWinFill;
                int fillsBefore = ctx.nestedFills.size();
                if (crossesCut) {
                    boolean cutBelow = sliceBottom < g.rowY.get(cr1) - 1;
                    ctx.sliceWinTop = sliceTop > g.rowY.get(cr0) + 1 ? dy + sliceTop + nestedDrop : -1e18;
                    ctx.sliceWinBottom = cutBelow ? dy + sliceBottom + nestedCentre : 1e18;
                    // 늘린 칸이면 칸 속 표가 늘어날 끝: 늘린 칸 아래 끝에서 칸 아래 안쪽 여백만큼 위.
                    ctx.sliceWinFill = cutBelow && fill > 0 ? dy + sliceBottom + fill - pad[3] : 0;
                } else {
                    ctx.sliceWinTop = 1;
                    ctx.sliceWinBottom = 0;
                    ctx.sliceWinFill = 0;
                }
                ctx.cellFloats = crossesCut ? null : outerFloats != null ? outerFloats : pageFloats;
                ParagraphRenderer.drawList(ctx, dev, list, cx[0] + pad[0], top, innerW);
                ctx.cellFloats = outerFloats;
                ctx.sliceWinTop = winTop;
                ctx.sliceWinBottom = winBottom;
                ctx.sliceWinFill = winFill;
                dev.popClip();
                // [한글] 칸 속 표의 늘어난 부분은 칸 자르기 영역(조각 끝에서 막힘) 밖이라, 조각 끝 아래 띠만 열어 다시 그린다.
                // 조각 안 내용은 이미 그렸고 늘린 띠에는 선과 배경만 있다 (C++ 와 같음).
                for (int k = fillsBefore; k < ctx.nestedFills.size(); k++) {
                    RenderContext.NestedFill nf = ctx.nestedFills.get(k);
                    double bandTop = dy + sliceBottom;
                    dev.pushClip(cx[0], bandTop, cw[0], Math.max(0.0, cy[0] + ch[0] - bandTop));
                    drawSlice(ctx, dev, nf.table, nf.x, nf.y, nf.sliceTop, nf.sliceBottom, nf.fill);
                    dev.popClip();
                }
                while (ctx.nestedFills.size() > fillsBefore) ctx.nestedFills.remove(ctx.nestedFills.size() - 1);
            }
        }
        // [한글] 칸 속 표의 제목 행을 조각 맨 위(내용을 내린 띠)에 다시 그린다.
        for (NestedHeader.Title t : nested.titles) drawSlice(ctx, dev, t.table, x + t.x, y - t.height, 0, t.height);
        // [한글] 칸 테두리, 그다음 셀 영역의 테두리(영역 바깥 둘레에, 칸 테두리 위에; 안쪽 칸 경계에는 긋지 않는다).
        // The cells' borders, then the zones' borders around each zone, over the cells' own.
        ArrayList<TableCell> borderCells = new ArrayList<>();
        ArrayList<BorderFill> borderFills = new ArrayList<>();
        for (TableCell c : visible) {
            BorderFill bf = ctx.borderFill(c.borderFillId);
            if (bf == null) continue;
            borderCells.add(c);
            borderFills.add(bf);
        }
        for (TableControl.Zone z : table.zones) {
            BorderFill bf = ctx.borderFill(z.borderFillId);
            if (bf == null) continue;
            if (bf.left.type == 0 && bf.right.type == 0 && bf.top.type == 0 && bf.bottom.type == 0) continue;
            for (TableCell c : visible) {
                int row1 = c.row + c.rowSpan - 1;
                int col1 = c.col + c.colSpan - 1;
                if (c.row < z.row0 || c.col < z.col0 || row1 > z.row1 || col1 > z.col1) continue;
                BorderFill edge = new BorderFill();
                if (c.col == z.col0) edge.left = bf.left;
                if (col1 == z.col1) edge.right = bf.right;
                if (c.row == z.row0) edge.top = bf.top;
                if (row1 == z.row1) edge.bottom = bf.bottom;
                borderCells.add(c);
                borderFills.add(edge);
            }
        }
        for (int bi = 0; bi < borderCells.size(); bi++) {
            TableCell c = borderCells.get(bi);
            BorderFill bf = borderFills.get(bi);
            double[] cx = {0};
            double[] cy = {0};
            double[] cw = {0};
            double[] ch = {0};
            box.call(c, cx, cy, cw, ch);
            // [한글] 조각 아래 경계에서 나뉜 칸은 그 경계에 아래 테두리를 그어 닫는다 (한컴과 같이).
            // A cell split at the bottom of the part is closed with its bottom border there.
            int cr1 = Math.min(c.row + c.rowSpan, rows);
            if (sliceBottom < total && sliceBottom < g.rowY.get(cr1) + 1 && fill != 0) {
                ch[0] = dy + sliceBottom + fill - cy[0];
            } else if (sliceBottom < total && sliceBottom < g.rowY.get(cr1) - 1) {
                ch[0] = dy + sliceBottom - cy[0];
            }
            // [한글] 조각 위 경계에서 나뉜 칸(앞 조각에서 이어지는 칸)은 그 경계에 위 테두리를 그어 연다.
            // 한컴 2024는 행 안에서 다음 쪽으로 이어진 칸의 맨 위에 칸의 위 테두리를 다시 긋는다
            // (칸 속 표의 제목 행을 반복하는 조각은 그 띠가 맨 위라 제외).
            // A cell continued from the previous part gets its top border at the part's top.
            if (sliceTop > 0 && nested.height <= 0 && g.rowY.get(Math.min(c.row, rows)) < sliceTop - 1) {
                ch[0] -= dy + sliceTop - cy[0];
                cy[0] = dy + sliceTop;
            }
            inset(c, cx, cy, cw, ch);
            BorderPainter.borders(dev, bf, cx[0], cy[0], cw[0], ch[0]);
        }
        if (partial) {
            dev.popClip();
        }
        for (RenderContext.CellFloat f : pageFloats) ObjectRenderer.draw(ctx, dev, f.control, f.x, f.y);
    }

    private TableRenderer() {}
}
