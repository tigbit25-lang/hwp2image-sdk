// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.layout;

import hwpimg.model.Caption;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.Document;
import hwpimg.model.GenericControl;
import hwpimg.model.LineSeg;
import hwpimg.model.NoteShape;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.PageDef;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.PictureControl;
import hwpimg.model.Section;
import hwpimg.model.SectionDefControl;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;
import hwpimg.render.LineLayout;
import hwpimg.render.ObjectRenderer;
import hwpimg.render.ParagraphRenderer;
import hwpimg.render.RenderContext;
import hwpimg.render.TableGeometry;
import hwpimg.render.TableRenderer;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.Pair;

import java.util.ArrayList;
import java.util.Collections;
import java.util.IdentityHashMap;
import java.util.Set;

/**
 * [한글] 문서를 쪽으로 나눈다. 한컴이 저장한 줄 정보를 따르고, 쪽을 넘는 표는 행/줄 경계에서 나눠 다음 쪽으로 잇는다. 쪽 수를 한컴과 맞추는 핵심 부분.
 *
 * Splits a document into pages. Body text follows the line segments the
 * authoring program stored: a segment whose vertical position goes back up
 * starts a new column or page. Paragraphs without stored segments are
 * broken here and flowed down the page. Floating tables that run past the
 * bottom of the body continue on the following pages, row by row.
 */
public final class Paginator {
    // A segment counts as moving back up the page when it starts this much above the previous bottom.
    private static final double BACKWARD_TOLERANCE = 1.0;
    private static final int MAX_PAGES = 100000;
    private static final double FULL_WIDTH_SLACK = 3000; // narrower room beside an object holds no text

    private ArrayList<PageLayout.Note> carriedNotes = new ArrayList<>();
    // objects that go to the top of the next page
    private ArrayList<PendingObject> pendingObjects = new ArrayList<>();
    // 종이/쪽 기준 개체가 이미 놓인 줄을 덮지만 저장된 줄은 이 쪽에 이어지는 문단: 한컴은
    // 글줄은 이 쪽에 두고 개체만 다음 쪽(같은 위치)으로 보낸다.
    private Paragraph carryCoverObjects = null;
    // Master pages in force: every page, even pages, odd pages (kept from earlier sections
    // until a section defines its own).
    private ArrayList<Paragraph>[] masterPages = Lists.nullLists(3); // footnotes continued on the next page
    private RenderContext ctx;
    private ArrayList<PageLayout> pages = new ArrayList<>();
    private int sectionIndex = 0;
    private PageDef pageDef = new PageDef();
    private int columnCount = 1;
    private double columnGap = 0;
    // Columns of different widths: stored widths and gaps (scaled to the body width).
    private IntList columnWidths = new IntList();
    private IntList columnGaps = new IntList();
    private int column = 0;
    private boolean columnHasContent = false;
    private double prevBottom = 0; // bottom of the last line in the current column (body-relative)
    private double prevTop = -1; // top of the last line in the current column
    private double flow = 0; // where the next paragraph starts (body-relative)
    // stored lines to move below the page
    private Set<LineSeg> overflowing = Collections.newSetFromMap(new IdentityHashMap<>());
    private boolean afterSlice = false; // the last rows of a split table were just placed on this page
    private Paragraph lastPara = null; // last paragraph of the document
    private Paragraph splitAnchor = null; // anchor of a table continuing on the next page
    private double splitTop = 0; // its top on this page
    private boolean hideFirstEmptyLine = false; // the section hides an empty line at the top of a page
    private boolean overflowTop = false; // the column was just opened by text running past the last one
    private boolean flowAll = false; // the section's stored positions are unusable: lines follow each other
    private Paragraph flowFrom = null;
    // top-level paragraphs of the section  // flowing starts at this paragraph
    private ArrayList<Paragraph> sectionParas = null;
    private double nextLineY = 0; // where the next line of a flowed paragraph starts
    private boolean runOn = false; // the section's stored positions never restart at page tops
    private double notesHeight = 0; // footnotes collected on the current page, with their separator
    private double regionTop = 0;
    // Parallel columns: each column runs down its own pages. The page the columns started on,
    // where they started on it, and the later pages set aside while an earlier page takes the
    // next column.
    private boolean parallel = false;
    private int regionStartPage = 0;
    private double regionFirstTop = 0;
    private ArrayList<PageLayout> parked = new ArrayList<>();
    private double shift = 0; // added to stored positions on this page (they ran past the previous page)
    private Control[] headers = {null, null, null}; // both, even, odd
    private Control[] footers = {null, null, null};
    private GenericControl pageNumberPos = null;
    private ArrayList<Pending> pending = new ArrayList<>();
    private int nextPageNumber = 1;
    private int footnoteCount = 0;
    private int endnoteCount = 0;
    private ArrayList<Pair<Control, Integer>> endnotes = new ArrayList<>(); // waiting endnotes and their numbers

    private interface GatherListFn {
        void call(int index);
    }

    private interface OwnTablesMoveFn {
        void call();
    }

    private interface BesideSquareSlicesFn {
        boolean call();
    }

    public static class Pending {
        public TableControl table = null;
        public double x = 0;
        public double sliceTop = 0; // table coordinate where this page's part starts
        public int zOrder = 0;
        // Offset from its column's left edge, for a table that fits in one column of a page
        // of several: its rows continue in the next column. -1: at x on the next page.
        public double columnOffset = -1;

        /** Deep copy (C++ value semantics). */
        public Pending copy() {
            Pending c = new Pending();
            c.table = table;
            c.x = x;
            c.sliceTop = sliceTop;
            c.zOrder = zOrder;
            c.columnOffset = columnOffset;
            return c;
        }
    }

    public static class PendingObject {
        public Control control = null;
        public double x = 0;
        public int zOrder = 0;
        public double y = -1; // page position to keep (paper- or page-relative objects), or -1: top of the body
    }

    public Paginator(RenderContext ctx) { this.ctx = ctx; }

    public ArrayList<PageLayout> paginate() {
        Document doc = ctx.document();
        for (int s = 0; s < doc.sections.size(); s++) {
            startSection(s, doc.sections.get(s));
            if (s + 1 == doc.sections.size() && !doc.sections.get(s).paragraphs.isEmpty()) {
                lastPara = Lists.back(doc.sections.get(s).paragraphs);
            }
            for (Paragraph para : doc.sections.get(s).paragraphs) {
                placeParagraph(para);
                if (pages.size() > MAX_PAGES) break;
            }
            // Endnotes go at the end of their section or, by default, of the document.
            if (doc.sections.get(s).endnoteShape.placement == 1 || s + 1 == doc.sections.size()) {
                placeEndnotes(doc.sections.get(s).endnoteShape);
            }
        }
        if (pages.isEmpty()) {
            if (!doc.sections.isEmpty()) {
                pageDef = doc.sections.get(0).pageDef.copy();
            }
            addPage();
        }
        finishPage();
        flushParked();
        parallel = false;
        while (!pending.isEmpty() || !carriedNotes.isEmpty() || !pendingObjects.isEmpty()) {
            addPage();
            finishPage();
        }
        return pages;
    }

    private double columnWidth() {
        PageLayout p = Lists.back(pages);
        if (unequalColumns()) {
            return p.bodyWidth * columnWidths.get(column) / columnTotal();
        }
        return (p.bodyWidth - columnGap * (columnCount - 1)) / columnCount;
    }

    private double columnX() {
        if (unequalColumns()) {
            double before = 0;
            for (int k = 0; k < column; k++) {
                before += columnWidths.get(k) + columnGaps.get(k);
            }
            return Lists.back(pages).bodyX + Lists.back(pages).bodyWidth * before / columnTotal();
        }
        return Lists.back(pages).bodyX + column * (columnWidth() + columnGap);
    }

    private boolean unequalColumns() {
        return columnWidths.size() == columnCount && columnCount > 1 && column < columnCount && columnTotal() > 0;
    }

    private double columnTotal() {
        // The widths and the gaps between the columns fill the body (the last gap is not used).
        double total = 0;
        for (int k = 0; k < columnWidths.size(); k++) {
            total += columnWidths.get(k);
            if (k + 1 < columnWidths.size()) {
                total += columnGaps.get(k);
            }
        }
        return total;
    }

