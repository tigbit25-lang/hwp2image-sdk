// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.layout;

import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.Document;
import hwpimg.model.LineSeg;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.Paragraph;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;
import hwpimg.render.LineLayout;
import hwpimg.render.ParagraphRenderer;
import hwpimg.render.RenderContext;
import hwpimg.render.TableGeometry;
import hwpimg.render.TableRenderer;
import hwpimg.util.DoubleList;
import hwpimg.util.Lists;

import java.util.ArrayList;
import java.util.IdentityHashMap;
import java.util.Map;

/**
 * [한글] 여러 쪽짜리 칸 속 표가 나란한 칸에 들어 있는 표(신구조문 대비표 등)를 칸마다 따로 쪽으로 나눈다 (C++ 판과 같음).
 *
 * 보통 표는 표 전체를 한 높이에서 잘라 다음 쪽으로 잇는다. 그런데 나란한 칸이 저마다 여러 쪽짜리 표를 품으면 한 높이에서
 * 자를 때 어느 한쪽은 행 가운데가 잘린다. 한컴 2024는 이런 칸을 칸마다 따로 나눈다:
 *   - 조각은 늘 쪽 끝까지 쓰고, 행 높이는 저장된 값을 지킨다.
 *   - 칸의 글은 저장된 줄 위치가 처음으로 되돌아간 줄부터 다음 쪽 맨 위에 온다. 줄 위치는 그 쪽 조각 위에서 잰 값이다.
 *   - 칸 속 표는 행 경계에서 나뉘고, 남은 행은 다음 쪽 조각 맨 위에서 이어진다.
 *   - 행의 첫 쪽 내용이 남은 자리에 들어가지 않으면 그 행은 다음 쪽에서 시작한다.
 *
 * 칸 속 표가 없어도, 칸에 저장된 줄 위치가 칸마다 다른 곳에서 처음으로 되돌아가는 표는 한컴이 칸마다 나눠 저장한 표다
 * (savedByCells, m008의 한컴 2024 PDF 3~23쪽). 이런 표는
 *   - 다음 행의 첫 쪽 내용이 남은 자리에 들어가지 않으면 앞 행이 쪽 끝까지 늘어난다.
 *   - 가운데·아래로 정렬한 칸은 조각마다 그 조각 안에서 정렬한다.
 *
 * Splits a table whose side-by-side cells each hold a table several pages long, cell by cell: every cell
 * starts its next lines, or its nested table's next rows, at the top of the next part. The stored line
 * positions say where each cell went on to the next page.
 */
public final class CellPager {
    private static final int MAX_PASSES = 200; // 행을 키우고 다시 놓는 횟수 / passes after a row grew
    private static final int MAX_PARTS = 2000;
    // 칸 속 표 다음 글의 저장 위치가 표 끝보다 이만큼 위여도 같은 쪽으로 본다 (행 높이 차이).
    // The text after a nested table may be stored this much above the table's end on the same page.
    private static final double AFTER_TABLE_SLACK = 1500;
    // 저장된 줄이 되돌아간 자리는 쪽 끝에서 다음 줄 높이와 이만큼 안에 있어야 한다. 아니면 옛 배치가 남은 줄이다.
    // A stored restart must lie this near the part's end (besides the next line); otherwise it is stale.
    private static final double RESTART_SLACK = 4000;
    // 내용이 다 들어간 행이 저장 높이 때문에 쪽 끝을 이만큼 이내로 넘으면 쪽 끝에 맞춰 줄인다.
    // A row whose content fits but whose stored height passes the part's end by no more than this ends there.
    private static final double ROW_OVERHANG = 1500;

    private CellPager() {}

    /** [한글] 행이 저장된 높이보다 커졌는가 (글에 맞춰 늘어난 행). / Whether the row is higher than stored: it grew to its text. */
    private static boolean grownRow(TableControl table, int row, double height) {
        for (TableCell c : table.cells) {
            if (c.row > row || c.row + c.rowSpan <= row) continue;
            if (c.rowSpan != 1 || c.height >= height - 1) return false;
        }
        return true;
    }

    /** [한글] 한 칸을 어디까지 놓았는지. / How far a cell has been laid out. */
    private static final class Progress {
        int para = 0;
        int line = 0;
        TableControl inner = null;  // 나뉘어 이어지는 칸 속 표
        double[] carry = null;      // 다음 조각으로 넘어가는 그 표의 줄 (TableRenderer.carryCrossing)
        double innerFrom = 0;       // 그 표에서 다음에 놓을 자리
        double innerY = 0;          // 그 표가 그려질 위치 (표 좌표)
        double bottom = 0;          // 놓은 내용의 아래 끝 (표 좌표)
        ArrayList<DoubleList> tops = new ArrayList<>(); // 놓은 줄의 위 (표 좌표)
        ArrayList<ArrayList<LineSeg>> segs = new ArrayList<>(); // 문단마다 저장된 줄 (linesOf)
        boolean byLines = false;    // 저장된 줄이 되돌아간 곳에서 나누는 표 (savedByCells)
    }