    private void startSection(int index, Section section) {
        sectionParas = section.paragraphs;
        sectionIndex = index;
        if (section.sectionDef != null) {
            SectionDefControl def = section.sectionDef;
            for (int i = 0; i < def.lists.size() && i < def.masterPageTypes.size(); i++) {
                int type = def.masterPageTypes.get(i);
                if (type >= 0 && type < 3) {
                    masterPages[type] = def.lists.get(i);
                }
            }
        }
        pageDef = section.pageDef.copy();
        hideFirstEmptyLine = section.hideFirstEmptyLine;
        overflowTop = false;
        columnCount = 1;
        columnGap = 0;
        columnWidths.clear();
        columnGaps.clear();
        flushParked();
        parallel = false;
        // A stored layout whose positions run far past the page height was never paginated
        // (written by another program); such positions are wrapped onto pages here.
        runOn = false;
        {
            PageDef pd = section.pageDef.copy();
            double bodyH = pd.paperHeight() - pd.marginTop - pd.marginHeader - pd.marginBottom - pd.marginFooter;
            int beyond = 0; // consecutive lines stored below the bottom of the body
            double last = -1;
            for (Paragraph p : section.paragraphs) {
                for (LineSeg seg : p.lineSegs) {
                    if (seg.vertPos > bodyH && seg.vertPos > last) {
                        beyond++;
                    } else {
                        beyond = 0;
                    }
                    last = seg.vertPos;
                    if (beyond >= 3 || seg.vertPos > bodyH * 1.5) {
                        runOn = true;
                    }
                }
            }
            // Positions that all restart at the top for short paragraphs with no page breaks were
            // not laid out at all: such sections are flowed here.
            int restarts = 0;
            Paragraph prev = null;
            for (Paragraph p : section.paragraphs) {
                if (p.lineSegs.isEmpty()) continue;
                if (prev != null && p.lineSegs.get(0).vertPos == 0 && prev.lineSegs.get(0).vertPos == 0
                        && (p.breakType & 13) == 0) {
                    LineSeg l = Lists.back(prev.lineSegs);
                    if (l.vertPos + l.lineHeight < bodyH * 0.3) {
                        restarts++;
                    }
                }
                prev = p;
            }
            flowAll = restarts >= 3;
            // A stored layout made for another paper width (the first line of a one-column
            // section much narrower or wider than the body, with nothing wrapped beside it) is
            // stale; Hancom lays such a section out again, and so is it flowed here.
            // Only where it restarts a position on an unfilled page, which a stored layout made
            // for this paper would not.
            boolean earlyRestart = false;
            {
                double end = 0;
                for (Paragraph p : section.paragraphs) {
                    if (p.lineSegs.isEmpty()) continue;
                    LineSeg f = p.lineSegs.get(0);
                    if (f.vertPos + BACKWARD_TOLERANCE < end && (p.breakType & 13) == 0 && end < bodyH * 0.5) {
                        earlyRestart = true;
                    }
                    LineSeg l = Lists.back(p.lineSegs);
                    end = l.vertPos + l.lineHeight;
                }
            }
            if (!flowAll && earlyRestart && !section.paragraphs.isEmpty()
                    && !section.paragraphs.get(0).lineSegs.isEmpty()) {
                Paragraph p = section.paragraphs.get(0);
                int columns = 1;
                boolean square = false;
                for (Control c : p.controls) {
                    GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
                    if (g != null && g.kind() == ControlKind.COLUMN_DEF) {
                        columns = g.columnCount;
                    }
                    if (!Document.isObjectKind(c.kind())) continue;
                    ObjectPlacement pl = LineLayout.placementOf(c);
                    if (pl != null && !pl.treatAsChar() && pl.textWrap() == 0) {
                        square = true;
                    }
                }
                ParaShape ps = ctx.paraShape(p.paraShapeId);
                double bodyW = pd.paperWidth() - pd.marginLeft - pd.marginRight - pd.marginGutter;
                double expect = bodyW - ps.leftMargin - ps.rightMargin;
                LineSeg s = p.lineSegs.get(0);
                if (columns <= 1 && !square && ps.leftMargin == 0 && ps.rightMargin == 0 && s.columnStart == 0
                        && Math.abs(s.segmentWidth - expect) > expect * 0.1) {
                    flowAll = true;
                }
            }
            // A line stored below the bottom that the next line does not restart from was never
            // moved to the next page by the stored layout; it goes there.
            overflowing.clear();
            LineSeg below = null;
            for (Paragraph p : section.paragraphs) {
                for (LineSeg seg : p.lineSegs) {
                    if (below != null && seg.vertPos > below.vertPos) {
                        overflowing.add(below);
                    }
                    below = seg.vertPos >= bodyH ? seg : null;
                }
            }
            if (below != null) {
                overflowing.add(below);
            }
            // Paragraphs without a usable stored layout are laid out here, so the stored positions
            // after them no longer hold; the whole section is flowed instead. A paragraph whose only
            // fault is an object far taller than its stored line is flowed from there on: the
            // positions before it still hold.
            flowFrom = null;
            for (Paragraph p : section.paragraphs) {
                if (flowAll || flowFrom != null) break;
                boolean text = false;
                for (int k = 0; k < p.text.length(); k++) {
                    char c = p.text.charAt(k);
                    if (c > 32) {
                        text = true;
                        break;
                    }
                }
                if (text && !RenderContext.storedLinesUsable(p, ctx.document().docInfo)) {
                    if (RenderContext.tallInlineObject(p)) {
                        flowFrom = p;
                    } else {
                        flowAll = true;
                    }
                }
            }
        }
        if (pages.isEmpty()) {
            addPage();
        } else {
            newPage();
        }
        if (section.sectionDef != null) {
            Lists.back(pages).hideFlags |= section.sectionDef.firstPageHide;
        }
    }

    private void addPage() {
        PageLayout page = new PageLayout();
        page.sectionIndex = sectionIndex;
        page.pageNumber = nextPageNumber++;
        page.pageDef = pageDef.copy();
        PageDef pd = pageDef;
        page.bodyX = pd.marginLeft + pd.marginGutter;
        page.bodyY = pd.marginTop + pd.marginHeader;
        page.bodyWidth = Math.max(1, pd.paperWidth() - pd.marginLeft - pd.marginRight - pd.marginGutter);
        page.bodyHeight = Math.max(1, pd.paperHeight() - pd.marginTop - pd.marginHeader - pd.marginBottom
                - pd.marginFooter);
        pages.add(page);
        column = 0;
        columnHasContent = false;
        prevBottom = 0;
        prevTop = -1;
        flow = 0;
        shift = 0;
        regionTop = 0;
        notesHeight = 0;
        // Footnotes that did not fit on the previous page come first.
        ArrayList<PageLayout.Note> carried = new ArrayList<>();
        Lists.swap(carried, carriedNotes);
        for (PageLayout.Note n : carried) {
            addCarriedNote(n);
        }
        afterSlice = false;
        splitAnchor = null;
        double used = placePending(false);
        // Pictures and drawings that did not fit on the previous page come next.
        ArrayList<PendingObject> objects = new ArrayList<>();
        Lists.swap(objects, pendingObjects);
        for (PendingObject o : objects) {
            PageLayout pg = Lists.back(pages);
            ObjectPlacement pl = LineLayout.placementOf(o.control);
            if (pl == null) continue;
            double top = used > 0 ? used + pl.outerMargin[2] : 0;
            if (o.y >= 0) {
                top = Math.max(top, o.y - pg.bodyY);
            }
            PageLayout.Block b = new PageLayout.Block();
            b.control = o.control;
            b.x = o.x;
            b.y = pg.bodyY + top;
            b.zOrder = o.zOrder;
            pg.blocks.add(b);
            columnHasContent = true;
            prevBottom = top + blockHeight(o.control, pl);
            prevTop = 0;
            used = prevBottom + pl.outerMargin[3];
        }
    }

    /**
     * Places the waiting parts of split tables at the top of the current column, going on
     * into the next columns of the page while rows remain. Returns how far down the current
     * column the finished tables reach (0 when none finished there).
     * With columnOnly, only tables that continue column by column are placed.
     */
    private double placePending(boolean columnOnly) {
        // Rows of a split table continue at the top of the new page, which they fill. A table that
        // ends there leaves the rest of the page to the next waiting table.
        double used = 0;
        while (!pending.isEmpty()) {
            Pending p = pending.get(0).copy();
            if (columnOnly && p.columnOffset < 0) break;
            PageLayout pg = Lists.back(pages);
            TableGeometry g = TableRenderer.geometry(ctx, p.table);
            double gap = 0;
            if (used > 0) {
                gap = p.table.placement.outerMargin[2];
                if (used + gap + 1000 > pg.bodyHeight) break;
            }
            // Title rows repeat above the continued rows when the table asks and they leave room.
            double header = TableRenderer.headerHeight(ctx, p.table);
            if (header > pg.bodyHeight / 2 || p.sliceTop < header) {
                header = 0;
            }
            // Footnotes carried over from the previous page keep their place at the bottom.
            double space = pg.bodyHeight - used - gap - header - notesHeight;
            double end = TableRenderer.cut(ctx, p.table, p.sliceTop, space, pg.bodyHeight);
            // 한컴은 이어지는 쪽에서 행 경계로 자를 때 표 아래 바깥 여백까지 남긴다 (마지막 조각이 아닐 때).
            // 행 안을 자르는 경우는 그대로 둔다.
            double margin = Math.max(0, p.table.placement.outerMargin[3]);
            if (margin > 0 && g.rowY.back() - p.sliceTop > space) {
                double reduced = TableRenderer.cut(ctx, p.table, p.sliceTop, space - margin, pg.bodyHeight);
                boolean rowEdge = Lists.binarySearch(g.rowY, reduced) && Lists.binarySearch(g.rowY, end);
                if (rowEdge && reduced > p.sliceTop + 1) {
                    end = reduced;
                }
            }
            if (used > 0 && end <= p.sliceTop + 1) break;
            pending.remove(0);
            tableNotes(p.table, p.sliceTop, end >= g.rowY.back() - 1 ? 1e18 : end, used + gap + end - p.sliceTop
                    + header);
            PageLayout.Block b = new PageLayout.Block();
            b.control = p.table;
            b.x = p.columnOffset >= 0 ? columnX() + p.columnOffset : p.x;
            b.y = pg.bodyY + used + gap;
            b.headerHeight = header;
            b.sliceTop = p.sliceTop;
            b.sliceBottom = end;
            b.zOrder = p.zOrder;
            pg.blocks.add(b.copy());
            boolean done = end >= g.rowY.back() - 1;
            // Text stored below the last rows may share this page.
            columnHasContent = true;
            afterSlice = done;
            prevBottom = used + gap + end - b.sliceTop + header;
            prevTop = 0;
            if (!done) {
                p.sliceTop = end;
                pending.add(0, p.copy());
                // On a page of several columns the rows go on at the top of the next column.
                if (p.columnOffset >= 0 && !parallel && column + 1 < columnCount) {
                    column++;
                    columnHasContent = false;
                    prevBottom = regionTop;
                    prevTop = -1;
                    flow = regionTop;
                    shift = regionTop;
                    used = 0;
                    continue;
                }
                break;
            }
            used = prevBottom + p.table.placement.outerMargin[3];
        }
        return used;
    }

    private static int pageParity(PageLayout page) {
        // 1 even, 2 odd, as in the apply-page field of headers and footers.
        return page.pageNumber % 2 == 0 ? 1 : 2;
    }

    private void finishPage() {
        if (pages.isEmpty()) return;
        PageLayout p = Lists.back(pages);
        if (p.controlsSettled) return;
        p.controlsSettled = true;
        int parity = pageParity(p);
        p.header = headers[parity] != null ? headers[parity] : headers[0];
        p.footer = footers[parity] != null ? footers[parity] : footers[0];
        p.masterPage = masterPages[parity] != null ? masterPages[parity] : masterPages[0];
        p.pageNumberPos = pageNumberPos;
    }

    private void newPage() {
        finishPage();
        // Parallel columns: a column after the first continues on the pages its earlier column
        // already filled, then on new pages.
        int keep = parallel ? column : 0;
        if (parallel && !parked.isEmpty()) {
            pages.add(parked.get(0));
            parked.remove(0);
            enterPage(keep);
            return;
        }
        addPage();
        if (keep > 0 && keep < columnCount) {
            column = keep;
        }
        // Pages that only carry the rest of a split table.
        while (!pending.isEmpty()) {
            finishPage();
            addPage();
            if (pages.size() > MAX_PAGES) break;
        }
    }

    private void nextColumn() {
        if (parallel) {
            newPage(); // a parallel column runs on down its own pages
            return;
        }
        if (column + 1 < columnCount) {
            column++;
            columnHasContent = false;
            // Columns of a column definition started part way down the page begin where it started.
            prevBottom = regionTop;
            prevTop = -1;
            flow = regionTop;
            shift = regionTop;
            // Rows of a table split in the previous column continue at the top of this one.
            boolean columnTables = false;
            for (Pending p : pending) {
                columnTables = columnTables || p.columnOffset >= 0;
            }
            if (columnTables) {
                placePending(true);
            }
        } else {
            newPage();
        }
    }

    private void startColumnRegion(Paragraph para) {
        // A new column definition starts below everything already on the page (in every column of
        // the previous one); its stored positions start again at 0 there.
        PageLayout pg = Lists.back(pages);
        double top = column == 0 ? nextLineY : 0;
        if (!columnHasContent) {
            top = 0;
        }
        for (PageLayout.Line l : pg.lines) {
            if (l.para == null || l.noteNumber > 0) continue;
            ArrayList<LineSeg> ls = ctx.lineSegs(l.para, l.width);
            if (l.seg < 0 || l.seg >= ls.size()) continue;
            LineSeg s = ls.get(l.seg);
            int advance = s.textHeight > 0 ? Math.min(s.textHeight, s.lineHeight) : s.lineHeight;
            top = Math.max(top, l.y - pg.bodyY + advance + Math.max(0, s.lineSpacing));
        }
        top = Math.max(top, nextLineY * (columnHasContent ? 1 : 0));
        ArrayList<LineSeg> segs = ctx.lineSegs(para, columnWidth());
        double first = segs.isEmpty() ? 0 : segs.get(0).lineHeight;
        if (top + first > pg.bodyHeight - notesHeight) {
            newPage();
            return;
        }
        column = 0;
        regionTop = top;
        prevTop = -1;
        prevBottom = top;
        nextLineY = top;
        flow = top;
        // Stored positions that start again above the content go below it.
        if (!segs.isEmpty() && !ctx.synthesized(para) && segs.get(0).vertPos + shift + BACKWARD_TOLERANCE < top) {
            shift = top - segs.get(0).vertPos;
        }
    }

    private void enterPage(int keepColumn) {
        // A page set aside earlier becomes the current page again, in column keepColumn.
        column = keepColumn < columnCount ? keepColumn : 0;
        columnHasContent = false;
        boolean first = pages.size() - 1 == regionStartPage;
        regionTop = first ? regionFirstTop : 0;
        prevBottom = regionTop;
        prevTop = -1;
        flow = regionTop;
        shift = regionTop;
        nextLineY = regionTop;
        notesHeight = 0;
        overflowTop = false;
    }

    private void parallelColumnBreak() {
        // The next parallel column starts back on the page the columns started on; the pages the
        // previous column ran on to wait until this column reaches them.
        finishPage();
        if (regionStartPage >= pages.size()) {
            regionStartPage = pages.size() - 1;
        }
        ArrayList<PageLayout> later = new ArrayList<>(pages.subList(regionStartPage + 1, pages.size()));
        pages.subList(regionStartPage + 1, pages.size()).clear();
        later.addAll(parked);
        parked = later;
        enterPage(column + 1);
    }

    // top of the columns of the column definition in force on this page
    private void flushParked() {
        // Pages set aside for parallel columns that no later column reached follow in order.
        if (parked.isEmpty()) return;
        finishPage();
        for (PageLayout p : parked) {
            pages.add(p);
        }
        parked.clear();
        PageLayout last = Lists.back(pages);
        column = 0;
        columnHasContent = !last.lines.isEmpty() || !last.blocks.isEmpty();
        regionTop = 0;
        prevTop = -1;
        shift = 0;
        // Later text goes below everything on that page.
        double bottom = 0;
        for (PageLayout.Line l : last.lines) {
            if (l.para == null) continue;
            ArrayList<LineSeg> ls = ctx.lineSegs(l.para, l.width);
            if (l.seg < 0 || l.seg >= ls.size()) continue;
            LineSeg s = ls.get(l.seg);
            bottom = Math.max(bottom, l.y - last.bodyY + s.lineHeight + Math.max(0, s.lineSpacing));
        }
        prevBottom = bottom;
        flow = bottom;
        nextLineY = bottom;
    }

    private void applyPageControls(Paragraph para, int depth) {
        for (Control c : para.controls) {
            if (depth < 2 && Document.isObjectKind(c.kind())) {
                // Page controls placed inside table cells or text boxes still act on this page.
                for (ArrayList<Paragraph> list : c.lists) {
                    for (Paragraph p : list) {
                        applyPageControls(p, depth + 1);
                    }
                }
                continue;
            }
            GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
            if (g == null) continue;
            int apply = Math.max(0, Math.min(2, g.applyPage));
            PageLayout page = Lists.back(pages);
            switch (g.kind()) {
                case HEADER:
                    headers[apply] = g;
                    // A page already settled (re-entered by a parallel column, or continued after
                    // parked pages) takes a header defined on it directly.
                    if (page.controlsSettled && (apply == 0 || apply == pageParity(page))) {
                        page.header = g;
                    }
                    break;
                case FOOTER:
                    footers[apply] = g;
                    if (page.controlsSettled && (apply == 0 || apply == pageParity(page))) {
                        page.footer = g;
                    }
                    break;
                case PAGE_NUMBER_POS:
                    pageNumberPos = g;
                    break;
                case PAGE_HIDE:
                    page.hideFlags |= g.hideFlags;
                    break;
                case NEW_NUMBER:
                    if (g.numberType == 0) {
                        page.pageNumber = Math.max(1, g.newNumber);
                        nextPageNumber = page.pageNumber + 1;
                    }
                    break;
                default:
                    break;
            }
        }
    }

    /** Height of a footnote's text, or of the part from `from` on. */
    private double noteHeight(Control c, double from) {
        if (c.lists.isEmpty()) return 0;
        return Math.max(0.0, ParagraphRenderer.listHeight(ctx, c.lists.get(0), Lists.back(pages).bodyWidth) - from);
    }

    // a footnote numbered on an earlier page
    private void addCarriedNote(PageLayout.Note note) {
        NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
        notesHeight += Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes;
        notesHeight += noteHeight(note.control, note.sliceTop);
        Lists.back(pages).notes.add(note.copy());
    }

    private void addNote(Control cValue) {
        Control[] c = {cValue};
        if (c[0].kind() == ControlKind.FOOTNOTE) {
            int num = ++footnoteCount;
            ctx.noteNumbers.put(c[0], num);
            PageLayout.Note note = new PageLayout.Note();
            note.control = c[0];
            note.number = num;
            // Footnotes take the bottom of the page: text flowed here stops above them.
            NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
            notesHeight += Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes;
            if (!c[0].lists.isEmpty()) {
                notesHeight += ParagraphRenderer.listHeight(ctx, c[0].lists.get(0), Lists.back(pages).bodyWidth);
            }
            Lists.back(pages).notes.add(note);
        } else if (c[0].kind() == ControlKind.ENDNOTE) {
            ctx.noteNumbers.put(c[0], ++endnoteCount);
            endnotes.add(new Pair<>(c[0], endnoteCount));
        }
    }

    private void collectNestedNotes(Control object, int depth) {
        if (depth > 8) return;
        for (ArrayList<Paragraph> list : object.lists) {
            for (Paragraph p : list) {
                for (Control c : p.controls) {
                    if (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE) {
                        addNote(c);
                    } else if (Document.isObjectKind(c.kind())) {
                        collectNestedNotes(c, depth + 1);
                    }
                }
            }
        }
        for (Control child : object.children) {
            collectNestedNotes(child, depth + 1);
        }
    }

    private void gatherNotes(Control object, int depth, ArrayList<Control> out) {
        if (depth > 8) return;
        for (ArrayList<Paragraph> list : object.lists) {
            for (Paragraph p : list) {
                for (Control c : p.controls) {
                    if (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE) {
                        out.add(c);
                    } else if (Document.isObjectKind(c.kind())) {
                        gatherNotes(c, depth + 1, out);
                    }
                }
            }
        }
        for (Control child : object.children) {
            gatherNotes(child, depth + 1, out);
        }
    }