    private static final class PartMap extends IdentityHashMap<TableControl, ArrayList<RenderContext.NestedPart>> {
        ArrayList<RenderContext.NestedPart> at(TableControl t) { return computeIfAbsent(t, k -> new ArrayList<>()); }
    }

    /** [한글] 위아래로 배치한, 셀 단위로 나뉘는 칸 속 표. / A nested table above and below text that splits inside. */
    private static TableControl splittable(Control c) {
        if (c.kind() != ControlKind.TABLE) return null;
        TableControl t = (TableControl) c;
        ObjectPlacement pl = t.placement;
        return !pl.treatAsChar() && pl.textWrap() == 1 && pl.vertRelTo() == 2 && t.pageBreak == 2 ? t : null;
    }

    private static TableControl splittableIn(Paragraph para) {
        for (Control c : para.controls) {
            TableControl t = splittable(c);
            if (t != null) return t;
        }
        return null;
    }

    /**
     * [한글] from 에서 시작하는(또는 from 이 든) 행의 한 행짜리 칸에 저장된 줄 위치가 되돌아간 곳이 있는가.
     * Whether a cell of the row starting at (or holding) `from` has stored lines that start over.
     */
    private static boolean splitInRow(TableControl table, DoubleList rowY, double from) {
        int row = 0;
        while (row + 2 < rowY.size() && rowY.get(row + 1) <= from + 1) row++;
        for (TableCell c : table.cells) {
            if (c.row != row || c.rowSpan != 1) continue;
            ArrayList<Paragraph> list = listOf(table, c);
            if (list == null) continue;
            int last = -1;
            for (Paragraph p : list) {
                for (LineSeg s : p.lineSegs) {
                    if (s.vertPos < last) return true;
                    last = s.vertPos;
                }
            }
        }
        return false;
    }

    private static boolean holdsNote(ArrayList<Paragraph> list) {
        for (Paragraph p : list) {
            for (Control c : p.controls) {
                if (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE) return true;
                for (ArrayList<Paragraph> inner : c.lists) {
                    if (holdsNote(inner)) return true;
                }
            }
        }
        return false;
    }

    private static ArrayList<Paragraph> listOf(TableControl table, TableCell c) {
        if (c.listIndex < 0 || c.listIndex >= table.lists.size()) return null;
        return table.lists.get(c.listIndex);
    }

    private static boolean applies(RenderContext ctx, TableControl table, double laterRoom) {
        if (table.pageBreak != 2 || table.cells.size() < 2 || laterRoom <= 0) return false;
        ArrayList<TableCell> tall = new ArrayList<>(); // 여러 쪽짜리 표를 품은 칸
        for (TableCell c : table.cells) {
            ArrayList<Paragraph> list = listOf(table, c);
            if (list == null) continue;
            for (Paragraph p : list) {
                TableControl t = splittableIn(p);
                if (t == null || TableRenderer.geometry(ctx, t).rowY.back() <= laterRoom) continue;
                if (TableRenderer.headerHeight(ctx, t) > 0) return false;
                tall.add(c);
                break;
            }
        }
        boolean beside = false;
        for (TableCell a : tall) {
            for (TableCell b : tall) {
                beside = beside || (a.col < b.col && a.row < b.row + b.rowSpan && b.row < a.row + a.rowSpan);
            }
        }
        if (!beside) return false;
        // 줄 위치를 저장하지 않은 문단이나 각주가 있으면 하지 않는다.
        // Every paragraph needs its stored lines, and footnotes are left to the usual split.
        for (TableCell c : table.cells) {
            ArrayList<Paragraph> list = listOf(table, c);
            if (list == null || c.textDirection != 0 || holdsNote(list)) return false;
            for (Paragraph p : list) {
                if (!ctx.storedLinesFit(p)) return false;
            }
        }
        return true;
    }

    // [한글] 개체만 있는데 줄 배치가 저장되지 않은 문단. A paragraph of objects alone saved without its line.
    private static boolean lostLine(Paragraph p) {
        if (!p.lineSegs.isEmpty() || p.text.isEmpty()) return false;
        for (int i = 0; i < p.text.length(); i++) {
            char ch = p.text.charAt(i);
            if (ch != Document.OBJECT_CHAR && ch > 32) return false;
        }
        return true;
    }

    // [한글] 칸의 문단마다 저장된 줄. 저장되지 않은 문단(lostLine)은 새로 만든 줄을 앞 문단 바로 아래에 둔다 (issue7062).
    // The stored lines of each paragraph; one saved without lines gets fresh ones right below the paragraph before it.
    private static ArrayList<ArrayList<LineSeg>> linesOf(RenderContext ctx, ArrayList<Paragraph> list, double width) {
        ArrayList<ArrayList<LineSeg>> out = new ArrayList<>();
        int end = 0;
        for (Paragraph p : list) {
            out.add(Lists.copy(p.lineSegs, e -> e.copy()));
            if (p.lineSegs.isEmpty() && lostLine(p)) {
                out.set(out.size() - 1, Lists.copy(ctx.lineSegs(p, width), e -> e.copy()));
                for (LineSeg s : Lists.back(out)) {
                    s.vertPos += end;
                }
            }
            if (!Lists.back(out).isEmpty()) {
                end = Lists.back(Lists.back(out)).vertPos + Lists.back(Lists.back(out)).lineHeight
                        + Lists.back(Lists.back(out)).lineSpacing;
            }
        }
        return out;
    }