    /**
     * Adds the notes in the cells of a floating table whose first row starts in [from, to) (the
     * caption's with the first part): they go on the page that shows those rows. Footnotes that
     * do not fit below `contentBottom` (body-relative) continue on the next page, as Hancom
     * prints them.
     */
    private void tableNotes(TableControl table, double from, double to, double contentBottom) {
        TableGeometry g = TableRenderer.geometry(ctx, table);
        int rows = g.rowY.size() - 1;
        ArrayList<Control> notes = new ArrayList<>();
        GatherListFn gatherList = (index) -> {
            if (index < 0 || index >= table.lists.size()) return;
            for (Paragraph p : table.lists.get(index)) {
                for (Control c : p.controls) {
                    if (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE) {
                        notes.add(c);
                    } else if (Document.isObjectKind(c.kind())) {
                        gatherNotes(c, 1, notes);
                    }
                }
            }
        };
        if (from <= 0) {
            gatherList.call(table.caption.list);
        }
        for (TableCell cell : table.cells) {
            double top = g.rowY.get(Math.max(0, Math.min(cell.row, rows)));
            if (top + 1 < from || top + 1 >= to) continue;
            gatherList.call(cell.listIndex);
        }
        for (Control c : notes) {
            placeNote(c, contentBottom);
        }
    }