    // [한글] 한컴이 칸마다 나눠 저장한 표인가: 셀 단위로 나뉘는 표가 한 쪽보다 길고, 어느 칸의 줄 위치가 처음으로 되돌아간다.
    // 모든 문단이 저장된 줄을 갖고 각주·세로쓰기가 없어야 한다.
    // Whether the stored lines show that Hancom split this table cell by cell.
    private static boolean savedByCells(RenderContext ctx, TableControl table, double laterRoom) {
        if (table.pageBreak != 2 || laterRoom <= 0 || TableRenderer.headerHeight(ctx, table) > 0) return false;
        if (TableRenderer.geometry(ctx, table).rowY.back() <= laterRoom) return false;
        int restarts = 0;
        for (TableCell c : table.cells) {
            ArrayList<Paragraph> list = listOf(table, c);
            if (list == null || c.textDirection != 0 || holdsNote(list)) return false;
            int last = -1;
            int lastStart = -1;
            for (Paragraph p : list) {
                if (!ctx.storedLinesFit(p) && !lostLine(p)) return false;
                for (LineSeg s : p.lineSegs) {
                    if (s.vertPos <= last && !(s.vertPos == last && s.columnStart != lastStart)) restarts++;
                    last = s.vertPos;
                    lastStart = s.columnStart;
                }
            }
        }
        return restarts > 0;
    }

    private static double[] storedRows(TableControl table, boolean withSpans) {
        int rows = table.rows;
        for (TableCell c : table.cells) rows = Math.max(rows, c.row + c.rowSpan);
        double[] heights = new double[rows];
        ArrayList<TableCell> spans = new ArrayList<>();
        for (TableCell c : table.cells) {
            if (c.rowSpan == 1) heights[c.row] = Math.max(heights[c.row], (double) c.height);
            else if (withSpans) spans.add(c);
        }
        // (Java 의 정렬은 안정 정렬이다: C++ 의 stable_sort 와 같다)
        spans.sort((a, b) -> Integer.compare(a.row + a.rowSpan, b.row + b.rowSpan));
        for (TableCell c : spans) {
            double sum = 0;
            for (int r = c.row; r < c.row + c.rowSpan; r++) sum += heights[r];
            if (sum < c.height) heights[c.row + c.rowSpan - 1] += c.height - sum;
        }
        return heights;
    }

    /** [한글] y 가 든 행의 한 행짜리 칸에 y 아래로 남은 줄이 없는가. / Whether the one-row cells of the row at `y` have no line below it. */
    private static boolean rowDone(RenderContext ctx, TableControl table, DoubleList rowY, double y) {
        int row = 0;
        while (row + 2 < rowY.size() && rowY.get(row + 1) <= y) row++;
        DoubleList colX = TableRenderer.geometry(ctx, table).colX;
        final int cols = colX.size() - 1;
        for (TableCell c : table.cells) {
            if (c.row != row || c.rowSpan != 1) continue;
            if (c.listIndex < 0 || c.listIndex >= table.lists.size()) continue;
            ArrayList<Paragraph> list = table.lists.get(c.listIndex);
            int[] pad = TableRenderer.padding(table, c);
            double width = Math.max(0.0, colX.get(Math.min(c.col + c.colSpan, cols)) - colX.get(Math.min(c.col, cols)) - pad[0] - pad[1]);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, width, null);
            for (int k = 0; k < list.size(); k++) {
                if (!list.get(k).controls.isEmpty()) return false;
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), width);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    if (rowY.get(row) + pad[2] + tops.get(k).get(i) + segs.get(i).lineHeight > y) return false;
                }
            }
        }
        return true;
    }

    private static boolean finished(ArrayList<Paragraph> list, Progress at) {
        return at.inner == null && at.para >= list.size();
    }

    /**
     * [한글] 칸 속 표를 top 에서부터 이 조각에 들어가는 행까지 놓는다. 남으면 at.inner 를 그대로 두고, 다 놓으면 비운다.
     * 자른 자리 아래에 그 행의 내용이 없으면(빈 자리뿐) 다음 조각은 그 행 아래에서 시작한다.
     * Places the rows that fit from `top` on; `at.inner` stays set while rows are left. stored[0]: see layPage.
     */
    private static boolean layInner(RenderContext ctx, double top, double partTop, double partEnd, double padBottom,
            Progress at, PartMap parts, double[] stored) {
        TableControl t = at.inner;
        DoubleList rowY = TableRenderer.geometry(ctx, t).rowY;
        double height = rowY.back();
        double to = height;
        double next = height;
        double room = at.innerFrom + partEnd - top; // 조각 끝에 해당하는 표 안의 자리
        if (height > room + 1) {
            // 글은 칸의 아래 여백과 이 표의 아래 바깥 여백을 뺀 자리까지 들어간다 (표에 저장된 첫 조각 높이와 같다).
            // Text goes down to the cell's bottom padding and the table's bottom margin above the part's end.
            to = room - padBottom - Math.max(0, t.placement.outerMargin[3]);
            if (to <= at.innerFrom + 1) return false;
            next = TableRenderer.nextPartTop(ctx, t, to, true);
            boolean edge = false;
            if (next > to + 0.5) {
                for (int k = 0; k < rowY.size(); k++) edge = edge || Math.abs(rowY.get(k) - next) <= 0.5;
            }
            if (edge) {
                to = Math.min(next, room);
            } else {
                next = at.innerFrom;
                for (int k = 0; k < rowY.size(); k++) {
                    if (rowY.get(k) <= to + 1) next = Math.max(next, rowY.get(k));
                }
                to = next;
                // [한글] 저장된 줄이 행 안에서 되돌아간 칸 속 표는 한컴이 그 행의 줄 사이에서 나눈 표다 (m008 5·6쪽, m045 77쪽).
                // A nested table whose stored lines start over inside the row was split between those lines.
                // 나란한 칸의 표는 언제나 줄 사이에서 나눈다 (한컴 2020 PDF: 신·구조문 대비표 속 별표).
                // One in side-by-side cells always splits between lines.
                if (!at.byLines || splitInRow(t, rowY, to)) {
                    double limit = room - padBottom - Math.max(0, t.placement.outerMargin[3]);
                    double cut = TableRenderer.cut(ctx, t, at.innerFrom, limit - at.innerFrom, ctx.bodyHeight);
                    double line = TableRenderer.storedCut(ctx, t, at.innerFrom, cut);
                    if (line > to + 1 && line <= limit + 1) {
                        double rowBottom = height;
                        for (int k = rowY.size() - 2; k >= 0; k--) {
                            if (rowY.get(k) > line) rowBottom = rowY.get(k);
                        }
                        next = line;
                        to = line;
                        // [한글] 그 행의 한 행짜리 칸이 모두 이 조각에서 끝나면 조각은 쪽 끝까지 가고 다음 조각은 다음 행에서
                        // 시작한다. 여러 행에 걸친 칸의 남은 줄은 다음 조각에서 이어진다 (한컴 2020 PDF).
                        // When every one-row cell of the row ends here, the part goes down to its end and the next one
                        // starts with the row below; the lines left in a cell spanning rows go on there.
                        if (!at.byLines && rowBottom > limit && rowDone(ctx, t, rowY, line)) {
                            to = limit;
                            next = rowBottom;
                        }
                    }
                }
            }
            if (to <= at.innerFrom + 1) return false;
        }
        ArrayList<RenderContext.NestedPart> list = parts.at(t);
        list.add(new RenderContext.NestedPart(top - at.innerY, at.innerFrom, to, at.carry));
        at.carry = null;
        if (!at.byLines && next > to + 1 && next < height - 1) {
            at.carry = TableRenderer.carryCrossing(ctx, t, to, next, null);
            TableRenderer.growSpans(ctx, t, to, next, at.carry);
        }
        at.innerFrom = next;
        at.bottom = Math.max(at.bottom, top + to - list.get(list.size() - 1).from);
        if (next >= height - 1) {
            stored[0] = at.bottom + Math.max(0, t.placement.outerMargin[3]) - partTop - AFTER_TABLE_SLACK;
            at.inner = null;
        }
        return true;
    }

    /**
     * [한글] 칸의 내용을 이 조각(partTop ~ partEnd)에 놓는다. 저장된 위치가 되돌아간 줄 앞에서 멈춘다. 들어가지 않으면 false.
     * Lays the cell's next lines into this part, up to the line where the stored positions start over.
     */
    private static boolean layPage(RenderContext ctx, ArrayList<Paragraph> list, double width, double cellTop,
            double partTop, double partEnd, double padBottom, Progress at, PartMap parts) {
        if (at.segs.isEmpty()) at.segs = linesOf(ctx, list, width);
        double[] last = {-1}; // 이 조각에 놓은 마지막 줄의 저장 위치
        if (at.inner != null) {
            if (!layInner(ctx, partTop + Math.max(0, at.inner.placement.outerMargin[2]), partTop, partEnd, padBottom, at,
                    parts, last)) {
                return false;
            }
            if (at.inner != null) return true;
        }
        int lastStart = -1;
        for (; at.para < list.size(); at.para++, at.line = 0) {
            Paragraph para = list.get(at.para);
            while (at.tops.size() <= at.para) at.tops.add(new DoubleList());
            for (; at.line < at.segs.get(at.para).size(); at.line++) {
                LineSeg seg = at.segs.get(at.para).get(at.line);
                // 같은 높이에 나란히 저장된 조각(개체를 피해 나뉜 한 줄)은 되돌아간 줄이 아니다.
                // Pieces of one line beside an object share a position and are not a restart.
                boolean piece = at.line > 0 && seg.vertPos == last[0] && seg.columnStart != lastStart;
                if (seg.vertPos <= last[0] && !piece) {
                    // [한글] 그 문단에 달린 표나 그림이 남은 자리에 들어가지 않아 문단째 넘어간 때도 있다 (issue1949).
                    // The paragraph also moves on when an object anchored to it does not fit here.
                    double held = 0;
                    for (Control c : para.controls) {
                        ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                        if (at.line == 0 && pl != null && !pl.treatAsChar() && pl.textWrap() <= 1) held += pl.height;
                    }
                    return !at.byLines || partEnd - padBottom - at.bottom <= seg.lineHeight + held + RESTART_SLACK;
                }
                double y = partTop + seg.vertPos;
                if (y + seg.lineHeight > partEnd + 1) return false;
                at.tops.get(at.para).add(y);
                at.bottom = Math.max(at.bottom, y + seg.lineHeight);
                last[0] = seg.vertPos;
                lastStart = seg.columnStart;
            }
            TableControl t = splittableIn(para);
            // [한글] 위아래로 배치한 그림·표가 이 조각을 넘으면 칸마다 나누지 않는다 (doc01 5쪽: 그림이 잘림).
            // An object above and below the text that passes this part's end is left to the usual split.
            if (at.byLines && !para.controls.isEmpty() && !at.tops.get(at.para).isEmpty()) {
                for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, para,
                        ParagraphRenderer.cellFloatTop(ctx, list, at.tops, at.para), 0, width, cellTop)) {
                    ObjectPlacement pl = LineLayout.placementOf(f.control);
                    if (f.control == t || pl == null || pl.textWrap() > 1) continue;
                    if (f.y + f.height > partEnd + 1) return false;
                    at.bottom = Math.max(at.bottom, f.y + f.height);
                }
            }
            if (t == null) continue;
            for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, para,
                    ParagraphRenderer.cellFloatTop(ctx, list, at.tops, at.para), 0, width, cellTop)) {
                if (f.control != t) continue;
                at.inner = t;
                at.innerFrom = 0;
                at.innerY = f.y;
                parts.remove(t);
                if (!layInner(ctx, Math.max(f.y, partTop), partTop, partEnd, padBottom, at, parts, last) && !at.byLines) return false;
                // (한 행도 들어가지 않은 표는 통째로 다음 조각 맨 위로 간다.)
                if (at.inner != null) {
                    at.para++;
                    at.line = 0;
                    return true;
                }
            }
        }
        return true;
    }

    private static int partOf(DoubleList ends, double y) {
        int n = 0;
        while (n + 1 < ends.size() && y >= ends.get(n) - 0.5) n++;
        return n;
    }

    /**
     * [한글] 가운데·아래로 정렬한 칸의 줄을 조각마다 그 조각 안에서 정렬한다: 내용의 아래 끝은 그 조각의 마지막 줄(또는 떠 있는
     * 개체, 나뉜 칸 속 표 조각)의 아래다. 칸 속 표 조각도 자기 조각의 줄과 함께 내린다.
     * Centres (or drops) the lines and the nested pieces of an aligned cell inside each of its parts.
     */
    private static void alignParts(RenderContext ctx, TableControl table, DoubleList rowY, DoubleList ends, Progress[] state,
            PartMap parts) {
        final int partCount = ends.size();
        final int count = table.cells.size();
        final DoubleList colX = TableRenderer.geometry(ctx, table).colX;
        final int cols = colX.size() - 1;
        double[][] contents = new double[count][]; // 칸마다, 조각마다 내용의 아래 끝 (나뉘지 않은 칸은 null)
        ArrayList<ArrayList<TableControl>> inners = new ArrayList<>(); // 나뉜 칸 속 표와 그 자리
        ArrayList<DoubleList> innerYs = new ArrayList<>();
        ArrayList<ArrayList<Integer>> anchors = new ArrayList<>();     // 그 표의 문단이 시작하는 조각
        for (int i = 0; i < count; i++) {
            TableCell c = table.cells.get(i);
            ArrayList<Paragraph> list = listOf(table, c);
            ArrayList<TableControl> inner = new ArrayList<>();
            DoubleList innerY = new DoubleList();
            ArrayList<Integer> anchor = new ArrayList<>();
            inners.add(inner);
            innerYs.add(innerY);
            anchors.add(anchor);
            int[] pad = TableRenderer.padding(table, c);
            double cellTop = rowY.get(c.row);
            double cellBottom = rowY.get(c.row + c.rowSpan);
            // 나뉘지 않은 칸은 보통 표처럼 그릴 때 정렬한다 (TableRenderer.drawSlice).
            // A cell inside one part is aligned when it is drawn, as in any other table.
            boolean split = false;
            for (int n = 0; n < partCount; n++) split = split || (ends.get(n) > cellTop + 1 && ends.get(n) < cellBottom - 1);
            if (!split) continue;
            double width = Math.max(0.0, colX.get(Math.min(c.col + c.colSpan, cols)) - colX.get(Math.min(c.col, cols))
                    - pad[0] - pad[1]);
            double[] content = new double[partCount];
            java.util.Arrays.fill(content, -1.0);
            contents[i] = content;
            ArrayList<DoubleList> tops = state[i].tops;
            for (int k = 0; k < list.size() && k < tops.size(); k++) {
                DoubleList t = tops.get(k);
                if (t.isEmpty()) continue;
                for (int l = 0; l < t.size(); l++) {
                    int n = partOf(ends, t.get(l));
                    content[n] = Math.max(content[n], t.get(l) + state[i].segs.get(k).get(l).lineHeight);
                }
                TableControl held = splittableIn(list.get(k));
                int first = partOf(ends, t.get(0));
                for (ParagraphRenderer.FloatSpot f : ParagraphRenderer.floatSpots(ctx, list.get(k),
                        ParagraphRenderer.cellFloatTop(ctx, list, tops, k), 0, width, cellTop)) {
                    ArrayList<RenderContext.NestedPart> pieces = held != null && f.control == held ? parts.get(held) : null;
                    if (pieces == null) {
                        content[first] = Math.max(content[first], f.y + f.height);
                        continue;
                    }
                    inner.add(held);
                    innerY.add(f.y);
                    anchor.add(first);
                    for (RenderContext.NestedPart p : pieces) {
                        int n = partOf(ends, f.y + p.y);
                        content[n] = Math.max(content[n], f.y + p.y + p.to - p.from);
                    }
                }
            }
        }
        // [한글] 나뉜 행의 조각은 가장 긴 칸의 글 아래와 저장된 행 높이 가운데 아래쪽까지만 내려온다 (TableRenderer.drawnFill 과 같음).
        // A part of a split row reaches the end of its longest cell or the stored row height, whichever is lower.
        double[][] reached = new double[rowY.size() - 1][];
        for (int i = 0; i < count; i++) {
            TableCell c = table.cells.get(i);
            final int r = c.row;
            if (contents[i] == null || c.rowSpan != 1) continue;
            if (reached[r] == null) {
                reached[r] = new double[partCount];
                java.util.Arrays.fill(reached[r], -1.0);
            }
            for (int n = 0; n < partCount; n++) {
                if (contents[i][n] < 0) continue;
                reached[r][n] = Math.max(reached[r][n],
                        Math.max(contents[i][n] + TableRenderer.padding(table, c)[3], rowY.get(r) + c.height));
            }
        }
        // [한글] 여러 행을 합친 칸이 걸치는 행은 쪽 끝까지 늘어난다 (m008). / A row a spanning cell runs through is filled to the page end.
        for (TableCell c : table.cells) {
            if (c.rowSpan <= 1) continue;
            for (int r = c.row; r < c.row + c.rowSpan && r < reached.length; r++) reached[r] = null;
        }
        for (int i = 0; i < count; i++) {
            TableCell c = table.cells.get(i);
            // [한글] 반복을 켠 한 칸 너비 표는 첫 행 뒤의 칸을 조각마다 가운데로 옮기지 않는다 (issue1949, 1770, 9009).
            // One-column tables with a repeat flag keep the later rows' parts at the top.
            if (contents[i] == null || c.vertAlign == 0 || (table.repeatHeader && c.row > 0 && table.cols == 1)) continue;
            int[] pad = TableRenderer.padding(table, c);
            double cellBottom = rowY.get(c.row + c.rowSpan);
            double[] content = contents[i];
            double[] low = reached[c.row];
            ArrayList<DoubleList> tops = state[i].tops;
            ArrayList<TableControl> inner = inners.get(i);
            DoubleList innerY = innerYs.get(i);
            ArrayList<Integer> anchor = anchors.get(i);
            double[] shift = new double[ends.size()];
            for (int n = 0; n < ends.size(); n++) {
                double end = Math.min(ends.get(n), cellBottom);
                if (c.rowSpan == 1 && low != null && ends.get(n) < cellBottom - 1 && low[n] >= 0) end = Math.min(end, low[n]);
                double spare = end - pad[3] - content[n];
                if (content[n] >= 0 && spare > 1) shift[n] = c.vertAlign == 1 ? spare / 2 : spare;
            }
            for (DoubleList t : tops) {
                for (int l = 0; l < t.size(); l++) t.set(l, t.get(l) + shift[partOf(ends, t.get(l))]);
            }
            // 조각의 자리는 표가 놓인 자리(문단과 함께 내려간다)에서 잰 값이다.
            // A piece is placed from the table's own place, which moves with its paragraph.
            for (int n = 0; n < inner.size(); n++) {
                for (RenderContext.NestedPart p : parts.get(inner.get(n))) {
                    p.y += shift[partOf(ends, innerY.get(n) + p.y)] - shift[anchor.get(n)];
                }
            }
        }
    }

    /**
     * [한글] 표를 칸마다 나눈다. firstRoom 은 첫 쪽에, laterRoom 은 다음 쪽부터 조각이 쓸 수 있는 높이 (반복 제목 행 제외).
     * 이 방식에 맞지 않는 표이면 아무것도 바꾸지 않고 false. 맞으면 줄 자리, 칸 속 표 조각, 행 높이, 조각 끝을 ctx 에 적는다.
     * Plans the parts of the table; false (nothing changed) when the table is not of this kind.
     */
    // 나뉘지 않은 칸은 보통 표처럼 그릴 때 정렬한다 (TableRenderer.drawSlice).
    // A cell inside one part is aligned when it is drawn, as in any other table.
    // 조각마다 내용의 아래 끝
    // 나뉜 칸 속 표와 그 자리
    // 그 표의 문단이 시작하는 조각
    // 조각의 자리는 표가 놓인 자리(문단과 함께 내려간다)에서 잰 값이다.
    // A piece is placed from the table's own place, which moves with its paragraph.
    public static boolean plan(RenderContext ctx, TableControl table, double firstRoom, double laterRoom) {
        if (ctx.cellPages.containsKey(table)) return true;
        final boolean byLines = !applies(ctx, table, laterRoom);
        if (byLines && !savedByCells(ctx, table, laterRoom)) return false;
        // [한글] 이런 표에 저장된 높이는 첫 쪽 조각의 높이다. 남은 자리보다 조금 작으면 그 높이에서 끊는다 (doc01 4쪽).
        // The stored height of such a table is its first part's: a little less than the room, it ends the part.
        double saved = table.placement.height;
        if (byLines && saved > 0 && saved < firstRoom && firstRoom - saved <= ROW_OVERHANG) {
            firstRoom = saved;
        }
        // [한글] 저장된 높이가 이 쪽에 남은 자리의 두 배를 넘으면 한컴은 표를 다음 쪽에서 시작했다 (issue9060 151쪽).
        // A stored first part over twice the room left here started on the next page.
        if (byLines && saved > firstRoom * 2 && saved <= laterRoom + ROW_OVERHANG) return false;
        TableGeometry g = TableRenderer.geometry(ctx, table);
        double[] heights = storedRows(table, !byLines);
        int rows = heights.length;
        if (g.rowY.size() != rows + 1) return false;
        int cols = g.colX.size() - 1;

        DoubleList rowY = new DoubleList();
        DoubleList ends = new DoubleList();
        Progress[] state = new Progress[table.cells.size()];
        PartMap parts = new PartMap();
        boolean settled = false;
        for (int pass = 0; pass < MAX_PASSES && !settled; pass++) {
            settled = true;
            rowY.clear();
            rowY.add(0.0);
            for (double h : heights) rowY.add(rowY.back() + h);
            ends.clear();
            parts.clear();
            for (int i = 0; i < state.length; i++) state[i] = new Progress();
            double from = 0;
            int nextRow = 0; // 아직 시작하지 않은 첫 행
            for (int n = 0; settled && from < rowY.back() - 1; n++) {
                if (n >= MAX_PARTS) return false;
                double end = from + (n == 0 ? firstRoom : laterRoom);
                // 앞 쪽에서 이어지는 칸, 그다음 이 조각에서 시작하는 행 차례로 놓는다.
                // First the cells going on from the page before, then the rows starting in this part.
                for (int i = 0; i < table.cells.size(); i++) {
                    if (table.cells.get(i).row >= nextRow || finished(listOf(table, table.cells.get(i)), state[i])) continue;
                    if (!lay(ctx, table, g, cols, rowY, i, from, end, state[i], parts)) return false;
                }
                double unused = 0; // 다음 행이 들어가지 않아 남은 자리 / room the next row does not fit
                for (; nextRow < rows && rowY.get(nextRow) < end - 1; nextRow++) {
                    boolean fits = true;
                    for (int i = 0; i < table.cells.size() && fits; i++) {
                        if (table.cells.get(i).row != nextRow) continue;
                        state[i] = new Progress();
                        state[i].byLines = byLines;
                        fits = lay(ctx, table, g, cols, rowY, i, from, end, state[i], parts);
                    }
                    if (fits) continue;
                    if (rowY.get(nextRow) <= from + 1) return false; // 빈 쪽에도 들어가지 않는다
                    unused = end - rowY.get(nextRow);
                    end = rowY.get(nextRow);
                    break;
                }
                // 내용이 행 아래로 나가는 칸이 있으면 그 칸의 마지막 행을 키워 처음부터 다시 놓는다.
                // A cell whose content passes its bottom makes its last row grow, and the layout starts over.
                for (int i = 0; i < table.cells.size() && settled; i++) {
                    TableCell c = table.cells.get(i);
                    if (c.row >= nextRow) continue;
                    double bottom = rowY.get(c.row + c.rowSpan);
                    int[] pad = TableRenderer.padding(table, c);
                    double need = state[i].bottom + pad[3];
                    if (!finished(listOf(table, c), state[i])) {
                        need = Math.max(need, byLines ? end + unused + 2 : end + pad[2] + pad[3] + 1000);
                    }
                    if (need <= bottom + 1) continue;
                    heights[c.row + c.rowSpan - 1] += need - bottom;
                    settled = false;
                }
                // [한글] 여러 행을 합친 칸이 이 조각에서 끝나면, 글을 앞 쪽에 다 그렸어도 이 조각에 글 전체의 높이만큼은 있어야 한다.
                // 모자라면 걸친 마지막 행이 커진다 (한컴 2020 PDF: 재난문자 표준문안 17번 행).
                // A spanning cell ending in this part keeps room for all its text there, even when the pages before drew it.
                for (int i = 0; i < table.cells.size() && byLines && settled && from > 0; i++) {
                    TableCell c = table.cells.get(i);
                    final int last = c.row + c.rowSpan;
                    if (c.rowSpan <= 1 || rowY.get(c.row) >= from - 1 || rowY.get(last - 1) < from - 1 || rowY.get(last) > end + 1) continue;
                    int[] pad = TableRenderer.padding(table, c);
                    double text = 0;
                    int lastTop = -1;
                    boolean whole = true; // 쪽을 넘지 않은 글 / text that stays on one page
                    for (ArrayList<LineSeg> p : state[i].segs) {
                        for (LineSeg l : p) {
                            whole = whole && l.vertPos >= lastTop;
                            lastTop = l.vertPos;
                            text = Math.max(text, (double) (l.vertPos + l.lineHeight));
                        }
                    }
                    final double lack = pad[2] + text + pad[3] - (rowY.get(last) - from);
                    if (!whole || lack <= 1) continue;
                    heights[last - 1] += lack;
                    settled = false;
                }
                // 다음 행이 들어가지 않아 남은 자리는 앞 행이 쪽 끝까지 늘어나 채운다.
                // The row before the one that does not fit reaches the part's end.
                // 저장된 높이보다 커진 행은 늘어나지 않고 글 아래에서 끝난다.
                // A row that outgrew its stored height does not: it ends below its text.
                if (byLines && settled && unused > 1 && !grownRow(table, nextRow - 1, heights[nextRow - 1])) {
                    heights[nextRow - 1] += unused;
                    settled = false;
                }
                // 이 조각에서 내용이 끝난 행이 저장 높이 때문에 쪽 끝을 조금 넘으면 쪽 끝에 맞춘다.
                // A row done in this part whose stored height passes the end by a little ends there.
                if (byLines && settled && nextRow > 0) {
                    int r = nextRow - 1;
                    double over = rowY.get(r + 1) - end;
                    boolean done = over > 1 && over <= ROW_OVERHANG && heights[r] > over;
                    for (int i = 0; i < table.cells.size() && done; i++) {
                        TableCell c = table.cells.get(i);
                        if (c.row > r || c.row + c.rowSpan <= r) continue;
                        done = finished(listOf(table, c), state[i])
                                && state[i].bottom + TableRenderer.padding(table, c)[3] <= end + 1;
                    }
                    if (done) {
                        heights[r] -= over;
                        settled = false;
                    }
                }
                end = Math.min(end, rowY.back());
                ends.add(end);
                from = end;
            }
        }
        if (!settled || ends.size() < 2) return false;
        if (byLines) alignParts(ctx, table, rowY, ends, state, parts);

        for (int i = 0; i < table.cells.size(); i++) {
            TableCell c = table.cells.get(i);
            ArrayList<Paragraph> list = listOf(table, c);
            double contentTop = rowY.get(c.row) + TableRenderer.padding(table, c)[2];
            for (DoubleList t : state[i].tops) {
                for (int k = 0; k < t.size(); k++) t.set(k, t.get(k) - contentTop);
            }
            for (Paragraph p : list) ctx.keepStoredLines(p);
            ctx.cellTops.put(list, state[i].tops);
        }
        for (Map.Entry<TableControl, ArrayList<RenderContext.NestedPart>> p : parts.entrySet()) {
            ctx.nestedParts.put(p.getKey(), p.getValue());
        }
        TableGeometry own = ctx.tableGeometries.get(table);
        own.rowY = rowY;
        own.spare.clear();
        own.taken.clear();
        ctx.cellPages.put(table, ends);
        return true;
    }

    /** [한글] 칸 하나를 이 조각에 놓는다 (C++ 의 lay 람다). / Lays one cell into the part. */
    private static boolean lay(RenderContext ctx, TableControl table, TableGeometry g, int cols, DoubleList rowY, int i,
            double from, double end, Progress at, PartMap parts) {
        TableCell c = table.cells.get(i);
        int[] pad = TableRenderer.padding(table, c);
        double top = rowY.get(c.row);
        double width = Math.max(0.0, g.colX.get(Math.min(c.col + c.colSpan, cols)) - g.colX.get(Math.min(c.col, cols))
                - pad[0] - pad[1]);
        return layPage(ctx, listOf(table, c), width, top + pad[2], Math.max(from, top) + pad[2], end, pad[3], at, parts);
    }

    /**
     * [한글] plan 으로 나눈 표에서 from 에서 시작하는 조각의 끝. 나누지 않은 표이면 -1.
     * Where the part starting at `from` ends in a table split by plan(); -1 for other tables.
     */
    public static double partEnd(RenderContext ctx, TableControl table, double from) {
        DoubleList ends = ctx.cellPages.get(table);
        if (ends == null) return -1;
        for (int k = 0; k < ends.size(); k++) {
            if (ends.get(k) > from + 0.5) return ends.get(k);
        }
        return ends.back();
    }
}