    /**
     * Adds a note referred to by content ending at `contentBottom` (body-relative): a footnote
     * that does not fit below it continues on the next page, as Hancom prints it.
     */
    private void placeNote(Control c, double contentBottom) {
        double room = Lists.back(pages).bodyHeight - contentBottom;
        if (c.kind() == ControlKind.FOOTNOTE && !carriedNotes.isEmpty()) {
            // Numbered here, printed on the next page after the ones already waiting.
            PageLayout.Note n = new PageLayout.Note();
            n.control = c;
            n.number = ++footnoteCount;
            ctx.noteNumbers.put(c, n.number);
            carriedNotes.add(n);
            return;
        }
        double before = notesHeight;
        int count = Lists.back(pages).notes.size();
        addNote(c);
        if (c.kind() != ControlKind.FOOTNOTE || notesHeight <= room + 1 || Lists.back(pages).notes.size() <= count) {
            return;
        }
        // It does not fit below the text that refers to it. A short note goes to the next page;
        // a long one is split: the lines that fit stay here and the rest continues there.
        PageLayout.Note n = Lists.back(Lists.back(pages).notes).copy();
        double full = notesHeight - before;
        double text = noteHeight(c, 0);
        double avail = room - before - (full - text); // room for the note's own lines
        double cut = 0;
        if (full >= Lists.back(pages).bodyHeight / 4 && !c.lists.isEmpty() && avail > 0) {
            ArrayList<Paragraph> list = c.lists.get(0);
            double width = Lists.back(pages).bodyWidth;
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, width, null);
            for (int k = 0; k < list.size(); k++) {
                ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), width);
                for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                    if (tops.get(k).get(i) + segs.get(i).lineHeight <= avail) {
                        cut = Math.max(cut, tops.get(k).get(i) + segs.get(i).lineHeight
                                + Math.max(0, segs.get(i).lineSpacing));
                    }
                }
            }
            if (cut >= text - 1) {
                cut = 0;
            }
        }
        Lists.back(pages).notes.remove(Lists.back(pages).notes.size() - 1);
        notesHeight = before;
        if (cut > 0) {
            n.sliceBottom = cut;
            PageLayout.Note rest = n.copy();
            rest.sliceTop = cut;
            rest.sliceBottom = -1;
            NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
            notesHeight += Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes;
            notesHeight += cut;
            Lists.back(pages).notes.add(n.copy());
            carriedNotes.add(rest);
        } else if (full < Lists.back(pages).bodyHeight / 4) {
            carriedNotes.add(n.copy());
        } else {
            // Nothing of a long note fits: it stays whole here, as before.
            addCarriedNote(n);
        }
    }

    private void collectNotes(Paragraph para, int from, int to) {
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        LineLayout.inlineControls(para, objects, fields);
        int f = 0;
        int o = 0;
        int n = para.text.length();
        for (int i = 0; i < Math.min(to, n); i++) {
            char ch = para.text.charAt(i);
            if (ch == Document.OBJECT_CHAR) {
                // Notes inside tables and text boxes count where their object stands; those of a
                // floating table go with the page showing their rows (placeFloats()).
                if (o < objects.size() && i >= from) {
                    ObjectPlacement pl = LineLayout.placementOf(objects.get(o));
                    boolean floatingTable = objects.get(o).kind() == ControlKind.TABLE && pl != null
                            && !pl.treatAsChar();
                    if (!floatingTable) {
                        collectNestedNotes(objects.get(o), 0);
                    }
                }
                o++;
                continue;
            }
            if (ch != Document.FIELD_CHAR) continue;
            if (f < fields.size() && i >= from) {
                placeNote(fields.get(f), prevBottom);
            }
            f++;
        }
    }

    private void placeParagraph(Paragraph para) {
        boolean newColumnDef = false;
        for (Control c : para.controls) {
            GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
            if (g != null && g.kind() == ControlKind.COLUMN_DEF) {
                columnCount = Math.max(1, Math.min(255, g.columnCount));
                columnGap = Math.max(0, g.columnGap);
                columnWidths = g.columnWidths.copy();
                columnGaps = g.columnGaps.copy();
                flushParked();
                parallel = g.columnType == 2 && columnCount > 1;
                newColumnDef = true;
                if (column >= columnCount) {
                    column = 0;
                }
            }
        }
        boolean hasContent = columnHasContent || !Lists.back(pages).lines.isEmpty()
                || !Lists.back(pages).blocks.isEmpty();
        // The empty paragraph that ends the document opens no page of its own when the last page
        // has no room left for it (Hancom prints none).
        boolean emptyEnd = para == lastPara && para.controls.isEmpty() && columnHasContent;
        for (int k2 = 0; k2 < para.text.length(); k2++) {
            char c = para.text.charAt(k2);
            emptyEnd = emptyEnd && c <= 32;
        }
        if (emptyEnd) {
            ArrayList<LineSeg> endSegs = ctx.lineSegs(para, columnWidth());
            emptyEnd = endSegs.size() == 1 && nextLineY + endSegs.get(0).lineHeight > Lists.back(pages).bodyHeight
                    - notesHeight;
        }
        if ((para.breakType & 5) != 0 && hasContent && !emptyEnd) {
            newPage();
            // The rest of a table split before the break fills the new page; the text after the
            // break starts on the page after it, as Hancom prints it.
            int guard = 0;
            while (!Lists.back(pages).blocks.isEmpty() && Lists.back(pages).lines.isEmpty() && guard++ < MAX_PAGES) {
                newPage();
            }
        } else if ((para.breakType & 8) != 0 && parallel && column + 1 < columnCount) {
            parallelColumnBreak();
        } else if ((para.breakType & 8) != 0 && columnHasContent) {
            nextColumn();
        } else if ((para.breakType & 2) != 0 && hasContent) {
            startColumnRegion(para);
        }
        // An object of this paragraph placed on the paper that no text can go beside, over lines
        // already on this page: Hancom moves the paragraph and its object to the next page.
        // When the stored layout keeps the paragraph's first line on this page right after the
        // previous one, Hancom keeps the line here and moves only the object to the next page.
        carryCoverObjects = null;
        if ((para.breakType & 5) == 0 && columnHasContent && objectCoversPlacedLines(para)) {
            if (storedLineStays(para)) {
                carryCoverObjects = para;
            } else {
                nextColumn();
            }
        }
        if (newColumnDef) {
            regionStartPage = pages.size() - 1;
            regionFirstTop = regionTop;
        }
        ParaShape ps = ctx.paraShape(para.paraShapeId);
        double width = columnWidth();
        ArrayList<LineSeg> segs = ctx.lineSegs(para, width);
        boolean synth = ctx.synthesized(para);
        if (para == flowFrom) {
            flowAll = true;
        }
        boolean flowed = flowAll && !synth;
        double synthBase = flow;
        double paraTop = flow + ps.spacingBefore;
        int anchorPage = pages.size() - 1;
        double anchorX = columnX();
        boolean controlsApplied = false;
        boolean floatsPlaced = false;
        for (int j = 0; j < segs.size(); j++) {
            LineSeg seg = segs.get(j);
            // A line the stored layout starts on the next page, whose first character anchors an
            // object placed above and below text: the object stands where the line would have
            // followed on this page (Hancom fills the page with it), and the line moves on.
            boolean floatsEarly = false;
            if (!flowed && !synth && j > 0 && seg.vertPos + BACKWARD_TOLERANCE < segs.get(j - 1).vertPos
                    && columnHasContent && !parallel) {
                ArrayList<Control> objects = new ArrayList<>();
                ArrayList<Control> fields = new ArrayList<>();
                LineLayout.inlineControls(para, objects, fields);
                int idx = 0;
                for (int k = 0; k < para.text.length() && !floatsEarly; k++) {
                    if (para.text.charAt(k) != Document.OBJECT_CHAR) continue;
                    Control c = idx < objects.size() ? objects.get(idx) : null;
                    idx++;
                    if (c == null || k != seg.textStart) continue;
                    ObjectPlacement pl = LineLayout.placementOf(c);
                    floatsEarly = pl != null && !pl.treatAsChar() && pl.textWrap() == 1 && pl.vertRelTo() == 2
                            && floatLine(para, c) == j && nextLineY + 1000 < Lists.back(pages).bodyHeight
                            - notesHeight;
                }
                if (floatsEarly) {
                    placeFloats(para, pages.size() - 1, Lists.back(pages).bodyY + nextLineY, columnX(), j);
                }
            }
            double[] vp = {0};
            if (flowed || synth) {
                // Lines laid out here (or whose stored positions are unusable) follow each other;
                // floating objects above and below text are placed first and the text goes below them.
                int adv = seg.textHeight > 0 ? Math.min(seg.textHeight, seg.lineHeight) : seg.lineHeight;
                int fit = synth ? seg.lineHeight : adv;
                if (synth) {
                    vp[0] = synthBase + seg.vertPos;
                } else {
                    vp[0] = j == 0 ? flow + ps.spacingBefore : nextLineY;
                }
                boolean blank = para.controls.isEmpty();
                for (int k2 = 0; k2 < para.text.length(); k2++) {
                    char c = para.text.charAt(k2);
                    blank = blank && c <= 32;
                }
                if (j == 0) {
                    // Where the section hides the first empty line of a page, an empty paragraph that
                    // starts on the page stays there even when it runs past the bottom.
                    boolean stays = hideFirstEmptyLine && blank && vp[0] < Lists.back(pages).bodyHeight - notesHeight;
                    if (vp[0] + fit > Lists.back(pages).bodyHeight - notesHeight && columnHasContent && !stays) {
                        nextColumn();
                        overflowTop = true;
                        vp[0] = regionTop + (synth ? ps.spacingBefore : 0);
                    }
                    paraTop = vp[0];
                    anchorPage = pages.size() - 1;
                    anchorX = columnX();
                    // Objects of a paragraph that holds nothing but objects placed above and below
                    // text start below the ones already there instead of on top of them.
                    if (anchorOnlyPara(para)) {
                        paraTop = belowFloats(vp[0], 1, null, false);
                    }
                    int before = Lists.back(pages).blocks.size();
                    placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop, anchorX, 0);
                    floatsPlaced = true;
                    if (Lists.back(pages).blocks.size() > before) {
                        columnHasContent = true;
                    }
                }
                // A table of this paragraph that moved whole to the next page takes the paragraph along.
                if (j == 0 && floatsPlaced) {
                    boolean movedWhole = false;
                    for (Pending w : pending) {
                        if (w.sliceTop > 0) continue;
                        for (Control c : para.controls) {
                            movedWhole = movedWhole || c == w.table;
                        }
                    }
                    // Not when another object of the paragraph stayed on this page.
                    for (PageLayout.Block blk : Lists.back(pages).blocks) {
                        for (Control c : para.controls) {
                            movedWhole = movedWhole && blk.control != c;
                        }
                    }
                    if (movedWhole && columnHasContent) {
                        nextColumn();
                        overflowTop = true;
                        vp[0] = regionTop;
                        paraTop = regionTop;
                        anchorPage = pages.size() - 1;
                        anchorX = columnX();
                    }
                }
                // A paragraph holding nothing but objects keeps its line beside its own objects
                // placed above and below text; the text after it goes below them.
                boolean anchorOnly = anchorOnlyPara(para);
                // Not when one of them continues on the next page: the line goes after it.
                for (Pending w : pending) {
                    for (Control c : para.controls) {
                        anchorOnly = anchorOnly && c != w.table;
                    }
                }
                double pushed = anchorOnly && j == 0 && floatsPlaced ? vp[0] : belowFloats(vp[0], adv, null, false);
                if (pushed > vp[0]) {
                    vp[0] = pushed;
                }
                // An empty paragraph that starts on the page stays there even when it runs past the
                // bottom; it would only open a blank page.
                boolean keepBlank = blank && vp[0] < Lists.back(pages).bodyHeight - notesHeight;
                if (vp[0] + fit > Lists.back(pages).bodyHeight - notesHeight && columnHasContent && !keepBlank) {
                    nextColumn();
                    overflowTop = true;
                    vp[0] = belowFloats(regionTop, adv, null, false);
                }
                if (synth) {
                    synthBase = vp[0] - seg.vertPos;
                }
                // "Hide the first empty line": an empty paragraph pushed to the top of a page by
                // the text before it takes no room there.
                if (hideFirstEmptyLine && blank && overflowTop && !columnHasContent && segs.size() == 1) {
                    overflowTop = false;
                    if (!controlsApplied) {
                        applyPageControls(para, 0);
                    }
                    flow = 0;
                    return;
                }
            } else {
                vp[0] = seg.vertPos + shift;
                // Empty lines that overflow the bottom of a page are stored stacked at the same
                // position as the previous line; they stay on that page. A repeated position at the
                // very top means the previous line filled the page.
                boolean[] stacked = {vp[0] == prevTop && vp[0] > 0};
                boolean[] blankPara = {para.controls.isEmpty()};
                for (int k2 = 0; k2 < para.text.length(); k2++) {
                    char c = para.text.charAt(k2);
                    blankPara[0] = blankPara[0] && c <= 32;
                }
                // An empty line stored overlapping a line already past the bottom of the body,
                // itself still at the very bottom, stays on that page
                // (it prints nothing), instead of opening a page of its own.
                if (!stacked[0] && blankPara[0] && segs.size() == 1 && vp[0] > 0
                        && vp[0] + BACKWARD_TOLERANCE < prevBottom && columnHasContent
                        && nextLineY > Lists.back(pages).bodyHeight - notesHeight && vp[0] + seg.lineHeight
                        + Math.max(0, seg.lineSpacing) > Lists.back(pages).bodyHeight - notesHeight) {
                    stacked[0] = true;
                }
                // Text wrapped around an object stores one segment on each side at the same position.
                if (j > 0 && seg.vertPos == segs.get(j - 1).vertPos
                        && seg.columnStart != segs.get(j - 1).columnStart) {
                    stacked[0] = true;
                }
                // Text stored below a table that continues on the next page is stored on that page.
                if (splitAnchor != null && para != splitAnchor && vp[0] >= splitTop && !stacked[0]
                        && columnHasContent) {
                    nextColumn();
                    vp[0] = seg.vertPos + regionTop;
                    if (j == 0) {
                        paraTop = Math.max(regionTop, vp[0] - ps.spacingBefore - ownFloatRoom(para,
                                vp[0] - regionTop));
                    }
                }
                // Text stored just below the last rows of a table continued here: the rows came out
                // a little taller than stored (or the repeated title rows were not counted), so the
                // text moves down instead of to another page.
                double repeated = 0;
                boolean columnLines = false; // lines already in this column
                for (PageLayout.Line l : Lists.back(pages).lines) {
                    columnLines = columnLines || Math.abs(l.x - columnX()) < 1;
                }
                if (!columnLines && !Lists.back(pages).blocks.isEmpty()) {
                    repeated = Lists.back(Lists.back(pages).blocks).headerHeight;
                }
                if (afterSlice && seg.vertPos > 0 && vp[0] < prevBottom && vp[0] + repeated + 2000 > prevBottom) {
                    shift += prevBottom - vp[0];
                    vp[0] = prevBottom;
                }
                afterSlice = false;
                // A page that so far holds only tables carried over from the previous page: a line of
                // the paragraph that owns one of them, stored below the others, starts there as stored
                // and its own table moves below it.
                OwnTablesMoveFn ownTablesMove = () -> {
                    PageLayout pg = Lists.back(pages);
                    if (stacked[0] || column != 0 || !pg.lines.isEmpty()
                            || vp[0] + BACKWARD_TOLERANCE >= prevBottom) return;
                    double othersBottom = 0;
                    boolean ownAny = false;
                    for (PageLayout.Block b : pg.blocks) {
                        boolean own = false;
                        for (Control c : para.controls) {
                            own = own || c == b.control;
                        }
                        if (own && b.sliceTop <= 0) {
                            ownAny = true;
                            continue;
                        }
                        double h = b.sliceBottom >= 0 ? b.sliceBottom - b.sliceTop + b.headerHeight : prevBottom;
                        othersBottom = Math.max(othersBottom, b.y - pg.bodyY + h);
                    }
                    if (!ownAny || othersBottom > vp[0] + BACKWARD_TOLERANCE) return;
                    double lineBottom = vp[0] + seg.lineHeight + Math.max(0, seg.lineSpacing);
                    for (PageLayout.Block b : pg.blocks) {
                        boolean own = false;
                        for (Control c : para.controls) {
                            own = own || c == b.control;
                        }
                        if (own && b.sliceTop <= 0 && b.y - pg.bodyY < lineBottom) {
                            b.y = pg.bodyY + lineBottom;
                        }
                    }
                    prevBottom = othersBottom;
                };
                // The empty paragraph that ends the document, stored at the top of a page of its
                // own because the last page had no room left for it, stays at the end of that page
                // (Hancom prints no page for it).
                if (para == lastPara && segs.size() == 1 && para.controls.isEmpty() && columnHasContent
                        && vp[0] + BACKWARD_TOLERANCE < prevBottom && nextLineY
                        + seg.lineHeight > Lists.back(pages).bodyHeight - notesHeight) {
                    boolean empty = true;
                    for (int k2 = 0; k2 < para.text.length(); k2++) {
                        char c = para.text.charAt(k2);
                        empty = empty && c <= 32;
                    }
                    if (empty) {
                        stacked[0] = true;
                        vp[0] = prevBottom;
                    }
                }
                // 어울림(글 옆으로 흐름) 표의 이어진 조각만 있는 새 쪽에서, 저장된 위치가 그 쪽 맨 위부터
                // 다시 시작하는 빈 줄은 한컴처럼 표 옆(같은 쪽)에 둔다. 빈 줄은 아무것도 찍지 않으므로
                // 다음 쪽으로 밀면 빈 쪽만 생긴다.
                BesideSquareSlicesFn besideSquareSlices = () -> {
                    PageLayout pg = Lists.back(pages);
                    if (!blankPara[0] || !pg.lines.isEmpty() || pg.blocks.isEmpty()
                            || vp[0] + seg.lineHeight > pg.bodyHeight - notesHeight) {
                        return false;
                    }
                    for (PageLayout.Block blk : pg.blocks) {
                        ObjectPlacement bp = blk.control != null ? LineLayout.placementOf(blk.control) : null;
                        if (blk.sliceTop <= 0 || bp == null || bp.textWrap() != 0) return false;
                    }
                    return true;
                };
                int guard = 0;
                ownTablesMove.call();
                while (vp[0] + BACKWARD_TOLERANCE < prevBottom && columnHasContent && !stacked[0] && guard++ < 1000) {
                    nextColumn();
                    vp[0] = seg.vertPos + regionTop;
                    if (besideSquareSlices.call()) {
                        stacked[0] = true;
                    }
                    ownTablesMove.call();
                    if (j == 0) {
                        paraTop = Math.max(regionTop, vp[0] - ps.spacingBefore - ownFloatRoom(para,
                                vp[0] - regionTop));
                    }
                    // 새 쪽에 이어진 표 조각 위에 제목 행이 반복되면 그만큼 저장 위치보다 아래로 밀린다
                    // (위의 같은 규칙과 똑같이 반복된 제목 행 높이를 더해 준다).
                    double carriedHeader = 0;
                    if (Lists.back(pages).lines.isEmpty() && !Lists.back(pages).blocks.isEmpty()) {
                        carriedHeader = Lists.back(Lists.back(pages).blocks).headerHeight;
                    }
                    if (afterSlice && seg.vertPos > 0 && vp[0] < prevBottom && vp[0] + carriedHeader
                            + 2000 > prevBottom) {
                        shift += prevBottom - vp[0];
                        vp[0] = prevBottom;
                    }
                    afterSlice = false;
                }
                // A line stored where an earlier object placed above and below text ended up (its rows
                // came out taller than stored) goes below the object, and the text after it follows.
                // (An empty paragraph only leaves room; moving it could open a blank page.)
                if (!stacked[0] && columnHasContent && !blankPara[0]) {
                    int adv = seg.textHeight > 0 ? Math.min(seg.textHeight, seg.lineHeight) : seg.lineHeight;
                    double pushed = belowFloats(vp[0], adv, para, true);
                    if (pushed > vp[0] + 1) {
                        shift += pushed - vp[0];
                        vp[0] = pushed;
                        if (j == 0) {
                            paraTop = Math.max(paraTop, vp[0] - ps.spacingBefore);
                        }
                        if (vp[0] + adv > Lists.back(pages).bodyHeight - notesHeight) {
                            nextColumn();
                            vp[0] = belowFloats(regionTop, adv, para, true);
                            shift = vp[0] - seg.vertPos;
                            if (j == 0) {
                                paraTop = vp[0];
                            }
                        }
                    }
                }
                // Stored positions that run on past the bottom of the page (the stored layout never
                // restarted them) continue at the top of the next page.
                // (Empty lines stored past the bottom before more text stay on their page, where
                // they print nothing, as Hancom keeps them; the document's last one still moves.)
                boolean below = runOn ? vp[0] > Lists.back(pages).bodyHeight + BACKWARD_TOLERANCE
                        : vp[0] >= Lists.back(pages).bodyHeight && (overflowing.contains(seg) ? 1 : 0) != 0
                        && !(blankPara[0] && segs.size() == 1 && para != lastPara);
                if (below && columnHasContent && !stacked[0]) {
                    nextColumn();
                    shift = regionTop - seg.vertPos + (j == 0 ? ps.spacingBefore : 0);
                    vp[0] = seg.vertPos + shift;
                    if (j == 0) {
                        paraTop = regionTop;
                    }
                }
            }
            if (j == 0) {
                anchorPage = pages.size() - 1;
                anchorX = columnX();
            }
            if (!controlsApplied) {
                applyPageControls(para, 0);
                controlsApplied = true;
            }
            PageLayout.Line line = new PageLayout.Line();
            line.para = para;
            line.seg = j;
            line.x = columnX();
            line.y = Lists.back(pages).bodyY + vp[0];
            line.width = columnWidth();
            Lists.back(pages).lines.add(line);
            columnHasContent = true;
            overflowTop = false;
            // The next line starts after the text height plus line spacing (the line height can be
            // larger, e.g. for a tall equation); negative spacing lets it start inside this one.
            prevTop = vp[0];
            int advance = seg.textHeight > 0 ? Math.min(seg.textHeight, seg.lineHeight) : seg.lineHeight;
            prevBottom = vp[0] + advance + Math.min(0, seg.lineSpacing);
            nextLineY = prevBottom + Math.max(0, seg.lineSpacing);
            int from = seg.textStart;
            int to = j + 1 < segs.size() ? segs.get(j + 1).textStart : para.text.length();
            collectNotes(para, from, to);
            // Floating objects go with the first line, before later lines can move to another page
            // (a table split from here must continue on the very next page).
            if (j == 0 && !floatsPlaced) {
                // A paragraph that starts beside an earlier object placed above and below text
                // starts below it (its stored line shows where), so its own objects go there too.
                if (anchorPage == pages.size() - 1) {
                    double below = belowFloats(paraTop, 1, null, false);
                    if (below > paraTop) {
                        paraTop = Math.max(paraTop, Math.min(below, vp[0]));
                    }
                }
                placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop, anchorX, 0);
                // A table set in the line as a character goes below the paragraph's own object
                // placed above and below text (the stored line may sit on top of it); when it no
                // longer fits there it moves to the next page (on pages of one column).
                boolean inlineTable = false;
                for (Control c : para.controls) {
                    ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                    inlineTable = inlineTable || (c.kind() == ControlKind.TABLE && pl != null && pl.treatAsChar());
                }
                if (!flowed && !synth && inlineTable && columnCount == 1 && anchorPage == pages.size() - 1) {
                    double pushed = belowFloats(vp[0], advance, null, false);
                    if (pushed > vp[0] + 1) {
                        PageLayout.Line moved = Lists.back(Lists.back(pages).lines).copy();
                        if (pushed + advance > Lists.back(pages).bodyHeight - notesHeight) {
                            Lists.back(pages).lines.remove(Lists.back(pages).lines.size() - 1);
                            nextColumn();
                            pushed = belowFloats(0, advance, null, false);
                            moved.x = columnX();
                            moved.width = columnWidth();
                            Lists.back(pages).lines.add(moved);
                            columnHasContent = true;
                            shift = pushed - seg.vertPos;
                        } else {
                            shift += pushed - vp[0];
                        }
                        Lists.back(Lists.back(pages).lines).y = Lists.back(pages).bodyY + pushed;
                        vp[0] = pushed;
                        prevTop = vp[0];
                        prevBottom = vp[0] + advance + Math.min(0, seg.lineSpacing);
                        nextLineY = prevBottom + Math.max(0, seg.lineSpacing);
                    }
                }
            }
            if (j > 0 && !floatsEarly) {
                placeFloats(para, pages.size() - 1, Lists.back(pages).bodyY + vp[0], columnX(), j);
            }
        }
        if (!controlsApplied) {
            applyPageControls(para, 0);
        }
        if (!segs.isEmpty()) {
            // prevBottom_ has any negative spacing
            flow = prevBottom + Math.max(0, Lists.back(segs).lineSpacing) + ps.spacingAfter;
        }
        if (segs.isEmpty()) {
            placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop, anchorX, -1);
        }
    }

    private double ownFloatRoom(Paragraph para, double room) {
        // Room the stored layout left above a paragraph's first line for its own objects placed
        // above and below text (they go above the line, at the top of the page).
        double extent = 0;
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
            extent = Math.max(extent, (double) (pl.vertOffset + pl.outerMargin[2] + pl.height + pl.outerMargin[3]));
        }
        if (extent <= 0 || room < extent - 100 || room > extent + 1000) return 0;
        return extent;
    }

    private boolean objectCoversPlacedLines(Paragraph para) {
        PageLayout page = Lists.back(pages);
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar() || pl.vertAlign() != 0) continue;
            int rel = pl.vertRelTo();
            if (rel != 0 && rel != 1) continue;
            if (!coversText(pl, columnWidth())) continue;
            double top = (rel == 0 ? pl.vertOffset - page.bodyY : pl.vertOffset) - pl.outerMargin[2];
            double bottom = top + pl.outerMargin[2] + pl.height + pl.outerMargin[3];
            int covered = 0;
            for (PageLayout.Line l : page.lines) {
                if (l.para == para || l.noteNumber > 0 || Math.abs(l.x - columnX()) > 1) continue;
                double y = l.y - page.bodyY;
                if (y >= top && y < bottom) {
                    covered++;
                }
            }
            if (covered >= 2) return true;
        }
        return false;
    }

    private static boolean coversText(ObjectPlacement pl, double columnWidth) {
        // 글이 옆으로 갈 수 없는 개체: 위아래 배치이거나, 어울림이라도 단 너비를 거의 다 차지한다.
        return pl.textWrap() == 1 || (pl.textWrap() == 0 && pl.width + pl.outerMargin[0]
                + pl.outerMargin[1] > columnWidth - FULL_WIDTH_SLACK);
    }

    private boolean storedLineStays(Paragraph para) {
        // 저장된 첫 줄이 앞 줄 바로 뒤(이 쪽 안)에 있으면 한컴이 그 줄을 이 쪽에 둔 것이다.
        if (flowAll || ctx.synthesized(para) || columnCount != 1 || parallel) return false;
        ArrayList<LineSeg> segs = ctx.lineSegs(para, columnWidth());
        if (segs.isEmpty()) return false;
        double vp = segs.get(0).vertPos + shift;
        return vp + BACKWARD_TOLERANCE >= prevBottom && vp + segs.get(0).lineHeight <= Lists.back(pages).bodyHeight
                - notesHeight;
    }

    /** The paragraph holds only objects placed above and below text (and blanks). */
    private static boolean anchorOnlyPara(Paragraph para) {
        boolean anchorOnly = false;
        for (Control c : para.controls) {
            ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
            if (pl != null && !pl.treatAsChar() && pl.textWrap() == 1) {
                anchorOnly = true;
            }
        }
        for (int k = 0; k < para.text.length(); k++) {
            char c = para.text.charAt(k);
            anchorOnly = anchorOnly && (c <= 32 || c == Document.OBJECT_CHAR);
        }
        return anchorOnly;
    }

    /**
     * Moves a line at `vp` below the objects placed above and below text on this page
     * (except those of `owner`; with `placedOnly`, only those that fit on the page).
     */
    private double belowFloats(double vp, double height, Paragraph owner, boolean placedOnly) {
        PageLayout page = Lists.back(pages);
        for (int pass = 0; pass < 8; pass++) {
            boolean moved = false;
            for (PageLayout.Block b : page.blocks) {
                if (b.layer != 0 || b.control == null) continue;
                boolean own = false;
                if (owner != null) {
                    for (Control c : owner.controls) {
                        own = own || c == b.control;
                    }
                }
                if (own) continue;
                ObjectPlacement pl = LineLayout.placementOf(b.control);
                if (pl == null || pl.treatAsChar()) continue;
                // Square wrapping with no room left beside the object blocks the lines like
                // top-and-bottom wrapping.
                boolean blocks = pl.textWrap() == 1 || (pl.textWrap() == 0 && pl.width + pl.outerMargin[0]
                        + pl.outerMargin[1] > columnWidth() - FULL_WIDTH_SLACK);
                if (!blocks) continue;
                // Only objects over the current column move its lines.
                double colLeft = columnX();
                double colRight = colLeft + columnWidth();
                if (b.x + pl.width <= colLeft + 1 || b.x >= colRight - 1) continue;
                double h = pl.height;
                if (b.control.kind() == ControlKind.TABLE) {
                    TableControl table = (TableControl) b.control;
                    h = b.sliceBottom >= 0 ? b.sliceBottom - b.sliceTop + b.headerHeight : TableRenderer.geometry(ctx,
                            table).rowY.back();
                }
                double top = b.y - page.bodyY - pl.outerMargin[2];
                double bottom = b.y - page.bodyY + h + pl.outerMargin[3];
                // A caption above or below the object takes room too (on the slice it is drawn with).
                Caption cap = b.control.caption;
                if (cap.list >= 0 && cap.list < b.control.lists.size() && (cap.side == 2 || cap.side == 3)) {
                    double capH = ParagraphRenderer.listHeight(ctx, b.control.lists.get(cap.list), pl.width)
                            + cap.gap;
                    boolean last = b.sliceBottom < 0 || b.control.kind() != ControlKind.TABLE
                            || b.sliceBottom >= TableRenderer.geometry(ctx, (TableControl) b.control).rowY.back();
                    if (cap.side == 3 && last) {
                        bottom += capH;
                    }
                    if (cap.side == 2 && b.sliceTop <= 0) {
                        top -= capH;
                    }
                }
                // Objects running past the bottom of the page were not placed where the stored
                // layout had them; the stored lines do not account for them.
                if (placedOnly && b.sliceBottom < 0 && bottom > page.bodyHeight + 1) continue;
                if (vp < bottom && vp + height > top) {
                    vp = bottom;
                    moved = true;
                }
            }
            if (!moved) break;
        }
        return vp;
    }

    /** Flows the endnotes collected so far after the body text, below a separator. */
    private void placeEndnotes(NoteShape shape) {
        if (endnotes.isEmpty() || pages.isEmpty()) return;
        ArrayList<Pair<Control, Integer>> notes = new ArrayList<>();
        Lists.swap(notes, endnotes);
        double bodyH = Lists.back(pages).bodyHeight;
        double y = columnHasContent ? Math.max(prevBottom, 0.0) : 0.0;
        y += shape.aboveLine;
        if (y >= bodyH && columnHasContent) {
            nextColumn();
            y = 0;
        }
        if (shape.lineType > 0) {
            double width = columnWidth();
            PageLayout.Rule rule = new PageLayout.Rule();
            rule.x = columnX();
            rule.y = Lists.back(pages).bodyY + y;
            rule.length = shape.lineLength > 0 && shape.lineLength < width ? shape.lineLength : width;
            if (shape.lineLength < 0) {
                rule.length = width / 3;
            }
            rule.lineType = shape.lineType;
            rule.lineWidth = shape.lineWidth;
            rule.color = shape.lineColor;
            Lists.back(pages).rules.add(rule);
            columnHasContent = true;
        }
        y += shape.belowLine;
        for (int n = 0; n < notes.size(); n++) {
            Control note = notes.get(n).first;
            // The gap between notes replaces the spacing after the last line of the previous note.
            if (n > 0) {
                y = prevBottom + shape.betweenNotes;
            }
            if (note.lists.isEmpty()) continue;
            double base = 0;
            double lastVp = -1e18;
            boolean first = true;
            for (Paragraph para : note.lists.get(0)) {
                double width = columnWidth();
                ArrayList<LineSeg> segs = ctx.lineSegs(para, width);
                if (segs.isEmpty()) continue;
                ParaShape ps = ctx.paraShape(para.paraShapeId);
                boolean synth = ctx.synthesized(para);
                if (first || synth) {
                    base = y - segs.get(0).vertPos + (first ? 0 : ps.spacingBefore);
                }
                first = false;
                int anchorPage = pages.size() - 1;
                double anchorX = columnX();
                double paraTop = base + segs.get(0).vertPos;
                for (int j = 0; j < segs.size(); j++) {
                    LineSeg seg = segs.get(j);
                    // Stored note positions start again at 0 where the authoring program moved the
                    // note to the next column. That break can be stale (Hancom re-flows notes when the
                    // gap between them changes), so a restart only continues from the current position
                    // and the column break comes from the overflow check below.
                    if (!synth && seg.vertPos + BACKWARD_TOLERANCE < lastVp) {
                        base = y - seg.vertPos;
                    }
                    double vp = base + seg.vertPos;
                    int advance = seg.textHeight > 0 ? Math.min(seg.textHeight, seg.lineHeight) : seg.lineHeight;
                    if (vp + advance > Lists.back(pages).bodyHeight && columnHasContent) {
                        nextColumn();
                        // 새 단/쪽 맨 위에 넘어온 표가 먼저 놓였으면 그 아래에서 이어 간다.
                        double top = columnHasContent ? Math.max(0.0, prevBottom) : 0.0;
                        base = top - seg.vertPos;
                        vp = top;
                        if (j == 0) {
                            paraTop = top;
                        }
                    }
                    if (j == 0) {
                        anchorPage = pages.size() - 1;
                        anchorX = columnX();
                    }
                    PageLayout.Line line = new PageLayout.Line();
                    line.para = para;
                    line.seg = j;
                    line.x = columnX();
                    line.y = Lists.back(pages).bodyY + vp;
                    line.width = columnWidth();
                    line.noteNumber = notes.get(n).second;
                    Lists.back(pages).lines.add(line);
                    columnHasContent = true;
                    prevTop = vp;
                    prevBottom = vp + advance + Math.min(0, seg.lineSpacing);
                    y = prevBottom + Math.max(0, seg.lineSpacing);
                    lastVp = seg.vertPos;
                    if (j == 0) {
                        placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop, anchorX, -1);
                    }
                    if (pages.size() > MAX_PAGES) return;
                }
                if (synth) {
                    y += ps.spacingAfter;
                }
            }
        }
        flow = y;
    }

    /**
     * First position at or below `vp` where a line of `height` clears the floating objects
     * on the current page that text does not run beside.
     */
    private double blockHeight(Control c, ObjectPlacement pl) {
        if (c.kind() == ControlKind.TABLE) {
            return TableRenderer.geometry(ctx, (TableControl) c).rowY.back();
        }
        return pl.height;
    }

    /** Line whose objects placeFloats() places `control` with. */
    private int floatLine(Paragraph para, Control control) {
        ObjectPlacement pl = LineLayout.placementOf(control);
        if (pl == null || pl.textWrap() != 1 || pl.vertRelTo() != 2) return 0;
        ArrayList<LineSeg> segs = ctx.lineSegs(para, columnWidth());
        if (segs.size() < 2) return 0;
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        LineLayout.inlineControls(para, objects, fields);
        int idx = 0;
        for (int k = 0; k < para.text.length(); k++) {
            if (para.text.charAt(k) != Document.OBJECT_CHAR) continue;
            if (idx < objects.size() && objects.get(idx) == control) {
                int line = 0;
                while (line + 1 < segs.size() && segs.get(line + 1).textStart <= k) {
                    line++;
                }
                return line;
            }
            idx++;
        }
        return 0;
    }

    private double turnedPictureTop(Paragraph para, Control c, ObjectPlacement pl, double paraTop, double y) {
        // A picture turned a quarter turn that stands taller than wide, placed beside text: Hancom
        // shows it lower by half the difference of its sides (its box turned about the centre of the
        // box it had before the turn), and below the lines of its paragraph that the stored layout
        // left the full width (the picture does not cover them).
        if (c.kind() != ControlKind.PICTURE || pl.textWrap() != 0 || pl.vertRelTo() != 2) return y;
        PictureControl pic = (PictureControl) c;
        double[] m = pic.geometry.matrix;
        if (pic.geometry.inGroup || Math.abs(m[0]) > 1e-6 || Math.abs(m[4]) > 1e-6 || Math.abs(m[1]) < 1e-6
                || Math.abs(m[3]) < 1e-6 || pl.height <= pl.width) {
            return y;
        }
        y += (pl.height - pl.width) / 2.0;
        ArrayList<LineSeg> segs = ctx.lineSegs(para, columnWidth());
        if (segs.isEmpty()) return y;
        for (LineSeg s : segs) {
            if (s.columnStart != 0 || s.segmentWidth < columnWidth() * 0.9) continue; // text wrapped beside it
            double top = paraTop + s.vertPos - segs.get(0).vertPos;
            double bottom = top + s.lineHeight;
            if (top < y + pl.height && bottom > y) {
                y = bottom + Math.max(0, s.lineSpacing);
            }
        }
        return y;
    }

    /**
     * Places the floating objects of `para` whose anchor is in line `line` (-1: all of them).
     * Objects above and below text anchored after the first line go with their own line;
     * the others go with the first.
     */
    private void placeFloats(Paragraph para, int pageIndex, double paraTop, double colX, int line) {
        int firstOwn = pages.get(pageIndex).blocks.size();
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar()) continue;
            if (line >= 0 && floatLine(para, c) != line) continue;
            PageLayout page = pages.get(pageIndex);
            ctx.paperWidth = page.pageDef.paperWidth();
            ctx.paperHeight = page.pageDef.paperHeight();
            ctx.bodyX = page.bodyX;
            ctx.bodyY = page.bodyY;
            ctx.bodyWidth = page.bodyWidth;
            ctx.bodyHeight = page.bodyHeight;
            double[] x = {0};
            double[] y = {0};
            ObjectRenderer.floatPosition(ctx, pl, paraTop, colX, columnWidth(), x, y);
            double[] capX = {0};
            double[] capY = {0};
            ObjectRenderer.captionShift(ctx, c, pl.width, capX, capY);
            x[0] += capX[0];
            y[0] += capY[0];
            int wrap = pl.textWrap();
            y[0] = turnedPictureTop(para, c, pl, paraTop, y[0]);
            if (para == carryCoverObjects && pageIndex + 1 == pages.size() && pl.vertAlign() == 0
                    && (pl.vertRelTo() == 0 || pl.vertRelTo() == 1) && coversText(pl, columnWidth())) {
                PendingObject o = new PendingObject();
                o.control = c;
                o.x = x[0];
                o.y = y[0];
                o.zOrder = pl.zOrder;
                pendingObjects.add(o);
                continue;
            }
            PageLayout.Block b = new PageLayout.Block();
            b.control = c;
            b.x = x[0];
            b.y = y[0];
            b.zOrder = pl.zOrder;
            b.layer = wrap == 2 ? 2 : wrap == 3 ? 3 : 0;
            double bottom = page.bodyY + page.bodyHeight;
            // Objects anchored to one paragraph that may not overlap stack below each other.
            boolean stackedDown = false;
            if ((wrap == 0 || wrap == 1) && pl.vertRelTo() == 2 && pl.flowWithText() && !pl.allowOverlap()) {
                double w = pl.width;
                double h = blockHeight(c, pl);
                for (int pass = 0; pass < 16; pass++) {
                    boolean moved = false;
                    for (int bi = firstOwn; bi < page.blocks.size(); bi++) {
                        PageLayout.Block o = page.blocks.get(bi);
                        ObjectPlacement op = LineLayout.placementOf(o.control);
                        if (op == null || op.allowOverlap() || !op.flowWithText() || op.vertRelTo() != 2) continue;
                        int ow = op.textWrap();
                        if (ow != 0 && ow != 1) continue;
                        double oh = o.sliceBottom >= 0 ? o.sliceBottom - o.sliceTop + o.headerHeight
                                : blockHeight(o.control, op);
                        boolean across = x[0] - pl.outerMargin[0] < o.x + op.width + op.outerMargin[1]
                                && o.x - op.outerMargin[0] < x[0] + w + pl.outerMargin[1];
                        boolean down = y[0] - pl.outerMargin[2] < o.y + oh + op.outerMargin[3]
                                && o.y - op.outerMargin[2] < y[0] + h + pl.outerMargin[3];
                        if (across && down) {
                            y[0] = o.y + oh + op.outerMargin[3] + pl.outerMargin[2];
                            moved = true;
                            stackedDown = true;
                        }
                    }
                    if (!moved) break;
                }
                b.y = y[0];
            }
            if (c.kind() == ControlKind.TABLE) {
                TableControl table = (TableControl) c;
                double height = TableRenderer.geometry(ctx, table).rowY.back(); // rows may have grown
                // Tables kept inside the page split across pages, even in front of or behind text.
                boolean splits = wrap == 0 || wrap == 1 || pl.flowWithText();
                // The outer margin below the table may hang past the bottom of the body.
                // A table whose stored object height fits stays whole when its rows came out a little
                // taller.
                double fitHeight = height;
                if (pl.height > 0 && height > pl.height && height - pl.height < 1000) {
                    fitHeight = pl.height;
                }
                if (splits && pl.vertRelTo() == 2 && y[0] + fitHeight > bottom + Math.max(1, pl.outerMargin[3])) {
                    b.sliceTop = 0;
                    b.sliceBottom = TableRenderer.cut(ctx, table, 0, Math.max(0.0, bottom - y[0]), page.bodyHeight);
                    // Almost nothing of the table fits: it starts on the next page instead.
                    boolean sliver = b.sliceBottom < 1500 && y[0] > page.bodyY + 1;
                    if (b.sliceBottom < height - 1
                            && (sliver || ((table.pageBreak == 0 || stackedDown) && height <= page.bodyHeight
                            && y[0] > page.bodyY + 1))) {
                        // A table that may not be split, or that was pushed below another, moves whole
                        // to the next page.
                        Pending p = new Pending();
                        p.table = table;
                        p.x = x[0];
                        p.sliceTop = 0;
                        p.zOrder = b.zOrder;
                        // 다단에서는 다음 쪽이 아니라 다음 단 맨 위로 옮긴다 (나뉘는 표와 같은 규칙).
                        if (columnCount > 1 && !parallel && pl.width <= columnWidth() + 300) {
                            p.columnOffset = x[0] - colX;
                        }
                        pending.add(p);
                        continue;
                    }
                    if (b.sliceBottom < height - 1) {
                        Pending p = new Pending();
                        p.table = table;
                        p.x = x[0];
                        p.sliceTop = b.sliceBottom;
                        p.zOrder = b.zOrder;
                        if (columnCount > 1 && !parallel && pl.width <= columnWidth() + 300) {
                            p.columnOffset = x[0] - colX;
                        }
                        pending.add(p);
                        if (wrap == 1 && pageIndex + 1 == pages.size()) {
                            splitTop = y[0] - page.bodyY;
                            splitAnchor = para;
                        }
                    }
                }
                boolean part = b.sliceBottom >= 0 && b.sliceBottom < height - 1;
                tableNotes(table, 0, part ? b.sliceBottom : 1e18, y[0] - page.bodyY + (part ? b.sliceBottom
                        : height));
            } else if ((wrap == 0 || wrap == 1) && pl.vertRelTo() == 2 && pl.flowWithText() && columnCount == 1
                    && pageIndex + 1 == pages.size()) {
                // A picture or drawing that runs past the bottom goes to the top of the next page
                // (when it fits on a page); its paragraph stays.
                double h = blockHeight(c, pl);
                // A stored layout shows it: the next paragraph starts again on the next page just
                // below where the object went.
                boolean moves = true;
                if (!flowAll && !ctx.synthesized(para) && !para.lineSegs.isEmpty()) {
                    moves = false;
                    ArrayList<Paragraph> ps = sectionParas;
                    int at = Lists.identityIndex(ps, para);
                    if (at >= 0 && at + 1 < ps.size()) {
                        Paragraph next = ps.get(at + 1);
                        if (!next.lineSegs.isEmpty()) {
                            double v = next.lineSegs.get(0).vertPos;
                            double extent = h + pl.outerMargin[2] + pl.outerMargin[3];
                            moves = v + BACKWARD_TOLERANCE < Lists.back(para.lineSegs).vertPos && v >= extent - 100
                                    && v <= extent + 3000;
                        }
                    }
                }
                if (moves && y[0] + h > bottom + 1 && h <= page.bodyHeight && y[0] > page.bodyY + 1) {
                    PendingObject o = new PendingObject();
                    o.control = c;
                    o.x = x[0];
                    o.zOrder = b.zOrder;
                    pendingObjects.add(o);
                    continue;
                }
            } else if ((wrap == 0 || wrap == 1) && pl.vertRelTo() == 2 && pl.flowWithText() && columnCount > 1
                    && !parallel && column + 1 < columnCount && pageIndex + 1 == pages.size()) {
                // 다단: 단 아래로 넘치는 그림/개체는 (단 너비 안에 들어가면) 다음 단 맨 위에 놓는다.
                // 한컴도 이렇게 옮기고, 저장된 줄 위치도 다음 단 글이 그 아래에서 시작한다.
                double h = blockHeight(c, pl);
                if (y[0] + h > bottom + 1 && h <= page.bodyHeight && y[0] > page.bodyY + 1
                        && pl.width <= columnWidth() + 300) {
                    int saved = column;
                    column++;
                    double nextX = columnX();
                    column = saved;
                    b.x = nextX + (x[0] - colX);
                    b.y = page.bodyY + pl.outerMargin[2];
                }
            }
            page.blocks.add(b);
        }
    }
}
