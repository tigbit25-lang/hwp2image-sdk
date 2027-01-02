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
    /** [한글] 저장된 첫 조각 높이를 따르는 한도 (HU, 행 한두 개). */
    private static final double STORED_PART_SLACK = 5000.0;
    private static final int MAX_PAGES = 100000;

    // 행 경계에서만 나누는 표가 이어지는 쪽에서 바깥 여백 외에 더 남기는 자리 (1pt, 한컴 2024 실측).
    // Extra room a row-split table leaves free on a continuation page besides its outer margins.
    private static final double ROW_SPLIT_RESERVE = 85.0;
    // [한글] 칸 안에서 나누는 표의 첫 조각을 행 안에서 자를 때 더 남기는 자리 (1pt, 한컴 2024 저장 높이로 확인).
    // Extra room the first part of a cell-splitting table leaves when it is cut inside a row.
    private static final double FIRST_PART_ROW_GAP = 100.0;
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
    // [한글] 지금 구역의 정의(마지막 쪽·임의 쪽 바탕쪽)와 그 구역 첫 쪽의 번호(pages 안 위치).
    private SectionDefControl sectionDef = null;
    private int sectionFirstPage = 0;
    private RenderContext ctx;
    private ArrayList<PageLayout> pages = new ArrayList<>();
    private int sectionIndex = 0;
    private PageDef pageDef = new PageDef();
    private int columnCount = 1;
    private double columnGap = 0;
    // Columns of different widths: stored widths and gaps (scaled to the body width).
    private IntList columnWidths = new IntList();
    private IntList columnGaps = new IntList();
    // [한글] 단 구분선과, 이 쪽의 지금 단 구역에 구분선을 이미 넣었는지.
    private int columnLineType = 0;
    private int columnLineWidth = 0;
    private int columnLineColor = 0;
    private boolean columnRegionDone = false;
    private int column = 0;
    private boolean columnHasContent = false;
    private double prevBottom = 0; // bottom of the last line in the current column (body-relative)
    private double prevTop = -1; // top of the last line in the current column
    private double flow = 0; // where the next paragraph starts (body-relative)
    // stored lines to move below the page
    private Set<LineSeg> overflowing = Collections.newSetFromMap(new IdentityHashMap<>());
    /** paginate 끝에서 그리는 위치만 옮길 표 블록 (쪽 번호, 표, 옮길 거리). */
    private static final class DrawShift {
        final int page;
        final Control control;
        final double dy;

        DrawShift(int page, Control control, double dy) {
            this.page = page;
            this.control = control;
            this.dy = dy;
        }
    }

    private final ArrayList<DrawShift> drawShifts = new ArrayList<>();
    private boolean afterSlice = false; // the last rows of a split table were just placed on this page
    // number of pages when text after a split table was moved up (Paginator.cpp, liftAfterSlice)
    private int liftedPage = 0;
    private int shiftedPage = 0; // page (1-based) that text pushed from its stored place opened
    private Paragraph lastPara = null; // last paragraph of the document
    private Paragraph nextPara = null; // paragraph after the one being placed (same section)
    private Paragraph splitAnchor = null; // anchor of a table continuing on the next page
    private double splitTop = 0; // its top on this page
    private boolean hideFirstEmptyLine = false; // the section hides an empty line at the top of a page
    private boolean overflowTop = false; // the column was just opened by text running past the last one
    private boolean neverPaged = false; // the saved layout never broke pages: nothing of it is used
    private boolean flowRestarts = false; // flowed only because its stored positions keep restarting at 0
    private boolean flowAll = false; // the section's stored positions are unusable: lines follow each other
    private Paragraph flowFrom = null;
    // top-level paragraphs of the section  // flowing starts at this paragraph
    private ArrayList<Paragraph> sectionParas = null;
    // [한글] 지금 놓는 문단의 구역 안 위치 (C++ 판의 문단 주소 비교 대신).
    private int paraIndex = -1;
    private double nextLineY = 0; // where the next line of a flowed paragraph starts
    private boolean runOn = false; // the section's stored positions never restart at page tops
    private double notesHeight = 0; // footnotes collected on the current page, with their separator
    private double regionTop = 0;
    // Parallel columns: each column runs down its own pages. The page the columns started on,
    // where they started on it, and the later pages set aside while an earlier page takes the
    // next column.
    private boolean parallel = false;
    private boolean balanced = false; // [한글] 배분 다단. Balanced newspaper columns.
    private int regionStartPage = 0;
    private double regionFirstTop = 0;
    private ArrayList<PageLayout> parked = new ArrayList<>();
    private double shift = 0; // added to stored positions on this page (they ran past the previous page)
    private boolean restoreShift = false; // shift to use from the next paragraph on (after a keep-with-next move)
    private double nextShift = 0;
    private Control[] headers = {null, null, null}; // both, even, odd
    private Control[] footers = {null, null, null};
    private final int[] headerSection = {0, 0, 0}; // section each one was set in
    private final int[] footerSection = {0, 0, 0};
    private GenericControl pageNumberPos = null;
    private ArrayList<Pending> pending = new ArrayList<>();
    // Page on which a waiting table was put off to the next page while text flows on (see placePending).
    private int deferredPage = 0;
    private int nextPageNumber = 1;
    private int footnoteCount = 0;
    private int endnoteCount = 0;
    // notes numbered anew by a new-number control
    private final IdentityHashMap<Control, Integer> noteRestarts = new IdentityHashMap<>();
    private ArrayList<Pair<Control, Integer>> endnotes = new ArrayList<>(); // waiting endnotes and their numbers

    private interface TextAsBeforeFn {
        void call();
    }

    private interface HoldsTextFn {
        boolean call();
    }

    private interface MovedWholeFn {
        boolean call(Paragraph self);
    }

    private interface GatherListFn {
        void call(int index);
    }

    private interface LiftAfterSliceFn {
        void call();
    }

    private interface BesideSquareSlicesFn {
        boolean call();
    }

    public static class Pending {
        public TableControl table = null;
        public double x = 0;
        public double sliceTop = 0; // table coordinate where this page's part starts
        public double used = 0; // see PageLayout.Block.used
        public double[] carry = null; // lines carried over from the previous part (TableRenderer.carriedLines)
        public int zOrder = 0;
        // Offset from its column's left edge, for a table that fits in one column of a page
        // of several: its rows continue in the next column. -1: at x on the next page.
        public double columnOffset = -1;
        // [한글] 앞 표의 마지막 조각 아래에는 통째로 들어갈 때만 놓는다. 아니면 그다음 쪽에서 시작한다.
        // Goes below another table's last part only when it fits there whole.
        public boolean ownPage = false;

        /** Deep copy (C++ value semantics). */
        public Pending copy() {
            Pending c = new Pending();
            c.table = table;
            c.x = x;
            c.sliceTop = sliceTop;
            c.used = used;
            c.carry = carry == null ? null : carry.clone();
            c.zOrder = zOrder;
            c.columnOffset = columnOffset;
            c.ownPage = ownPage;
            return c;
        }
    }

    public static class PendingObject {
        public Control control = null;
        public double x = 0;
        public int zOrder = 0;
        public double y = -1; // page position to keep (paper- or page-relative objects), or -1: top of the body
        public double captionTop = 0; // [한글] 위에 단 캡션의 높이. Height of a caption above it.
    }

    public Paginator(RenderContext ctx) { this.ctx = ctx; }

    // [한글] 한컴이 나눈 적이 없는 저장 배치인지 (다른 프로그램이 쓴 파일): 본문 아래로 잇달아 이어지는 줄이 본문 높이의 1.5배를
    // 넘거나, 줄이 바로 윗줄 속에서 시작하는 일이 셋 중 하나꼴이거나, 줄의 가로 위치가 거의 모두 왼쪽 여백을 이미 품어 본문 오른쪽을 넘는다 (종이 기준). 한컴은 이런 문서의 줄 정보를 하나도 쓰지 않고 줄부터
    // 다시 나눈다 (issue2019, hwpx-02의 한컴 PDF).
    // Whether Hancom never laid a section out (written by another program): lines run on below its body to over one
    // and a half times its height, a third of the lines start inside the line above, or nearly every line's x already holds the left margin so that lines pass the
    // body's right edge, being measured from the paper. Hancom uses nothing of such a layout and breaks every line again.
    private static boolean foreignLayout(Section section) {
        PageDef pd = section.pageDef;
        double bodyH = pd.paperHeight() - pd.marginTop - pd.marginHeader - pd.marginBottom - pd.marginFooter;
        int bodyW = pd.paperWidth() - pd.marginLeft - pd.marginRight - pd.marginGutter;
        if (bodyH <= 0) return false; // 크기가 없는 종이 / a paper without a size
        int beyond = 0;
        int lines = 0;
        int fromPaper = 0;
        boolean past = false;
        int covered = 0; // lines starting inside the line above
        int total = 0;
        LineSeg above = null;
        double last = -1;
        for (Paragraph p : section.paragraphs) {
            boolean object = false;
            for (Control c : p.controls) {
                object = object || Document.isObjectKind(c.kind());
            }
            for (LineSeg seg : p.lineSegs) {
                // [한글] 개체 없는 줄 하나가 본문의 반보다 높을 수는 없다. No line without an object is half a body high.
                if (!object && seg.lineHeight > bodyH * 0.5) return true;
                total++;
                if (above != null && seg.vertPos > above.vertPos && seg.columnStart == above.columnStart
                        && seg.vertPos + 500 < above.vertPos + above.lineHeight + Math.min(0, above.lineSpacing)) {
                    covered++;
                }
                above = seg;
                beyond = seg.vertPos > bodyH && seg.vertPos > last ? beyond + 1 : 0;
                last = seg.vertPos;
                if (beyond >= 3 && seg.vertPos > bodyH * 1.5) return true;
                if (seg.segmentWidth <= 0) continue;
                lines++;
                if (pd.marginLeft > 0 && seg.columnStart >= pd.marginLeft) {
                    fromPaper++;
                }
                past = past || seg.columnStart + seg.segmentWidth > bodyW + 100;
            }
        }
        if (covered * 3 >= total && covered > 0) return true;
        return past && lines >= 20 && fromPaper * 10 > lines * 9;
    }

    // [한글] 글자처럼 놓인 표의 칸 속에 '쪽 영역 안으로 제한'하지 않은 어울림·위아래 개체가 있는지. 그런 개체는 칸을 벗어나 본문 줄을
    // 밀어낸다 (ta-pic-001-r 의 한컴 2024 PDF: 첫 줄이 그 그림 아래에 온다).
    // Whether an inline table holds an object that is not restricted to the page body: it leaves its cell and pushes the
    // body lines down.
    private static boolean holdsLooseFloat(Control table) {
        if (table.kind() != ControlKind.TABLE) return false;
        for (ArrayList<Paragraph> list : table.lists) {
            for (Paragraph p : list) {
                for (Control c : p.controls) {
                    ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                    if (pl != null && !pl.treatAsChar() && pl.textWrap() < 2 && !pl.flowWithText()) return true;
                }
            }
        }
        return false;
    }

    // [한글] 줄에 글자처럼 놓인 개체가 있는지. Whether a line holds an object set as a character.
    private static boolean holdsInlineObject(Paragraph para, int from, int to) {
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        LineLayout.inlineControls(para, objects, fields);
        int index = 0;
        for (int k = 0; k < to && k < para.text.length(); k++) {
            char ch = para.text.charAt(k);
            if (ch == Document.OBJECT_CHAR) {
                ObjectPlacement pl = index < objects.size() ? LineLayout.placementOf(objects.get(index)) : null;
                index++;
                if (k >= from && pl != null && pl.treatAsChar()) return true;
            }
        }
        return false;
    }

    private static void rebreakAll(RenderContext ctx, ArrayList<Paragraph> paras) {
        for (Paragraph p : paras) {
            ctx.rebreakLines(p);
            for (Control c : p.controls) {
                for (ArrayList<Paragraph> list : c.lists) {
                    rebreakAll(ctx, list);
                }
            }
        }
    }

    public ArrayList<PageLayout> paginate() {
        Document doc = ctx.document();
        int[] waiting = {-1, -1}; // footnotes, endnotes
        for (Section sec : doc.sections) {
            findNoteRestarts(sec.paragraphs, waiting, 0);
            neverPaged = neverPaged || foreignLayout(sec);
        }
        if (neverPaged) {
            for (Section sec : doc.sections) {
                rebreakAll(ctx, sec.paragraphs);
            }
        }
        for (int s = 0; s < doc.sections.size(); s++) {
            startSection(s, doc.sections.get(s));
            if (s + 1 == doc.sections.size() && !doc.sections.get(s).paragraphs.isEmpty()) {
                lastPara = Lists.back(doc.sections.get(s).paragraphs);
            }
            // [한글] 세로쓰기 구역의 문단은 한중일 글자를 정사각 칸으로 재어 줄을 나눈다 (그릴 때와 같은 폭).
            ctx.verticalText = sectionDef != null && sectionDef.textDirection != 0;
            ArrayList<Paragraph> sectionList = doc.sections.get(s).paragraphs;
            for (int pi = 0; pi < sectionList.size(); pi++) {
                Paragraph para = sectionList.get(pi);
                paraIndex = pi;
                nextPara = pi + 1 < sectionList.size() ? sectionList.get(pi + 1) : null;
                placeParagraph(para);
                if (pages.size() > MAX_PAGES) break;
            }
            // Endnotes go at the end of their section or, by default, of the document.
            if (doc.sections.get(s).endnoteShape.placement == 1 || s + 1 == doc.sections.size()) {
                placeEndnotes(doc.sections.get(s).endnoteShape);
            }
            // [한글] 다단 구역이면 남은 단부터 채운다 (n029 325쪽).
            // In a section of several columns the rest fills the remaining columns of this page first.
            while (!pages.isEmpty() && !parallel && !pending.isEmpty() && pending.get(0).columnOffset >= 0
                    && column + 1 < columnCount) {
                nextColumn();
            }
            // [한글] 구역 끝에서 아직 다 놓지 못한 표 조각은 이 구역의 쪽 모양으로 마저 놓는다.
            // 다음 구역(가로 쪽 등 쪽 크기가 다를 수 있다)의 쪽으로 넘기면 쪽 높이가 달라져 쪽수가 바뀐다.
            // A table still continuing at the end of a section goes on on pages of that section, not on
            // pages of the next one (whose paper may differ).
            if (s + 1 < doc.sections.size() && !pages.isEmpty()) {
                while (!pending.isEmpty() && pages.size() <= MAX_PAGES) {
                    finishPage();
                    addPage();
                }
            }
            ctx.verticalText = false;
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
        balanced = false;
        while (!pending.isEmpty() || !carriedNotes.isEmpty() || !pendingObjects.isEmpty()) {
            addPage();
            finishPage();
        }
        if (!pages.isEmpty()) {
            applyLastMaster(Lists.back(pages));
        }
        centerGridLines();
        // [한글] 그리는 위치만 옮길 표 (placePending 참고). 그 쪽의 같은 표 블록을 찾아 옮긴다.
        for (DrawShift d : drawShifts) {
            if (d.page >= pages.size()) continue;
            for (PageLayout.Block b : pages.get(d.page).blocks) {
                if (b.control == d.control && b.sliceTop <= 0) {
                    b.y += d.dy;
                    break;
                }
            }
        }
        return pages;
    }

    /**
     * [한글] 줄 격자 칸 안에서 줄을 가운데로 내리는 거리 (HWPUNIT).
     * "편집 용지의 줄 격자 사용" 문단의 줄은 (줄 높이 + 줄 간격) 을 격자 간격의 배수로 올린 칸을 차지한다.
     * 저장된 줄 위치(vertPos)는 이미 칸 단위로 늘어서 있고, 한컴 2024 는 줄 내용(글자와 글자처럼 놓인 표)을
     * 칸의 가운데에 그린다. 예) 격자 1600, 줄 높이 1100 + 간격 880 = 1980 -> 칸 3200, (3200-1980)/2 = 610 아래.
     * Distance a line moves down to sit centred in its grid cell (Hangul 2024).
     */
    public static double gridLineOffset(LineSeg seg, int grid) {
        if (grid <= 0) return 0;
        int pitch = seg.lineHeight + Math.max(0, seg.lineSpacing);
        if (pitch <= 0) return 0;
        int cells = (pitch + grid - 1) / grid;
        return ((double) cells * grid - pitch) / 2.0;
    }

    /**
     * [한글] 쪽 나누기가 끝난 뒤 줄 격자 문단의 줄과 그 줄에 글자처럼 놓인 개체를 칸 가운데로 옮긴다.
     * 쪽 나누기 판단(줄이 쪽에 들어가는지)은 저장된 칸 위치로 이미 끝났으므로 쪽 수는 바뀌지 않는다.
     * After pagination, lines of grid-snapped paragraphs (and objects set like characters in them)
     * move to the middle of their grid cells; page breaks were decided already, so page counts stay.
     */
    private void centerGridLines() {
        Document doc = ctx.document();
        for (PageLayout page : pages) {
            if (page.sectionIndex < 0 || page.sectionIndex >= doc.sections.size()) continue;
            Section sec = doc.sections.get(page.sectionIndex);
            int grid = sec.sectionDef != null ? sec.sectionDef.lineGrid : 0;
            if (grid <= 0 || page.vertical) continue;
            for (PageLayout.Line line : page.lines) {
                if (line.para == null || line.noteNumber > 0) continue;
                if (!ctx.paraShape(line.para.paraShapeId).snapToGrid()) continue;
                ArrayList<LineSeg> segs = ctx.lineSegs(line.para, line.width);
                if (line.seg < 0 || line.seg >= segs.size()) continue;
                LineSeg seg = segs.get(line.seg);
                double off = gridLineOffset(seg, grid);
                if (off <= 0) continue;
                // 이 줄 안에 글자처럼 놓인 개체(줄 상자 안에서 시작하는 개체)도 같이 내린다.
                // Objects set like characters on this line (starting inside the line box) move with it.
                for (PageLayout.Block b : page.blocks) {
                    if (b.control == null || b.sliceTop > 0) continue;
                    boolean own = false;
                    for (Control c : line.para.controls) {
                        if (c == b.control) own = true;
                    }
                    ObjectPlacement pl = LineLayout.placementOf(b.control);
                    if (!own || pl == null || !pl.treatAsChar()) continue;
                    if (b.y >= line.y - 1 && b.y < line.y + seg.lineHeight) b.y += off;
                }
                line.y += off;
            }
        }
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

    /**
     * [한글] 줄을 차례로 이어 놓는 구역에서도, 글이 있는 문단이 저장된 배치에서 앞 문단 아래에 자리가 없어 새 쪽 맨 위(위치 0)로
     * 넘어간 것이면 한컴처럼 새 쪽에서 시작한다 (한 단 구역만). 줄 위치가 아예 계산되지 않은 구역은 앞 문단 위치도 0 이라 해당하지
     * 않는다.
     * In a flowed section too, a text paragraph the stored layout moved to the top of a page because it did
     * not fit below the previous one starts a page (one column only).
     */
    private boolean storedPageStart(Paragraph para) {
        if (!flowRestarts || columnCount != 1 || parallel || sectionParas == null || sectionParas.isEmpty()) return false;
        if (paraIndex <= 0 || paraIndex >= sectionParas.size() || sectionParas.get(paraIndex) != para) return false;
        Paragraph before = sectionParas.get(paraIndex - 1);
        if (para.lineSegs.isEmpty() || before.lineSegs.isEmpty() || !para.controls.isEmpty()) return false;
        // 너비가 바뀌어 버린 줄의 쪽 나눔은 낡은 것이다 (dropNarrowLines). / Lines dropped for their width paged differently.
        if (ctx.storedLinesDiscarded(before)) return false;
        boolean any = false;
        for (int k = 0; k < para.text.length(); k++) {
            char c = para.text.charAt(k);
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') any = true;
        }
        if (!any) return false;
        LineSeg first = para.lineSegs.get(0);
        LineSeg last = Lists.back(before.lineSegs);
        if (first.vertPos != 0 || last.vertPos <= 0) return false;
        double end = last.vertPos + last.lineHeight + Math.max(0, last.lineSpacing);
        return last.vertPos < Lists.back(pages).bodyHeight && end + first.lineHeight > Lists.back(pages).bodyHeight;
    }

    /**
     * [한글] 단을 나누지 않은 구역에서 다른 문단은 지금 본문 너비로 저장돼 있는데 줄이 모두 그보다 훨씬 좁게 저장된 문단: 여백을 바꾸기 전의
     * 줄 정보가 남은 것이다. 한컴은 이런 문단의 줄을 지금 너비로 다시 나눈다 (한컴 2020 PDF: issue10032, 해양경찰 영문표기 규칙).
     * 옆에 글이 흐르는 개체가 있는 구역은 좁은 줄이 정상일 수 있어 보지 않는다.
     *
     * Paragraphs of a one-column section whose lines were all stored far narrower than the body the others fit: lines
     * left from before the margins changed. Hancom breaks them again at the present width. Sections with an object that
     * text runs beside are left alone.
     */
    private boolean dropNarrowLines(Section section) {
        final PageDef pd = section.pageDef;
        final double bodyW = pd.paperWidth() - pd.marginLeft - pd.marginRight - (pd.binding() == 2 ? 0 : pd.marginGutter);
        ArrayList<Paragraph> narrow = new ArrayList<>();
        int fitting = 0;
        for (Paragraph p : section.paragraphs) {
            for (Control c : p.controls) {
                GenericControl g = c.kind() == ControlKind.COLUMN_DEF && c instanceof GenericControl ? (GenericControl) c : null;
                if (g != null && g.columnCount > 1) return false;
                ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                if (pl != null && !pl.treatAsChar() && pl.textWrap() == 0) return false;
            }
            if (p.text.length() < 2 || p.lineSegs.isEmpty()) continue;
            final ParaShape ps = ctx.paraShape(p.paraShapeId);
            final double width = bodyW - Math.max(0, ps.leftMargin) - ps.rightMargin;
            int widest = 0;
            for (LineSeg seg : p.lineSegs) widest = Math.max(widest, seg.segmentWidth);
            if (widest <= 0) continue;
            if (Math.abs(widest - width) < 400) {
                fitting++;
            } else if (widest < width * 0.95 && p.controls.isEmpty()) {
                narrow.add(p);
            }
        }
        if (fitting == 0 || narrow.isEmpty()) return false;
        for (Paragraph p : narrow) ctx.discardStoredLines(p);
        return true;
    }

    private void startSection(int index, Section section) {
        sectionParas = section.paragraphs;
        sectionIndex = index;
        pageDef = section.pageDef.copy();
        hideFirstEmptyLine = section.hideFirstEmptyLine;
        overflowTop = false;
        closeColumnRegion(); // 앞 구역의 단 구분선
        columnLineType = 0;
        columnCount = 1;
        columnGap = 0;
        columnWidths.clear();
        columnGaps.clear();
        flushParked();
        parallel = false;
        balanced = false;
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
            // [한글] 다단 나누기로 새 단 구역을 여는 문단과 배분 다단에서 다음 단으로 넘어가는 문단은 원래 0에서 다시 시작하므로 세지 않는다.
            // Text opening a region with a column-region break, or going on in the next of balanced columns, restarts at 0 by itself.
            boolean inBalanced = false;
            for (Paragraph p : section.paragraphs) {
                final boolean region = (p.breakType & 2) != 0;
                for (Control c : p.controls) {
                    if (c.kind() != ControlKind.COLUMN_DEF) continue;
                    GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
                    inBalanced = g != null && g.columnType == 1 && g.columnCount > 1;
                }
                if (p.lineSegs.isEmpty()) continue;
                if (region || inBalanced) {
                    prev = p;
                    continue;
                }
                if (prev != null && p.lineSegs.get(0).vertPos == 0 && prev.lineSegs.get(0).vertPos == 0
                        && (p.breakType & 13) == 0) {
                    LineSeg l = Lists.back(prev.lineSegs);
                    if (l.vertPos + l.lineHeight < bodyH * 0.3) {
                        restarts++;
                    }
                }
                prev = p;
            }
            // [한글] 쪽 아래로 여러 줄이 이어지는 저장 위치는 쪽을 나눈 적이 없는 배치이므로 쓰지 않는다 (hwpx-02의 한컴 2024 PDF).
            // Positions that run on past the page were never paginated, so they are not used.
            flowAll = restarts >= 3 || neverPaged || dropNarrowLines(section);
            flowRestarts = flowAll;
            // [한글] 구역의 첫 줄은 언제나 쪽 맨 위에 온다. 저장된 첫 줄이 그보다 한참 아래인데 밀어낸 개체가 없으면 다른 문서에서
            // 잘라 온 낡은 배치이므로 여기서 다시 배치한다 (issue5872의 한컴 2024 PDF).
            // The first line of a section stands at the top. Stored well below it with no object to push it down, the
            // layout was cut out of another document and is laid out here.
            if (!flowAll && !section.paragraphs.isEmpty() && !section.paragraphs.get(0).lineSegs.isEmpty()) {
                Paragraph p = section.paragraphs.get(0);
                boolean floating = false;
                for (int i = 0; i < section.paragraphs.size() && i < 20; i++) {
                    for (Control c : section.paragraphs.get(i).controls) {
                        ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                        floating = floating || (pl != null && !pl.treatAsChar() && (i == 0 || pl.vertRelTo() < 2))
                                || (i == 0 && holdsLooseFloat(c));
                    }
                }
                if (!floating && p.lineSegs.get(0).vertPos > ctx.paraShape(p.paraShapeId).spacingBefore + 3000) {
                    flowAll = true;
                }
            }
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
            boolean inside = true;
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
                    // [한글] 앞의 저장된 줄이 모두 본문 안에 있으면 앞 자리는 믿을 수 있으므로 여기서부터만 이어 배치한다.
                    // When every stored line before it lies inside the body, those positions hold: only the rest is flowed.
                    if (inside || RenderContext.tallInlineObject(p)) {
                        flowFrom = p;
                    } else {
                        flowAll = true;
                    }
                }
                for (LineSeg seg : p.lineSegs) {
                    inside = inside && seg.vertPos + seg.textHeight <= bodyH + 1;
                }
            }
        }
        if (pages.isEmpty()) {
            addPage();
        } else {
            newPage();
            // [한글] 앞 구역의 마지막 쪽에 그 구역의 '마지막 쪽' 바탕쪽을 쓴다.
            applyLastMaster(pages.get(pages.size() - 2));
        }
        // [한글] 바탕쪽은 앞 구역의 마지막 쪽을 마무리한 뒤에 바꾼다. 먼저 바꾸면 앞 구역 마지막 쪽에 새
        // 구역의 바탕쪽이 찍힌다.
        // Master pages change only after the last page of the previous section is finished.
        // [한글] 새 쪽에는 앞 구역의 '첫 쪽에만' 감춤이 붙어 있다. 구역의 첫 쪽이므로 지운다.
        // The new page carries the previous section's first-page-only hiding; this is a first page.
        if (sectionDef != null) Lists.back(pages).hideFlags &= ~sectionDef.firstPageOnly;
        if (section.sectionDef != null) {
            SectionDefControl def = section.sectionDef;
            for (int i = 0; i < def.lists.size() && i < def.masterPageTypes.size(); i++) {
                int type = def.masterPageTypes.get(i);
                if (type >= 0 && type < 3) {
                    masterPages[type] = def.lists.get(i);
                }
            }
            sectionDef = def;
        }
        // [한글] 구역의 첫 쪽은 구역 정의를 읽기 전에 열리므로, 글자 방향을 여기서 맞춘다.
        {
            boolean vertical = sectionDef != null && sectionDef.textDirection != 0;
            PageLayout first = Lists.back(pages);
            if (first.vertical != vertical) setBody(first, pageDef, vertical);
        }
        sectionFirstPage = pages.size() - 1;
        if (section.sectionDef != null) {
            Lists.back(pages).hideFlags |= section.sectionDef.firstPageHide;
        }
    }

    // [한글] 구역의 마지막 쪽 바탕쪽(종류 3)이 있으면 그 쪽에 쓴다. '겹치게 하기'면 원래 바탕쪽 위에 겹쳐
    // 그리고, 아니면 원래 바탕쪽 대신 쓴다.
    // The section's last-page master page, over or instead of the page's usual one.
    private void applyLastMaster(PageLayout page) {
        if (sectionDef == null) return;
        SectionDefControl def = sectionDef;
        for (int i = 0; i < def.lists.size() && i < def.masterPageTypes.size(); i++) {
            if (def.masterPageTypes.get(i) != 3) continue;
            boolean over = i < def.masterPageDuplicate.size() && def.masterPageDuplicate.get(i) != 0;
            if (over) {
                page.masterPageOver = def.lists.get(i);
            } else {
                page.masterPage = def.lists.get(i);
            }
        }
    }

    // [한글] 이 쪽의 지금 단 구역에 단 구분선을 넣는다. 선은 단 사이 간격의 가운데에, 구역 위에서
    // 구역 안 가장 아래 줄(또는 표)의 아래 끝까지 긋는다 (한컴 2024 시험지 문서로 확인).
    private void closeColumnRegion() {
        if (pages.isEmpty() || columnRegionDone) return;
        columnRegionDone = true;
        if (columnCount < 2 || columnLineType <= 0) return;
        PageLayout pg = Lists.back(pages);
        double top = pg.bodyY + regionTop;
        // [한글] 구역 맨 위에 여러 단에 걸쳐 놓인 위아래 배치 개체(시험지 제목 상자)가 있으면 선은 그 아래에서 시작한다.
        // Below a top-and-bottom object lying across the columns at the top of the region.
        for (PageLayout.Block b : pg.blocks) {
            ObjectPlacement pl = b.control != null ? LineLayout.placementOf(b.control) : null;
            if (pl == null || pl.treatAsChar() || pl.textWrap() != 1 || pl.width <= columnWidth() * 1.2) continue;
            if (b.sliceBottom >= 0 || Math.abs(b.y - pl.outerMargin[2] - top) > 100) continue;
            top = b.y + blockHeight(b.control, pl) + pl.outerMargin[3];
        }
        double bottom = top;
        for (PageLayout.Line l : pg.lines) {
            if (l.para == null || l.noteNumber > 0 || l.y < top - 0.5) continue;
            ArrayList<LineSeg> segs = ctx.lineSegs(l.para, l.width);
            if (l.seg < 0 || l.seg >= segs.size()) continue;
            bottom = Math.max(bottom, l.y + segs.get(l.seg).lineHeight);
        }
        for (PageLayout.Block b : pg.blocks) {
            if (b.control == null || b.control.kind() != ControlKind.TABLE || b.y < top - 0.5) continue;
            TableControl table = (TableControl) b.control;
            double h = b.sliceBottom >= 0 ? b.sliceBottom - b.sliceTop + b.headerHeight
                    : TableRenderer.geometry(ctx, table).rowY.back();
            bottom = Math.max(bottom, b.y + h);
        }
        if (bottom <= top + 1) return;
        int saved = column;
        for (int k = 0; k + 1 < columnCount; k++) {
            column = k;
            double right = columnX() + columnWidth();
            column = k + 1;
            double next = columnX();
            PageLayout.Rule rule = new PageLayout.Rule();
            rule.vertical = true;
            rule.x = (right + next) / 2;
            rule.y = top;
            rule.length = bottom - top;
            rule.lineType = columnLineType;
            rule.lineWidth = columnLineWidth;
            rule.color = columnLineColor;
            pg.rules.add(rule);
        }
        column = saved;
    }

    /**
     * [한글] 쪽의 본문 영역. 세로쓰기 구역은 한컴 2024처럼 여백이 돌아간다: 위·아래 여백이 오른쪽·왼쪽 끝을,
     * 왼쪽(+제본)·오른쪽 여백에 머리말·꼬리말을 더한 값이 위·아래 끝을 정한다 (공개 표본 PDF에서 잰 값).
     * 줄(세로 단)의 길이는 본문 높이이므로 폭과 높이를 바꿔 둔다 (그릴 때 되돌린다).
     */
    static void setBody(PageLayout page, PageDef pd, boolean vertical) {
        page.vertical = vertical;
        if (!vertical) {
            // [한글] 맞쪽 편집의 짝수 쪽은 왼쪽(+제본)과 오른쪽 여백이 바뀐다 (온새미로의 한컴 2020 PDF).
            // Facing pages: an even page swaps its left (and binding) margin with its right one.
            boolean mirrored = pd.binding() == 1 && page.pageNumber % 2 == 0;
            page.bodyX = mirrored ? pd.marginRight : pd.marginLeft + pd.marginGutter;
            page.bodyY = pd.marginTop + pd.marginHeader;
            page.bodyWidth = Math.max(1, pd.paperWidth() - pd.marginLeft - pd.marginRight - pd.marginGutter);
            page.bodyHeight = Math.max(1, pd.paperHeight() - pd.marginTop - pd.marginHeader - pd.marginBottom
                    - pd.marginFooter);
            return;
        }
        page.bodyX = pd.marginBottom;
        page.bodyY = pd.marginLeft + pd.marginGutter + pd.marginHeader;
        page.bodyHeight = Math.max(1, pd.paperWidth() - pd.marginTop - pd.marginBottom);
        page.bodyWidth = Math.max(1, pd.paperHeight() - pd.marginLeft - pd.marginGutter - pd.marginRight
                - pd.marginHeader - pd.marginFooter);
    }

    private void addPage() {
        columnRegionDone = false;
        PageLayout page = new PageLayout();
        page.sectionIndex = sectionIndex;
        page.pageNumber = nextPageNumber++;
        page.pageDef = pageDef.copy();
        ArrayList<Section> sections = ctx.document().sections;
        if (sectionIndex >= 0 && sectionIndex < sections.size()) {
            page.noteShape = sections.get(sectionIndex).footnoteShape.copy();
        }
        // [한글] 구역의 첫 쪽에만 그리는 테두리·배경은 다음 쪽부터 감춘다 (구역 첫 쪽은 startSection 이 되돌린다).
        // Border or background shown on the section's first page only.
        if (sectionDef != null) page.hideFlags |= sectionDef.firstPageOnly;
        setBody(page, pageDef, sectionDef != null && sectionDef.textDirection != 0);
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
        // [한글] 이어지는 각주가 쪽을 다 채우고도 남으면 본문은 그다음 쪽부터 온다.
        // A carried note that fills the whole page leaves the body text to the page after.
        if (!carriedNotes.isEmpty() && pages.size() < MAX_PAGES) {
            finishPage();
            addPage();
            return;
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
            double top = (used > 0 ? used + pl.outerMargin[2] : 0) + o.captionTop;
            if (o.y >= 0) {
                top = Math.max(top, o.y - pg.bodyY);
            }
            PageLayout.Block b = new PageLayout.Block();
            b.control = o.control;
            b.x = o.x;
            b.y = pg.bodyY + top;
            b.zOrder = o.zOrder;
            b.layer = pl.textWrap() == 2 ? 2 : pl.textWrap() == 3 ? 3 : 0;
            pg.blocks.add(b.copy());
            columnHasContent = true;
            if (b.layer != 0 && o.y < 0) continue; // 글 앞·뒤 개체는 글을 밀지 않는다. Takes no room.
            prevBottom = top + blockHeight(o.control, pl);
            prevTop = 0;
            used = prevBottom + pl.outerMargin[3];
        }
    }

    private boolean textStoredBelow(TableControl table, double top, double bodyHeight) {
        // The paragraph that owns the table stores its last line just below top (where the other
        // table's last part ends here): the stored layout kept its text on this page and the table
        // went on. The next paragraph is stored on this page too.
        // [한글] 표를 품은 문단의 마지막 줄이 이 쪽의 앞 표 조각 바로 아래(top 근처)에 저장되어 있고,
        // 다음 문단도 이 쪽 안에 저장되어 있으면, 저장된 배치는 이 쪽에 글을 두고 표를 다음 쪽으로 보냈다.
        if (sectionParas == null) return false;
        ArrayList<Paragraph> ps = sectionParas;
        for (int i = 0; i + 1 < ps.size(); i++) {
            boolean own = false;
            for (Control c : ps.get(i).controls) {
                own = own || c == table;
            }
            if (!own) continue;
            Paragraph next = ps.get(i + 1);
            if (ps.get(i).lineSegs.isEmpty() || next.lineSegs.isEmpty() || ctx.synthesized(ps.get(i))
                    || ctx.synthesized(next)) {
                return false;
            }
            double ownTop = Lists.back(ps.get(i).lineSegs).vertPos;
            LineSeg seg = next.lineSegs.get(0);
            return ownTop >= top - 1000 && ownTop <= top + 3000 && seg.vertPos + BACKWARD_TOLERANCE >= ownTop
                    && seg.vertPos + seg.lineHeight <= bodyHeight;
        }
        return false;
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
        // [한글] 다단 구역이 쪽 중간에서 시작했으면 둘째 단부터는 구역 위쪽(regionTop)에서 시작한다.
        // used 는 이 단에서 쓴 높이, fresh 는 이 단에 아직 아무 표도 놓지 않았음을 뜻한다.
        // Columns after the first of a region that starts part way down begin at its top.
        double[] used = {column > 0 ? regionTop : 0};
        boolean fresh = true;
        // [한글] 바로 앞에 통째로 놓은 표. 가로로 겹치지 않는 다음 표는 그 아래가 아니라 옆에 놓는다.
        // The table just placed whole: the next one goes beside it, not below, when they do not meet sideways.
        TableControl beside = null;
        double besideX = 0;
        double besideTop = 0;
        while (!pending.isEmpty()) {
            Pending p = pending.get(0).copy();
            if (columnOnly && p.columnOffset < 0) break;
            PageLayout pg = Lists.back(pages);
            // [한글] 앞 쪽에 들어가지 않아 이 쪽에서 시작하는 긴 표도 칸마다 쪽을 나눌 수 있다 (planCells, m045 397쪽).
            // A long table starting on this page because it did not fit before may be split cell by cell as well.
            if (fresh && used[0] <= 0 && p.sliceTop <= 0 && pending.size() == 1 && TableRenderer.geometry(ctx,
                    p.table).rowY.back() > pg.bodyHeight + 1) {
                pending.clear();
                planCells(p.table, pg, pg.bodyY);
                pending.add(p.copy());
            }
            TableGeometry g = TableRenderer.geometry(ctx, p.table);
            // [한글] 글 앞이나 글 뒤에 놓인 표의 이어지는 조각은 글 자리를 차지하지 않는다: 새 쪽의 글은 그 조각과 겹쳐 쪽 맨 위에서
            // 시작한다 (sample1-repro의 한컴 2020 PDF).
            // A continued part of a table in front of or behind the text takes no room from the text of its page.
            boolean overText = p.table.placement.textWrap() >= 2 && !parallel && columnCount == 1;
            boolean hadContent = columnHasContent;
            boolean hadSlice = afterSlice;
            double hadBottom = prevBottom;
            double hadTop = prevTop;
            double hadUsed = used[0];
            TextAsBeforeFn textAsBefore = () -> {
                if (!overText) return;
                columnHasContent = hadContent;
                afterSlice = hadSlice;
                prevBottom = hadBottom;
                prevTop = hadTop;
                used[0] = hadUsed;
            };
            double gap = 0;
            double lowest = used[0];
            if (beside != null && !p.ownPage && p.sliceTop <= 0 && p.columnOffset < 0
                    && (p.x >= besideX + beside.placement.width || p.x + p.table.placement.width <= besideX)
                    && besideTop + g.rowY.back() <= pg.bodyHeight) {
                used[0] = besideTop;
                fresh = besideTop <= 0;
            }
            double startUsed = used[0];
            boolean whole = p.sliceTop <= 0;
            TableControl placed = p.table;
            double placedX = p.x;
            if (!fresh) {
                gap = p.table.placement.outerMargin[2];
                if (p.ownPage && used[0] + gap + g.rowY.back() > pg.bodyHeight) break;
                if (used[0] + gap + 1000 > pg.bodyHeight) break;
            } else if (p.sliceTop > 0) {
                // [한글] 새 쪽에서 이어지는 표 조각은 제목 행이 있든 없든 본문 위에서 표의 위 바깥 여백만큼 내려 놓는다
                // (한컴 2024 PDF 70여 개 문서의 이어지는 조각에서 잼).
                // A continued part starts the table's top outer margin below the body top.
                gap = Math.max(0, p.table.placement.outerMargin[2]);
            }
            // [한글] 칸마다 쪽을 나눈 표는 정해 둔 조각을 차례로 놓는다 (CellPager).
            // A table split cell by cell places its planned parts in turn.
            final double plannedEnd = CellPager.partEnd(ctx, p.table, p.sliceTop);
            if (plannedEnd > 0) {
                PageLayout.Block b = new PageLayout.Block();
                b.control = p.table;
                b.x = p.x;
                b.y = pg.bodyY + used[0] + gap;
                b.headerHeight = TableRenderer.headerHeight(ctx, p.table);
                b.sliceTop = p.sliceTop;
                b.sliceBottom = plannedEnd;
                b.zOrder = p.zOrder;
                pg.blocks.add(b);
                pending.remove(0);
                columnHasContent = true;
                afterSlice = plannedEnd >= g.rowY.back() - 1;
                prevBottom = used[0] + gap + b.headerHeight + plannedEnd - p.sliceTop;
                prevTop = 0;
                if (!afterSlice) {
                    p.sliceTop = plannedEnd;
                    pending.add(0, p.copy());
                    textAsBefore.call();
                    break;
                }
                used[0] = prevBottom + p.table.placement.outerMargin[3];
                fresh = false;
                textAsBefore.call();
                continue;
            }
            // Title rows repeat above the continued rows when the table asks and they leave room.
            double header = TableRenderer.headerHeight(ctx, p.table);
            if (header > pg.bodyHeight / 2 || p.sliceTop < header) {
                header = 0;
            }
            // [한글] 칸 속 표의 제목 행이 이 조각 맨 위에 반복되면(TableRenderer.nestedHeader) 그만큼 자리가 준다.
            double nested = TableRenderer.nestedHeader(ctx, p.table, p.sliceTop).height;
            header += nested;
            // Footnotes carried over from the previous page keep their place at the bottom.
            // [한글] 남은 행이 위 바깥 여백 때문에만 쪽을 넘으면 그 여백을 들어가는 만큼으로 줄인다. 여백 몇 pt 때문에 마지막 행만
            // 다음 쪽으로 넘기지 않는다. 남은 것이 없는 조각은 여백도 두지 않는다.
            // When only the outer margin above keeps the rest of the table off this page, the margin gives way.
            if (fresh && p.sliceTop > 0 && gap > 0) {
                double rest = g.rowY.back() - p.sliceTop;
                double free = pg.bodyHeight - used[0] - header - notesHeight - rest;
                if (rest <= 1) {
                    gap = 0;
                } else if (free >= -1 && free < gap) {
                    gap = Math.max(0.0, free);
                }
            }
            // [한글] 아래 캡션이 있는 표는 나뉜 조각마다 캡션 자리를 비운다 (TableRenderer.captionRoom).
            // Every part of a table with a caption below leaves room for that caption.
            double captionRoom = TableRenderer.captionRoom(ctx, p.table);
            double partEdge = TableRenderer.partGap(p.table) + captionRoom;
            double space = pg.bodyHeight - used[0] - gap - header - notesHeight - captionRoom;
            // [한글] 남은 줄은 이 쪽에 다 들어가는데 행의 남은 저장 높이가 쪽 끝을 넘으면, 표는 쪽 끝에서 끝난다 (빈 조각만 있는
            // 쪽을 만들지 않는다).
            // The remaining lines fit but the rest of the row's stored height does not: the table ends at the page end.
            if (p.sliceTop > 0 && p.used < 1e17
                    && TableRenderer.tailBottom(ctx, p.table, p.sliceTop, p.carry, p.used) > p.sliceTop + space) {
                final double lines = TableRenderer.tailBottom(ctx, p.table, p.sliceTop, p.carry);
                final double room = p.sliceTop + space - partEdge - Math.max(0, p.table.placement.outerMargin[3]);
                if (lines < g.rowY.back() - 1 && lines <= p.sliceTop + space) p.used = g.rowY.back() - Math.max(lines, room);
            }
            double end = TableRenderer.cut(ctx, p.table, p.sliceTop, space, pg.bodyHeight);
            if (p.sliceTop > 0 && end < g.rowY.back() - 1 && p.used > 0 && p.used < 1e17
                    && TableRenderer.tailBottom(ctx, p.table, p.sliceTop, p.carry, p.used) <= p.sliceTop + space) {
                end = g.rowY.back();
            }
            // [한글] 이 쪽에서 자른 위치가 마지막 행의 남은 줄보다 아래이고 남은 것이 얇은 빈 띠뿐이면
            // 표는 여기서 끝난다. 저장된 행 높이의 빈 자리 때문에 빈 조각만 있는 쪽을 하나 더 만들지 않는다.
            if (end < g.rowY.back() - 1 && p.sliceTop > 0 && g.rowY.back() - end < pg.bodyHeight / 10
                    && TableRenderer.tailBottom(ctx, p.table, p.sliceTop, p.carry) <= end + 1) {
                end = g.rowY.back();
            }
            // 한컴은 이어지는 쪽에서 행 경계로 자를 때 표 아래 바깥 여백까지 남긴다 (마지막 조각이 아닐 때).
            // 행 안을 자르는 경우는 그대로 둔다.
            // [한글] 행 경계에서만 나누는 표(pageBreak 1)는 한컴 2024가 이어지는 쪽에서 표 위·아래 바깥 여백을
            // 모두 남기고, 거기에 1pt(100 HU)를 더 남긴다. 자체 제작 시험 문서(바깥 여백 0/141/1000, 제목 행
            // 2000/5000, 반복 켬/끔, 아래 여백 2834/5000)를 한컴 2024로 출력해 쪽마다 들어간 행 높이 합으로
            // 역산한 값이다: 남는 자리 = 위 여백 + 아래 여백 + (83~112 HU), 칸 안 여백·테두리 굵기·세로
            // 오프셋·문단 글자 크기와는 무관.
            // Tables that split only at row boundaries leave both outer margins plus 1 pt free on a
            // continuation page (measured from Hancom 2024 output of purpose-made probe documents).
            // [한글] 칸 단위로 나누는 표(pageBreak 2)도 행 경계에서 자를 때는 위·아래 바깥 여백을 남긴다. 제목 행을
            // 반복해 조각을 위 바깥 여백만큼 내려 놓았으면(위의 gap) 그 여백은 이미 뺐으므로 아래 여백만 남긴다.
            double margin = Math.max(0, p.table.placement.outerMargin[3]);
            if (p.table.pageBreak == 1) {
                margin += ROW_SPLIT_RESERVE;
            }
            if (gap <= 0) {
                margin += Math.max(0, p.table.placement.outerMargin[2]);
            }
            if (margin > 0 && g.rowY.back() - p.sliceTop > space) {
                double reduced = TableRenderer.cut(ctx, p.table, p.sliceTop, space - margin, pg.bodyHeight);
                // [한글] 자른 위치가 행 안이라도 그 행의 남은 부분이 빈 여백뿐이면 행 경계에서 자른 것과 같다.
                double endRow = end;
                if (!Lists.binarySearch(g.rowY, end)) {
                    double next = TableRenderer.nextPartTop(ctx, p.table, end, true);
                    if (next > end && Lists.binarySearch(g.rowY, next)) endRow = next;
                }
                boolean rowEdge = Lists.binarySearch(g.rowY, reduced) && Lists.binarySearch(g.rowY, endRow);
                if (rowEdge && reduced > p.sliceTop + 1) {
                    end = reduced;
                }
            }
            if (!fresh && end <= p.sliceTop + 1) break;
            // [한글] 앞 표의 마지막 조각 뒤에 기다리던 다른 표가 이 쪽에 다 들어가지 않고, 저장된 배치가
            // 그 표를 품은 문단 다음 문단을 이 쪽의 남은 자리(앞 표 조각 아래)에 두었다면, 한컴은 그 표를
            // 다음 쪽 맨 위로 보내고 글은 이 쪽에 이어 흐르게 한다. 이 쪽은 글로 채우고, 표는 다음 쪽에서
            // 시작한다 (newPage 가 이 표만을 위한 쪽을 바로 만들지 않도록 deferredPage_ 에 적어 둔다).
            // A waiting table that does not fit whole below the last part of another table moves to
            // the top of the next page when the stored layout put the paragraph after its own in the
            // room left here; the text flows on this page meanwhile.
            if (!fresh && p.sliceTop <= 0 && end < g.rowY.back() - 1 && textStoredBelow(p.table, used[0],
                    pg.bodyHeight)) {
                deferredPage = pages.size();
                break;
            }
            // [한글] 행 안에서 쪽 끝 바로 위에 끊긴 조각은 늘려 그리는 끝에서 끝낸다 (TableRenderer.pulledPartEnd).
            // 늘리는 끝은 partFill 과 같다: 본문 아래에서 1pt(100)와 표의 아래 바깥 여백만큼 위. 각주가 있는 쪽은 그대로.
            if (pg.notes.isEmpty() && end < g.rowY.back() - 1) {
                double partBottom = pg.bodyY + used[0] + gap + header + end - Math.max(0.0, p.sliceTop);
                double filledEnd = pg.bodyY + pg.bodyHeight - partEdge
                        - Math.max(0, p.table.placement.outerMargin[3]);
                double target = end + filledEnd - partBottom;
                boolean[] lineBelow = {false};
                double pulled = TableRenderer.pulledPartEnd(ctx, p.table, p.sliceTop, end, target, lineBelow);
                // [한글] 이 조각에 그리는 줄이 늘리는 끝 아래까지 내려와서 올리지 못했으면, 한컴 2024는 그 줄을 다음 쪽으로
                // 넘긴다: 늘리는 끝을 한계로 다시 자르고, 그 끝으로 올린다.
                if (lineBelow[0]) {
                    double reduced = TableRenderer.cut(ctx, p.table, p.sliceTop, target - Math.max(0.0, p.sliceTop), pg.bodyHeight);
                    if (reduced > p.sliceTop + 1 && reduced < end) {
                        pulled = TableRenderer.pulledPartEnd(ctx, p.table, p.sliceTop, reduced, target);
                    }
                }
                // [한글] 마지막 줄 아래에 칸 아래 여백을 둘 자리도 없이 빠듯하면, 저장된 줄 위치가 거기서 되돌아갔는지 본다.
                // When the last line leaves no room for the cell's bottom padding, the stored positions decide.
                end = TableRenderer.tightCut(ctx, p.table, p.sliceTop, pulled, target);
            }
            // [한글] 칸이 하나뿐인 표는 마지막 줄 아래에서 끝나고 다음 첫 줄 위에서 이어진다 (TableRenderer.oneCellPart).
            // A one-cell table ends below its last line and goes on above the next one.
            final double[] endHolder = {end};
            final double[] lineTop = {0};
            final double[][] lineCarry = {new double[0]};
            final boolean byLines = TableRenderer.oneCellPart(ctx, p.table, p.sliceTop, endHolder, lineTop, lineCarry);
            end = endHolder[0];
            pending.remove(0);
            tableNotes(p.table, p.sliceTop, end >= g.rowY.back() - 1 ? 1e18 : end, used[0] + gap + end - p.sliceTop
                    + header);
            PageLayout.Block b = new PageLayout.Block();
            b.control = p.table;
            b.x = p.columnOffset >= 0 ? columnX() + p.columnOffset : p.x;
            b.y = pg.bodyY + used[0] + gap;
            b.headerHeight = header;
            b.nestedHeader = nested;
            b.sliceTop = p.sliceTop;
            b.sliceBottom = end;
            b.zOrder = p.zOrder;
            b.carry = p.carry;
            b.used = p.used;
            pg.blocks.add(b.copy());
            // [한글] 이 조각에서 밀려 그려지지 않는 줄은 다음 조각 맨 위에 그린다 (TableRenderer.carriedLines).
            // Lines this part pushes below its end start the next part.
            double[] carry = byLines ? lineCarry[0] : TableRenderer.carriedLines(ctx, p.table, p.sliceTop, end, p.carry);
            // [한글] 다음 조각은 이 조각이 끝난 행에 남은 내용이 없으면 그 행 아래 경계에서 시작한다.
            // The next part skips the empty rest of the row this part ends in.
            // 다음 단으로 이어질 때는 걸친 칸에 그 행 안의 줄이 남았으면 건너뛰지 않는다 (n029 129쪽).
            // In the next column a line of a spanning cell left inside the row keeps the rest.
            final boolean nextColumn = p.columnOffset >= 0 && !parallel && column + 1 < columnCount;
            double nextTop = byLines ? lineTop[0] : TableRenderer.nextPartTop(ctx, p.table, end, nextColumn);
            // [한글] 밀려서 다음 조각으로 넘어가는 줄이 있는 칸이 이 행 안에서 끝나면 남은 행을 건너뛰지 않는다 (C++ 와 같음).
            // The rest of the row is not skipped when a cell ending in it carries a line to the next part.
            if (!byLines && nextTop > end + 0.5) {
                DoubleList ry = TableRenderer.geometry(ctx, p.table).rowY;
                int nr = ry.size() - 1;
                for (int ci = 0; ci < p.table.cells.size() && ci < carry.length; ci++) {
                    if (carry[ci] < 0) continue;
                    TableCell c = p.table.cells.get(ci);
                    double t1 = ry.get(Math.min(c.row + c.rowSpan, nr));
                    if (t1 > end + 0.5 && t1 <= nextTop + 0.5) nextTop = end;
                }
            }
            // [한글] 이 조각을 쪽 끝까지 늘려 그렸으면(partFill), 늘린 만큼을 이 쪽에서 쓴 것으로 치고 다음 조각을
            // 시작한다 (TableRenderer.filledPartTop). 각주가 있는 쪽은 늘리는 끝이 달라 전처럼 둔다.
            // A part filled down to the page end has used that height of its row.
            double fillHere = 0;
            double spanFill = 0;
            if (!byLines && nextTop <= end + 0.5 && pg.notes.isEmpty()) {
                double fill = TableRenderer.partFill(ctx, p.table, end, b.y + header + end - Math.max(0.0, p.sliceTop),
                        pg.bodyY + pg.bodyHeight);
                fillHere = fill;
                spanFill = fill;
                nextTop = TableRenderer.filledPartTop(ctx, p.table, end, fill, carry);
                // [한글] 늘린 끝에서 시작해 건너뛴 줄은 다음 조각 맨 위에 내려 그린다.
                // Lines skipped by the filled start are drawn at the top of the next part.
                carry = TableRenderer.carryCrossing(ctx, p.table, end, nextTop, carry);
            } else if (!byLines) {
                if (pg.notes.isEmpty()) {
                    spanFill = TableRenderer.partFill(ctx, p.table, end, b.y + header + end - Math.max(0.0, p.sliceTop),
                            pg.bodyY + pg.bodyHeight);
                }
                carry = TableRenderer.carryCrossing(ctx, p.table, end, nextTop, carry);
            }
            // [한글] 다음 조각 맨 위로 내려 그릴 줄들이 남은 행에 들어가지 않으면 다음 조각을 그만큼 위에서 시작한다
            // (TableRenderer.carryFitTop). 그러지 않으면 그 칸의 마지막 줄이 행 아래 경계에서 잘려 어느 쪽에도 없다.
            // The next part starts higher when the lines moved down to its top would not fit in their row.
            if (!byLines && nextTop > end - 0.5) nextTop = TableRenderer.carryFitTop(ctx, p.table, nextTop, end, carry);
            boolean done = nextTop >= g.rowY.back() - 1;
            // [한글] 앞 쪽에 들어가지 않아 새 쪽(새 단) 맨 위로 통째로 넘어온 표는 한컴 2024가 본문 위에서 표의 위
            // 바깥 여백만큼 내려 그린다. 쪽 나눔과 뒤 내용의 자리는 그대로 둔다 (그리는 위치만 paginate 끝에서
            // 옮긴다). 아래 바깥 여백보다 많이 옮기면 뒤 내용과 겹칠 수 있으므로 위·아래 여백 중 작은 값만큼 옮긴다.
            if (fresh && gap <= 0 && p.sliceTop <= 0 && done) {
                double dy = Math.max(0, Math.min(p.table.placement.outerMargin[2], p.table.placement.outerMargin[3]));
                if (dy > 0) drawShifts.add(new DrawShift(pages.size() - 1, p.table, dy));
            }
            // Text stored below the last rows may share this page.
            columnHasContent = true;
            afterSlice = done;
            // 마지막 조각은 남은 줄이 필요한 만큼만 자리를 차지한다 (TableRenderer.tailBottom).
            double tail = done ? TableRenderer.tailBottom(ctx, p.table, b.sliceTop, p.carry, p.used) : end;
            prevBottom = used[0] + gap + Math.min(end, tail) - b.sliceTop + header;
            prevTop = 0;
            if (!done) {
                // [한글] 각주가 있는 쪽은 늘리는 끝을 몰라 남은 줄 높이만 쓴다.
                // On a page with footnotes the filled end is unknown: only the remaining lines count.
                if (!pg.notes.isEmpty()) {
                    p.used = 1e18;
                } else {
                    // [한글] 칸이 하나뿐인 표는 쪽 끝까지 늘려 그리지는 않지만(partFill), 한컴은 그 자리도 이 쪽에서 쓴 것으로 친다.
                    // A one-cell table is not drawn down to the page end, but that room counts as used.
                    double filledEnd = pg.bodyY + pg.bodyHeight - partEdge
                            - Math.max(0, p.table.placement.outerMargin[3]);
                    fillHere = Math.max(fillHere, filledEnd - (b.y + header + end - Math.max(0.0, p.sliceTop)));
                    p.used += TableRenderer.usedRest(ctx, p.table, p.sliceTop, end, fillHere, nextTop);
                }
                // [한글] 늘린 자리에 더 그린 걸친 칸은 다음 조각을 그다음 줄부터 시작한다.
                // Spanning cells that drew more lines in the filled room go on at the line after them.
                if (!byLines && spanFill > 0) carry = TableRenderer.carryFilled(ctx, p.table, p.sliceTop, end, spanFill, nextTop, carry);
                if (!byLines) TableRenderer.settleSpans(ctx, p.table, end, nextTop, spanFill);
                if (!byLines) TableRenderer.growSpans(ctx, p.table, end, nextTop, carry);
                p.sliceTop = nextTop;
                p.carry = carry;
                pending.add(0, p.copy());
                // On a page of several columns the rows go on at the top of the next column.
                if (p.columnOffset >= 0 && !parallel && column + 1 < columnCount) {
                    column++;
                    columnHasContent = false;
                    prevBottom = regionTop;
                    prevTop = -1;
                    flow = regionTop;
                    shift = regionTop;
                    used[0] = regionTop;
                    fresh = true;
                    continue;
                }
                textAsBefore.call();
                break;
            }
            used[0] = Math.max(lowest, prevBottom + p.table.placement.outerMargin[3]);
            prevBottom = Math.max(prevBottom, lowest);
            fresh = false;
            beside = whole ? placed : null;
            besideX = placedX;
            besideTop = startUsed;
            textAsBefore.call();
        }
        return used[0];
    }

    private static int pageParity(PageLayout page) {
        // 1 even, 2 odd, as in the apply-page field of headers and footers.
        return page.pageNumber % 2 == 0 ? 1 : 2;
    }

    private void finishPage() {
        if (pages.isEmpty()) return;
        PageLayout p = Lists.back(pages);
        if (p.controlsSettled) return;
        closeColumnRegion();
        p.controlsSettled = true;
        int parity = pageParity(p);
        p.header = headers[parity] != null ? headers[parity] : headers[0];
        p.footer = footers[parity] != null ? footers[parity] : footers[0];
        p.masterPage = masterPages[parity] != null ? masterPages[parity] : masterPages[0];
        // [한글] '임의 쪽' 바탕쪽(종류 4)은 구역 안에서 지정한 번째 쪽(1부터)에 쓴다.
        // An optional master page applies to the given page of the section (counted from 1).
        if (sectionDef != null && pages.size() > sectionFirstPage) {
            SectionDefControl def = sectionDef;
            int nth = pages.size() - sectionFirstPage;
            for (int i = 0; i < def.lists.size() && i < def.masterPageTypes.size(); i++) {
                if (def.masterPageTypes.get(i) != 4) continue;
                if (i >= def.masterPageNumbers.size() || def.masterPageNumbers.get(i) != nth) continue;
                boolean over = i < def.masterPageDuplicate.size() && def.masterPageDuplicate.get(i) != 0;
                if (over) {
                    p.masterPageOver = def.lists.get(i);
                } else {
                    p.masterPage = def.lists.get(i);
                }
            }
        }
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
        // Pages that only carry the rest of a split table (not when a waiting table was put off so
        // that text fills this page first).
        // [한글] 글 앞·글 뒤 표만 남았으면 글이 이 쪽부터 이어진다. Tables over or behind the text leave the page to it.
        HoldsTextFn holdsText = () -> {
            if (columnCount > 1 || parallel) return true;
            for (Pending p : pending) {
                if (p.table.placement.textWrap() < 2) return true;
            }
            return false;
        };
        while (!pending.isEmpty() && deferredPage != pages.size() && holdsText.call()) {
            finishPage();
            addPage();
            if (pages.size() > MAX_PAGES) break;
        }
    }

    /**
     * [한글] 단보다 넓은 표가 이 쪽의 다음 단까지 덮고 있고, 이 문단도 단보다 넓은 위아래·어울림 배치 표를 품고 있으면 참.
     * 다음 단에는 놓을 자리가 없으므로 새 쪽 첫 단에서 시작한다 (m069 1쪽의 한컴 2024 PDF).
     * True when a table wider than the column already covers the next column of this page and the paragraph
     * holds one that wide too: it has no room there and starts on a new page.
     */
    private boolean nextColumnCovered(Paragraph para) {
        if (parallel || columnCount < 2 || column + 1 >= columnCount) return false;
        final double reach = columnWidth() + columnGap;
        boolean own = false;
        for (Control c : para.controls) own = own || widerTable(c, reach);
        if (!own) return false;
        for (PageLayout.Block b : Lists.back(pages).blocks) {
            if (widerTable(b.control, reach)) return true;
        }
        return false;
    }

    private static boolean widerTable(Control c, double reach) {
        if (c == null || c.kind() != ControlKind.TABLE) return false;
        ObjectPlacement pl = ((TableControl) c).placement;
        return !pl.treatAsChar() && pl.vertRelTo() == 2 && pl.textWrap() <= 1 && pl.width > reach;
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
                // [한글] 나뉜 표가 이 단에서 끝났으면, 그 아래 저장된 글은 더 이상 다음 단으로 넘기지 않는다.
                // The split table ended in this column: text stored below it stays here.
                boolean rest = false;
                for (Pending p : pending) {
                    rest = rest || p.columnOffset >= 0;
                }
                if (!rest) splitAnchor = null;
            }
        } else {
            newPage();
        }
    }

    private void startColumnRegion(Paragraph para) {
        // A new column definition starts below everything already on the page (in every column of
        // the previous one); its stored positions start again at 0 there.
        // [한글] 한컴 2024는 새 구역을 앞 줄의 아래 끝(줄 간격은 빼고)에서 구역 정의의 '단 사이 간격'(서로 다른 단 구역
        // 사이 간격)만큼 아래에서 시작한다. 다단 나누기로 시작하든 문단 안에서 단 정의가 바뀌든 같다 (PDF에서 잼).
        // The region starts the section's column-region spacing below the previous lines' bottoms, not
        // their line spacing, whether a break or a changed column definition starts it.
        closeColumnRegion();
        PageLayout pg = Lists.back(pages);
        boolean regionGap = sectionDef != null;
        double top = column == 0 && !regionGap ? nextLineY : 0;
        if (!columnHasContent) {
            top = 0;
        }
        for (PageLayout.Line l : pg.lines) {
            if (l.para == null || l.noteNumber > 0) continue;
            ArrayList<LineSeg> ls = ctx.lineSegs(l.para, l.width);
            if (l.seg < 0 || l.seg >= ls.size()) continue;
            LineSeg s = ls.get(l.seg);
            int advance = s.textHeight > 0 ? Math.min(s.textHeight, s.lineHeight) : s.lineHeight;
            double after = regionGap ? Math.max(0, sectionDef.columnGap) : Math.max(0, s.lineSpacing);
            top = Math.max(top, l.y - pg.bodyY + advance + after);
        }
        if (!regionGap) {
            top = Math.max(top, nextLineY * (columnHasContent ? 1 : 0));
        }
        // [한글] 여러 단에 나뉘어 놓인 표 조각도 내용으로 친다 (새 구역은 가장 긴 단 아래에서 시작).
        // Parts of a table split over the columns count as content too.
        for (PageLayout.Block b : pg.blocks) {
            if (b.control == null || b.control.kind() != ControlKind.TABLE || b.sliceBottom < 0) continue;
            top = Math.max(top, b.y - pg.bodyY + b.sliceBottom - b.sliceTop + b.headerHeight);
        }
        ArrayList<LineSeg> segs = ctx.lineSegs(para, columnWidth());
        double first = segs.isEmpty() ? 0 : segs.get(0).lineHeight;
        if (top + first > pg.bodyHeight - notesHeight) {
            newPage();
            return;
        }
        column = 0;
        regionTop = top;
        columnRegionDone = false;
        prevTop = -1;
        prevBottom = top;
        nextLineY = top;
        flow = top;
        // Stored positions that start again above the content go below it.
        if (!segs.isEmpty() && !ctx.synthesized(para) && segs.get(0).vertPos + shift + BACKWARD_TOLERANCE < top) {
            // [한글] 구역 첫 문단의 위 간격은 지킨다 (저장된 첫 줄 위치에 들어 있다).
            // The first paragraph keeps its spacing before, which its stored position includes.
            shift = top - segs.get(0).vertPos
                    + Math.min(Math.max(0, segs.get(0).vertPos), Math.max(0, ctx.paraShape(para.paraShapeId).spacingBefore));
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

    /**
     * [한글] 개체 속 문단의 쪽 조판 부호(감추기, 새 번호 등)를 적용한다. 묶은 개체는 그 안의 글상자까지 본다
     * (표지 제목을 묶은 글상자에 '쪽 번호 감추기'가 든 문서).
     * Applies the page controls in an object's paragraphs, also in the text boxes of grouped shapes.
     */
    private void applyObjectPageControls(Control object, int depth, int level) {
        for (ArrayList<Paragraph> list : object.lists) {
            for (Paragraph p : list) applyPageControls(p, depth + 1);
        }
        if (level >= 8) return;
        for (Control child : object.children) {
            if (child != null) applyObjectPageControls(child, depth, level + 1);
        }
    }

    private void applyPageControls(Paragraph para, int depth) {
        for (Control c : para.controls) {
            if (depth < 2 && Document.isObjectKind(c.kind())) {
                // Page controls placed inside table cells or text boxes still act on this page.
                applyObjectPageControls(c, depth, 0);
                continue;
            }
            GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
            if (g == null) continue;
            // [한글] 표 칸·글상자 속의 글이 하나도 없는 문단(조판 부호 자리 글자도 없음)에 딸린 머리말·꼬리말은
            // 쓰지 않는다 (한컴 2024). 본문 문단은 그대로 둔다.
            if (depth > 0 && para.text.isEmpty()
                    && (g.kind() == ControlKind.HEADER || g.kind() == ControlKind.FOOTER)) {
                continue;
            }
            int apply = Math.max(0, Math.min(2, g.applyPage));
            PageLayout page = Lists.back(pages);
            // [한글] 양쪽에 쓰는 머리말·꼬리말은 앞 구역에서 정한 짝수·홀수 쪽 것을 대신한다 (한컴 2024).
            // One for both sides replaces those an earlier section set for even or odd pages.
            if (g.kind() == ControlKind.HEADER || g.kind() == ControlKind.FOOTER) {
                final boolean head = g.kind() == ControlKind.HEADER;
                Control[] kept = head ? headers : footers;
                int[] from = head ? headerSection : footerSection;
                for (int side = 1; apply == 0 && side < 3; side++) {
                    if (from[side] < sectionIndex) kept[side] = null;
                }
                from[apply] = sectionIndex;
            }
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
                        // [한글] 새 쪽 번호 0 은 그대로 0 이다 (표지를 0쪽으로 두고 다음 쪽을 1쪽으로 하는 문서, 한컴 2024).
                        // A new page number of 0 stays 0, so that the page after a cover is page 1.
                        page.pageNumber = Math.max(0, g.newNumber);
                        nextPageNumber = page.pageNumber + 1;
                        // [한글] 쪽 번호의 홀짝이 바뀌면 맞쪽 편집의 여백도 바뀐다. 이미 놓인 것도 함께 옮긴다.
                        // A new number can turn an odd page even: its margins swap, with what already stands there.
                        double before = page.bodyX;
                        setBody(page, page.pageDef, page.vertical);
                        for (PageLayout.Line l : page.lines) {
                            l.x += page.bodyX - before;
                        }
                        for (PageLayout.Block b : page.blocks) {
                            b.x += page.bodyX - before;
                        }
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

    // [한글] 각주에서 from 아래로 avail 안에 들어가는 줄까지의 끝을 찾는다. end 는 이어지는 부분의 시작(줄 간격 포함), bottom 은
    // 마지막 줄의 아래(줄 간격 제외). 한 줄도 들어가지 않으면 둘 다 from.
    // Finds where a note ends when only the lines within avail below from fit.
    private void noteCut(Control c, double from, double avail, double[] end, double[] bottom) {
        end[0] = bottom[0] = from;
        if (c.lists.isEmpty() || avail <= 0) return;
        ArrayList<Paragraph> list = c.lists.get(0);
        double width = Lists.back(pages).bodyWidth;
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, width, null);
        for (int k = 0; k < list.size(); k++) {
            ArrayList<LineSeg> segs = ctx.lineSegs(list.get(k), width);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                double b = tops.get(k).get(i) + segs.get(i).lineHeight;
                if (b > from + avail) continue;
                end[0] = Math.max(end[0], b + Math.max(0, segs.get(i).lineSpacing));
                bottom[0] = Math.max(bottom[0], b);
            }
        }
    }

    // a footnote numbered on an earlier page
    private void addCarriedNote(PageLayout.Note note) {
        NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
        // [한글] 앞의 긴 각주가 이 쪽을 다 채웠으면 뒤 각주는 다음 쪽으로 간다.
        if (!carriedNotes.isEmpty()) {
            carriedNotes.add(note.copy());
            return;
        }
        double lead = Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes;
        double text = noteHeight(note.control, note.sliceTop);
        double avail = Lists.back(pages).bodyHeight - notesHeight - lead;
        // [한글] 한 쪽보다 긴 각주는 쪽마다 들어가는 줄까지 나눠 이어 간다 (issue9014의 한컴 2020 PDF).
        // A note longer than a page goes on over as many pages as it needs.
        if (text > avail + 1) {
            double[] end = {0};
            double[] bottom = {0};
            noteCut(note.control, note.sliceTop, avail, end, bottom);
            if (bottom[0] > note.sliceTop && end[0] < note.sliceTop + text - 1) {
                PageLayout.Note part = note.copy();
                part.sliceBottom = bottom[0];
                PageLayout.Note rest = note.copy();
                rest.sliceTop = end[0];
                rest.sliceBottom = -1;
                notesHeight += lead + bottom[0] - note.sliceTop;
                Lists.back(pages).notes.add(part);
                carriedNotes.add(rest);
                return;
            }
            if (!Lists.back(pages).notes.isEmpty() && bottom[0] <= note.sliceTop) {
                carriedNotes.add(note.copy());
                return;
            }
        }
        notesHeight += lead + text;
        Lists.back(pages).notes.add(note.copy());
    }

    /**
     * [한글] '새 번호로 시작'(각주·미주)이 걸린 주를 문서 순서로 한 번 찾아 둔다. 새 번호는 그 뒤에 처음 나오는 같은 종류의
     * 주에 적용된다 (별표 각주 다음의 본문 각주를 다시 1부터 세는 논문 등).
     * Finds, in document order, the notes that a preceding new-number control restarts.
     */
    private void findNoteRestarts(ArrayList<Paragraph> paras, int[] waiting, int depth) {
        if (depth > 8) return;
        for (Paragraph para : paras) {
            for (Control c : para.controls) {
                if (c.kind() == ControlKind.NEW_NUMBER) {
                    GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
                    if (g != null && (g.numberType == 1 || g.numberType == 2)) {
                        waiting[g.numberType - 1] = Math.max(0, g.newNumber);
                    }
                    continue;
                }
                if (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE) {
                    int type = c.kind() == ControlKind.FOOTNOTE ? 0 : 1;
                    if (waiting[type] >= 0) noteRestarts.put(c, waiting[type]);
                    waiting[type] = -1;
                    continue;
                }
                for (ArrayList<Paragraph> list : c.lists) findNoteRestarts(list, waiting, depth + 1);
                for (Control child : c.children) {
                    for (ArrayList<Paragraph> list : child.lists) findNoteRestarts(list, waiting, depth + 1);
                }
            }
        }
    }

    private int nextNoteNumber(Control c) {
        Integer restart = noteRestarts.get(c);
        if (c.kind() == ControlKind.FOOTNOTE) {
            footnoteCount = restart != null ? restart : footnoteCount + 1;
            return footnoteCount;
        }
        endnoteCount = restart != null ? restart : endnoteCount + 1;
        return endnoteCount;
    }

    private void addNote(Control cValue) {
        Control[] c = {cValue};
        if (c[0].kind() == ControlKind.FOOTNOTE) {
            int num = nextNoteNumber(c[0]);
            ctx.noteNumbers.put(c[0], num);
            PageLayout.Note note = new PageLayout.Note();
            note.control = c[0];
            note.number = num;
            // Footnotes take the bottom of the page: text flowed here stops above them.
            NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
            if (Lists.back(pages).notes.isEmpty()) Lists.back(pages).noteShape = ns.copy();
            notesHeight += Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes;
            if (!c[0].lists.isEmpty()) {
                notesHeight += ParagraphRenderer.listHeight(ctx, c[0].lists.get(0), Lists.back(pages).bodyWidth);
            }
            Lists.back(pages).notes.add(note);
        } else if (c[0].kind() == ControlKind.ENDNOTE) {
            ctx.noteNumbers.put(c[0], nextNoteNumber(c[0]));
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
    /**
     * [한글] y 에서 시작하는 표를 칸마다 따로 나눌 표이면 나눈다 (CellPager.plan).
     * Splits the table starting at `y` cell by cell when it is of that kind.
     */
    private boolean planCells(TableControl table, PageLayout page, double y) {
        if (columnCount != 1 || page != Lists.back(pages) || !page.notes.isEmpty() || !pending.isEmpty()) return false;
        final double header = TableRenderer.headerHeight(ctx, table);
        final int[] margin = table.placement.outerMargin;
        // 제목 칸이 없는데 반복을 켠 표는 이어지는 조각을 위 바깥 여백만큼 내려 놓을 수 있다 (placePending).
        // A repeat flag without title cells may lower the continued parts by the top outer margin.
        boolean gapped = table.repeatHeader && header <= 0 && margin[2] > 0;
        if (gapped && table.cells.size() == 1 && table.cells.get(0).vertAlign != 0) {
            // [한글] 가운데로 정렬한 한 칸짜리 표는 큰 표가 들었을 때만: 글만 들었으면 보통 방법이 한컴과 같다 (kps-ai, 3637).
            // A one-cell table aligned to the middle only when it holds a large inline table; with text alone the usual
            // split matches Hancom.
            boolean inlineTable = false;
            for (ArrayList<Paragraph> list : table.lists) {
                for (Paragraph p : list) {
                    for (Control c : p.controls) {
                        ObjectPlacement pl = c.kind() == ControlKind.TABLE ? LineLayout.placementOf(c) : null;
                        inlineTable = inlineTable || (pl != null && pl.treatAsChar() && pl.height > 5000);
                    }
                }
            }
            if (!inlineTable) return false;
        }
        double below = TableRenderer.partGap(table) + TableRenderer.captionRoom(ctx, table) + Math.max(0, margin[3]);
        double gap = header > 0 || gapped ? Math.max(0, margin[2]) : 0; // placePending 의 gap 과 같다
        return CellPager.plan(ctx, table, page.bodyY + page.bodyHeight - y - below, page.bodyHeight - gap - header
                - below);
    }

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
        int cols = g.colX.size() - 1;
        for (TableCell cell : table.cells) {
            int r0 = Math.max(0, Math.min(cell.row, rows));
            int r1 = Math.max(0, Math.min(cell.row + cell.rowSpan, rows));
            double top = g.rowY.get(r0);
            double bottom = g.rowY.get(r1);
            boolean crosses = (top + 1 < from && bottom > from + 1) || (top + 1 < to && bottom > to + 1);
            if (!crosses) {
                if (top + 1 < from || top + 1 >= to) continue;
                gatherList.call(cell.listIndex);
                continue;
            }
            // [한글] 쪽에서 나뉜 칸은 각주가 있는 줄이 이 조각에 들어간 것만 이 쪽 각주로 모은다.
            // (예전에는 칸이 시작한 쪽에 칸 안 각주를 모두 넣어 그 쪽 본문이 줄어들었다.)
            if (cell.listIndex < 0 || cell.listIndex >= table.lists.size()) continue;
            int[] pad = TableRenderer.padding(table, cell);
            int c0 = Math.min(cell.col, cols);
            int c1 = Math.min(cell.col + cell.colSpan, cols);
            double innerW = Math.max(0.0, g.colX.get(c1) - g.colX.get(c0) - pad[0] - pad[1]);
            ArrayList<Paragraph> list = table.lists.get(cell.listIndex);
            ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, innerW, null);
            for (int k = 0; k < list.size(); k++) {
                Paragraph p = list.get(k);
                ArrayList<LineSeg> segs = ctx.lineSegs(p, innerW);
                ArrayList<Control> objects = new ArrayList<>();
                ArrayList<Control> fields = new ArrayList<>();
                LineLayout.inlineControls(p, objects, fields);
                int f = 0;
                int o = 0;
                int line = 0;
                for (int i = 0; i < p.text.length(); i++) {
                    char ch = p.text.charAt(i);
                    if (ch != Document.OBJECT_CHAR && ch != Document.FIELD_CHAR) continue;
                    while (line + 1 < segs.size() && segs.get(line + 1).textStart <= i) {
                        line++;
                    }
                    double y = top + pad[2] + (line < tops.get(k).size() ? tops.get(k).get(line) : 0.0);
                    boolean here = y + 1 >= (from <= 0 ? -1e18 : from) && y + 1 < to;
                    if (ch == Document.OBJECT_CHAR) {
                        if (here && o < objects.size()) {
                            gatherNotes(objects.get(o), 1, notes);
                        }
                        o++;
                    } else {
                        if (here && f < fields.size() && (fields.get(f).kind() == ControlKind.FOOTNOTE
                                || fields.get(f).kind() == ControlKind.ENDNOTE)) {
                            notes.add(fields.get(f));
                        }
                        f++;
                    }
                }
            }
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
            n.number = nextNoteNumber(c);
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
        double[] cut = {0}; // where the rest starts
        double[] cutBottom = {0}; // bottom of the last line kept, without its line spacing
        noteCut(c, 0, avail, cut, cutBottom);
        if (cut[0] >= text - 1) {
            cut[0] = 0;
        }
        Lists.back(pages).notes.remove(Lists.back(pages).notes.size() - 1);
        notesHeight = before;
        if (cut[0] > 0) {
            // [한글] 나뉜 각주도 이 쪽에 남는 마지막 줄의 아래(줄 간격 제외)를 본문 영역 맨 아래에 맞춘다 (한컴 2024 PDF에서 잼).
            // The last line kept rests on the bottom of the body without its line spacing.
            n.sliceBottom = cutBottom[0];
            PageLayout.Note rest = n.copy();
            rest.sliceTop = cut[0];
            rest.sliceBottom = -1;
            NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
            notesHeight += Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes;
            notesHeight += cutBottom[0];
            Lists.back(pages).notes.add(n.copy());
            carriedNotes.add(rest);
        } else if (full < Lists.back(pages).bodyHeight / 4 || (count > 0 && full <= Lists.back(pages).bodyHeight)) {
            // [한글] 앞 각주가 이미 있는 쪽에 긴 각주의 첫 줄도 들어가지 않으면 각주 전체를 다음 쪽으로 보낸다. 그대로 두면
            // 각주가 본문 글과 겹친다 (m047 24쪽의 한컴 2024 PDF).
            // A long note with no room for its first line below the notes already here moves to the next page
            // as a whole; keeping it would print it over the body text.
            carriedNotes.add(n.copy());
        } else {
            // Nothing of a long note fits: it stays whole here, as before.
            NoteShape ns = ctx.document().sections.get(sectionIndex).footnoteShape;
            notesHeight += (Lists.back(pages).notes.isEmpty() ? ns.aboveLine + ns.belowLine : ns.betweenNotes) + text;
            Lists.back(pages).notes.add(n);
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

    // [한글] 단 정의를 적용한다 (단 수, 간격, 단 폭, 평행 단 여부).
    private void applyColumnDef(GenericControl g) {
        // [한글] 앞 단 정의의 구분선을 먼저 마무리한다.
        closeColumnRegion();
        columnRegionDone = false;
        columnLineType = g.columnLineType;
        columnLineWidth = g.columnLineWidth;
        columnLineColor = g.columnLineColor;
        columnCount = Math.max(1, Math.min(255, g.columnCount));
        columnGap = Math.max(0, g.columnGap);
        columnWidths = g.columnWidths.copy();
        columnGaps = g.columnGaps.copy();
        flushParked();
        parallel = g.columnType == 2 && columnCount > 1;
        balanced = g.columnType == 1 && columnCount > 1;
        if (column >= columnCount) {
            column = 0;
        }
    }

    // [한글] 줄 간격에 밀려 본문 아래로 저장된 빈 문단인지 (placeParagraph 참고).
    private boolean spacingPushedBlank(Paragraph para, ArrayList<LineSeg> segs, LineSeg seg, int j, boolean synth,
                                       ParaShape ps) {
        if (j != 0 || segs.size() != 1 || !para.controls.isEmpty() || synth || !columnHasContent) return false;
        for (int k = 0; k < para.text.length(); k++) {
            char c = para.text.charAt(k);
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
        }
        if (sectionParas == null || sectionParas.isEmpty() || paraIndex <= 0 || paraIndex >= sectionParas.size() - 1
                || sectionParas.get(paraIndex) != para) {
            return false;
        }
        double bodyH = Lists.back(pages).bodyHeight - notesHeight;
        Paragraph before = sectionParas.get(paraIndex - 1);
        if (before.lineSegs.isEmpty() || ctx.synthesized(before)) return false;
        LineSeg last = Lists.back(before.lineSegs);
        double lastBottom = last.vertPos + last.lineHeight;
        // 앞 줄의 줄 간격과 문단 여백만큼만 밀렸을 때 (떠 있는 개체에 밀린 경우는 아님).
        // Pushed only by that line's spacing and the paragraph spacing (not by an object).
        double pushedTo = lastBottom + Math.max(0, last.lineSpacing) + ctx.paraShape(before.paraShapeId).spacingAfter
                + ps.spacingBefore;
        if (!(lastBottom <= bodyH && seg.vertPos + BACKWARD_TOLERANCE >= lastBottom && seg.vertPos <= pushedTo + 100
                && seg.vertPos + seg.lineHeight > bodyH)) {
            return false;
        }
        int a = paraIndex + 1;
        int lastIndex = sectionParas.size() - 1;
        while (a < lastIndex) {
            Paragraph after = sectionParas.get(a);
            if (after.lineSegs.size() != 1 || !after.controls.isEmpty() || after.breakType != 0
                    || after.lineSegs.get(0).vertPos != seg.vertPos) break;
            boolean empty = true;
            for (int k = 0; k < after.text.length() && empty; k++) {
                char c = after.text.charAt(k);
                empty = c == ' ' || c == '\t' || c == '\r' || c == '\n';
            }
            if (!empty) break;
            a++;
        }
        Paragraph after = sectionParas.get(a);
        boolean restarts = !after.lineSegs.isEmpty() && !ctx.synthesized(after)
                && after.lineSegs.get(0).vertPos + BACKWARD_TOLERANCE < seg.vertPos
                && after.lineSegs.get(0).vertPos < bodyH / 2;
        return restarts || (after.breakType & 5) != 0;
    }

    // [한글] 이 문단의 표가 다음 쪽 차례로 기다리고 있는지.
    // Whether a table of the paragraph waits to continue.
    private boolean ownPending(Paragraph para) {
        for (Pending p : pending) {
            for (Control c : para.controls) {
                if (c == p.table) return true;
            }
        }
        return false;
    }

    private void placeParagraph(Paragraph para) {
        if (restoreShift) {
            shift = nextShift;
            restoreShift = false;
        }
        boolean newColumnDef = false;
        GenericControl columnDef = null;
        for (Control c : para.controls) {
            GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
            if (g != null && g.kind() == ControlKind.COLUMN_DEF) columnDef = g;
        }
        // [한글] 쪽 나눔 문단이 새 단 정의를 가지면, 앞 단 구역에서 나뉘어 기다리는 표의 나머지는 앞 단
        // 정의대로(왼쪽 단, 오른쪽 단 차례로) 채운 뒤에 새 단 정의를 적용한다. 먼저 바꾸면 다단 표가 둘째
        // 쪽부터 한 단만 쓴다.
        // The rest of a table split across the columns of the previous column definition fills its
        // pages with those columns before a page-breaking paragraph's new definition applies.
        boolean columnRest = false;
        for (Pending p : pending) {
            columnRest = columnRest || p.columnOffset >= 0;
        }
        boolean deferColumnDef = columnDef != null && columnRest && (para.breakType & 5) != 0;
        // [한글] 쪽 나눔 없이 단 정의가 바뀌면, 기다리는 표의 나머지를 앞 단 정의로 다 놓은 뒤 바꾼다
        // (남은 단, 다음 쪽 차례로). 새 구역은 아래 규칙대로 표 끝 아래에서 시작한다.
        // Without a page break the rest of the table is placed with the old columns first.
        if (columnDef != null && columnRest && !deferColumnDef) {
            int guard = 0;
            while (!pending.isEmpty() && guard++ < MAX_PAGES) {
                if (!parallel && column + 1 < columnCount) nextColumn();
                else newPage();
            }
        }
        if (columnDef != null && !deferColumnDef) {
            applyColumnDef(columnDef);
            newColumnDef = true;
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
            // [한글] 앞 단 구역의 나뉜 표는 이 쪽의 남은 단부터 채운다.
            // The split table fills the remaining columns of this page first.
            int columnGuard = 0;
            while (deferColumnDef && !parallel && !pending.isEmpty() && column + 1 < columnCount
                    && columnGuard++ < 255) {
                nextColumn();
            }
            newPage();
            // The rest of a table split before the break fills the new page; the text after the
            // break starts on the page after it, as Hancom prints it.
            int guard = 0;
            while (!Lists.back(pages).blocks.isEmpty() && Lists.back(pages).lines.isEmpty() && guard++ < MAX_PAGES) {
                newPage();
            }
            if (deferColumnDef) {
                applyColumnDef(columnDef);
                newColumnDef = true;
            }
        } else if ((para.breakType & 10) == 10 && columnDef != null && hasContent) {
            // [한글] 단 나누기와 다단 나누기가 함께 적힌 문단은 다음 단으로 가지 않고 새 단 구역을 연다.
            // A column break written together with a column-region break opens the region.
            startColumnRegion(para);
        } else if ((para.breakType & 8) != 0 && balanced && column + 1 >= columnCount && columnHasContent) {
            // [한글] 배분 다단의 마지막 단에서 단을 나누면 새 쪽이 아니라 지금까지의 내용 아래에서 단을 다시 시작한다.
            // A column break in the last of balanced columns starts the columns again below them.
            startColumnRegion(para);
        } else if ((para.breakType & 8) != 0 && parallel && column + 1 < columnCount) {
            parallelColumnBreak();
        } else if ((para.breakType & 8) != 0 && columnHasContent && !(columnCount == 1 && onlyBlankLinesInColumn())) {
            nextColumn();
        } else if ((para.breakType & 2) != 0 && hasContent) {
            startColumnRegion(para);
        } else if (columnDef != null && hasContent && (para.breakType & 15) == 0 && !para.lineSegs.isEmpty()
                && !ctx.synthesized(para) && para.lineSegs.get(0).vertPos <= 0 && nextLineY > 0) {
            // [한글] 나누기 표시 없이 문단 안에서 다단 정의가 바뀌고 저장된 첫 줄 위치가 0으로 다시 시작하면,
            // 다단 나누기와 같이 지금까지의 내용 아래에서 새 단 구역을 시작한다 (둘째 단도 그 높이에서 시작).
            // A paragraph whose new column definition restarts its stored positions at
            // 0 starts a column region below the content, like a column-region break.
            startColumnRegion(para);
        }
        if (deferColumnDef && !newColumnDef) {
            applyColumnDef(columnDef);
            newColumnDef = true;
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
        // [한글] '다음 문단과 함께'(문단 모양 속성1 비트 17) 문단은 다음 문단의 첫 줄과 같은 쪽에 둔다 (C++ 와 같음).
        if (nextPara != null && ((ctx.paraShape(para.paraShapeId).attr1 >> 17) & 1) != 0 && columnHasContent
                && (para.breakType & 5) == 0 && (nextPara.breakType & 5) == 0 && !parallel && pending.isEmpty()
                && !ctx.synthesized(para)) {
            ParaShape own = ctx.paraShape(para.paraShapeId);
            ParaShape next = ctx.paraShape(nextPara.paraShapeId);
            ArrayList<LineSeg> ownSegs = ctx.lineSegs(para, columnWidth());
            ArrayList<LineSeg> nextSegs = ctx.lineSegs(nextPara, columnWidth());
            if (!ownSegs.isEmpty() && !nextSegs.isEmpty()) {
                LineSeg ownFirst = ownSegs.get(0);
                LineSeg ownLast = ownSegs.get(ownSegs.size() - 1);
                double ownHeight = own.spacingBefore + (ownLast.vertPos - ownFirst.vertPos) + ownLast.lineHeight
                        + ownLast.lineSpacing + own.spacingAfter;
                double together = ownHeight + next.spacingBefore + nextSegs.get(0).lineHeight;
                double body = Lists.back(pages).bodyHeight - notesHeight;
                if (flow + together > body && together <= body) {
                    nextColumn();
                    // [한글] 저장된 배치가 다음 문단을 이미 새 쪽 위에 두었으면 이 문단을 그 바로 위에 놓는다.
                    double nextTop = nextSegs.get(0).vertPos;
                    if (nextTop + BACKWARD_TOLERANCE < ownFirst.vertPos) {
                        double span = ownHeight - own.spacingBefore;
                        double top = Math.max(0.0, nextTop - next.spacingBefore - span);
                        nextShift = shift;
                        shift = top - ownFirst.vertPos + shift;
                        restoreShift = true;
                    }
                }
            }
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
        double[] paraTop = {flow + ps.spacingBefore};
        int anchorPage = pages.size() - 1;
        final int startPage = anchorPage; // 이 문단이 시작하려던 쪽과 자리 / where the paragraph would have started
        final double startTop = flow + ps.spacingBefore;
        double anchorX = columnX();
        boolean controlsApplied = false;
        boolean floatsPlaced = false;
        // [한글] 첫 줄이 다음 쪽에서 끝나는 자기 표의 나머지 아래로 간다.
        // The first line goes below the rest of its own table on the next page.
        final boolean[] lineAfterRest = {false};
        {
            int[] j = {0};
            for (; j[0] < segs.size(); j[0]++) {
                LineSeg seg = segs.get(j[0]);
                // A line the stored layout starts on the next page, whose first character anchors an
                // object placed above and below text: the object stands where the line would have
                // followed on this page (Hancom fills the page with it), and the line moves on.
                boolean floatsEarly = false;
                if (!flowed && !synth && j[0] > 0 && seg.vertPos + BACKWARD_TOLERANCE < segs.get(j[0] - 1).vertPos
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
                                && floatLine(para, c) == j[0] && nextLineY + 1000 < Lists.back(pages).bodyHeight
                                - notesHeight;
                    }
                    if (floatsEarly) {
                        placeFloats(para, pages.size() - 1, Lists.back(pages).bodyY + nextLineY, columnX(), j[0]);
                    }
                }
                // [한글] 뒤 줄의 첫 글자에 묶인 위아래 배치 개체(문단 기준)인데, 저장된 그 줄 위치가 앞 줄 아래에
                // 개체가 들어갈 자리를 남겨 두었으면(그 줄이 개체 아래에 저장됨) 개체는 앞 줄 바로 아래에 놓인다.
                // 그 줄 위치에 두면 쪽 끝을 넘어 개체가 다음 쪽으로 밀린다.
                // An object placed above and below text, anchored at the first character of a later line
                // that the stored layout put below the room the object needs, stands right below the
                // previous line.
                if (!floatsEarly && !flowed && !synth && j[0] > 0 && seg.vertPos > segs.get(j[0] - 1).vertPos
                        && columnHasContent && !parallel) {
                    ArrayList<Control> objects = new ArrayList<>();
                    ArrayList<Control> fields = new ArrayList<>();
                    LineLayout.inlineControls(para, objects, fields);
                    LineSeg before = segs.get(j[0] - 1);
                    double storedBelow = before.vertPos + before.lineHeight + Math.max(0, before.lineSpacing);
                    int idx = 0;
                    for (int k = 0; k < para.text.length() && !floatsEarly; k++) {
                        if (para.text.charAt(k) != Document.OBJECT_CHAR) continue;
                        Control c = idx < objects.size() ? objects.get(idx) : null;
                        idx++;
                        if (c == null || k != seg.textStart) continue;
                        ObjectPlacement pl = LineLayout.placementOf(c);
                        if (pl == null || pl.treatAsChar() || pl.textWrap() != 1 || pl.vertRelTo() != 2
                                || floatLine(para, c) != j[0]) {
                            continue;
                        }
                        double need = Math.max(0, pl.vertOffset) + pl.outerMargin[2] + pl.height + pl.outerMargin[3];
                        floatsEarly = seg.vertPos + 100 >= storedBelow + need;
                    }
                    if (floatsEarly) {
                        placeFloats(para, pages.size() - 1, Lists.back(pages).bodyY + nextLineY, columnX(), j[0]);
                    }
                }
                // [한글] 앞 줄(큰 글자처럼 취급한 표 등)은 본문 안에서 끝났지만 그 줄 간격 때문에 저장 위치가
                // 본문 아래로 밀린 빈 문단은, 다음 문단이 저장된 배치에서 새 쪽(위치가 다시 작아짐)에서 시작하거나
                // 쪽을 나누면 이 쪽에 남는다 (아무것도 찍지 않는다). 같은 위치에 쌓아 저장된 빈 문단들은 건너뛰고
                // 본다. 빈 문단만 있는 쪽을 만들지 않는다. 저장된 위치만으로 판단한다.
                // An empty paragraph pushed below the body only by the spacing after a stored line that
                // ends inside it stays on this page when the stored layout starts the next paragraph on a
                // new page (empty paragraphs stacked at its position skipped).
                final boolean spacingPushedBlank = spacingPushedBlank(para, segs, seg, j[0], synth, ps);
                double[] vp = {0};
                if (flowed || synth) {
                    // Lines laid out here (or whose stored positions are unusable) follow each other;
                    // floating objects above and below text are placed first and the text goes below them.
                    int adv = seg.textHeight > 0 ? Math.min(seg.textHeight, seg.lineHeight) : seg.lineHeight;
                    int fit = synth ? seg.lineHeight : adv;
                    if (synth) {
                        vp[0] = synthBase + seg.vertPos;
                    } else {
                        vp[0] = j[0] == 0 ? flow + ps.spacingBefore : nextLineY;
                    }
                    boolean blank = para.controls.isEmpty();
                    for (int k2 = 0; k2 < para.text.length(); k2++) {
                        char c = para.text.charAt(k2);
                        blank = blank && c <= 32;
                    }
                    if (j[0] == 0) {
                        // Where the section hides the first empty line of a page, an empty paragraph that
                        // starts on the page stays there even when it runs past the bottom.
                        boolean stays = (hideFirstEmptyLine && blank && vp[0] < Lists.back(pages).bodyHeight
                                - notesHeight) || spacingPushedBlank;
                        if ((vp[0] + fit > Lists.back(pages).bodyHeight - notesHeight || storedPageStart(para)
                                || vp[0] + seg.lineHeight + Math.max(0, seg.lineSpacing) > bottomTableTop(para))
                                && columnHasContent && !stays) {
                            nextColumn();
                            overflowTop = true;
                            // [한글] 저장된 자리가 새 쪽 맨 위에서 문단 위 간격만큼 아래면 그 간격을 둔다 (한컴 2024).
                            // A line stored at its spacing below the top of a page keeps that spacing.
                            vp[0] = regionTop + (seg.vertPos == 0 && !synth && !flowRestarts ? 0 : ps.spacingBefore);
                        }
                        paraTop[0] = vp[0];
                        anchorPage = pages.size() - 1;
                        anchorX = columnX();
                        // Objects of a paragraph that holds nothing but objects placed above and below
                        // text start below the ones already there instead of on top of them.
                        // (그 개체는 문단 위 여백 앞, 즉 문단 맨 위에 놓인다. 저장 위치를 쓰는 경우와 같은 규칙)
                        if (anchorOnlyPara(para)) {
                            double top = Math.max(regionTop, vp[0] - ps.spacingBefore);
                            paraTop[0] = belowFloats(top, 1, null, false);
                        }
                        int before = Lists.back(pages).blocks.size();
                        placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop[0], anchorX, 0);
                        floatsPlaced = true;
                        if (Lists.back(pages).blocks.size() > before) {
                            columnHasContent = true;
                        }
                    }
                    // A table of this paragraph that moved whole to the next page takes the paragraph along.
                    if (j[0] == 0 && floatsPlaced) {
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
                            paraTop[0] = regionTop;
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
                    // [한글] 위아래 배치 표를 둘 이상 품은 문단의 줄은 표들 아래에 온다 (저장된 배치도 그렇다: 줄 위치 = 앞 문단
                    // 끝 + 표들의 높이). 표가 하나면 줄은 자리를 따로 차지하지 않는다.
                    // With two or more such tables the line goes below them, as stored layouts have it;
                    // with one it takes no room of its own.
                    int ownTables = 0;
                    for (PageLayout.Block b : Lists.back(pages).blocks) {
                        for (Control c : para.controls) {
                            if (c != b.control || c.kind() != ControlKind.TABLE) continue;
                            ObjectPlacement pl = LineLayout.placementOf(c);
                            if (pl != null && pl.textWrap() == 1 && pl.vertRelTo() == 2) ownTables++;
                        }
                    }
                    if (ownTables > 1) anchorOnly = false;
                    // [한글] 글자처럼 놓인 개체가 함께 있으면 줄에 보이는 것이 있으므로 본문 줄처럼 개체 아래로 간다 (한컴 2024).
                    // An object set as a character makes the line visible: it goes below like a line of text.
                    // 문단 기준 개체는 줄과 나란히 놓이도록 저장되므로 종이·쪽 기준 개체일 때만이다.
                    // Only for objects placed on the paper or page; those placed from the paragraph are stored beside its line.
                    boolean showsInline = false;
                    boolean onPaper = false;
                    for (Control c : para.controls) {
                        ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                        if (pl == null) continue;
                        showsInline = showsInline || (pl.treatAsChar() && pl.height > 0);
                        onPaper = onPaper || (!pl.treatAsChar() && pl.textWrap() == 1 && pl.vertRelTo() != 2);
                    }
                    if (showsInline && onPaper) anchorOnly = false;
                    double pushed = anchorOnly && j[0] == 0 && floatsPlaced ? vp[0] : belowFloats(vp[0], adv, null,
                            false);
                    if (pushed > vp[0]) {
                        vp[0] = pushed;
                    }
                    // An empty paragraph that starts on the page stays there even when it runs past the
                    // bottom; it would only open a blank page.
                    boolean keepBlank = (blank && !synth && vp[0] < Lists.back(pages).bodyHeight - notesHeight)
                            || spacingPushedBlank;
                    // [한글] 표 하나만 품은 문단의 줄은 자리를 차지하지 않으므로, 표 아래에 줄 자리가 없어도 이 쪽에 남는다.
                    // The line of a paragraph holding only one table takes no room, so it stays even without room below.
                    if (synth && j[0] == 0 && anchorOnly && !showsInline && floatsPlaced
                            && vp[0] < Lists.back(pages).bodyHeight - notesHeight) {
                        keepBlank = true;
                    }
                    // [한글] 여러 단 구역에서 저장 위치가 0 인 빈 문단이 본문 아래로 넘치면 다음 쪽(단)으로 넘긴다 (C++ 와 같음).
                    // In a multi-column region an empty paragraph stored at vertPos 0 that runs past the bottom moves on.
                    if (columnCount > 1 && blank && !spacingPushedBlank && j[0] == 0 && seg.vertPos == 0 && vp[0] > 0
                            && para != lastPara) {
                        keepBlank = false;
                    }
                    // [한글] 쪽 맨 위에 저장된 빈 줄은, 다음 문단이 그 바로 아래에 저장돼 있으면 다음 쪽의 것이다 (한컴 2020 PDF).
                    // So does one stored at the top of a page with the next paragraph right below it.
                    if (blank && !synth && !spacingPushedBlank && !hideFirstEmptyLine && j[0] == 0 && segs.size() == 1
                            && seg.vertPos == 0 && vp[0] > 0 && nextPara != null && !nextPara.lineSegs.isEmpty()
                            && nextPara.lineSegs.get(0).vertPos == seg.lineHeight + seg.lineSpacing
                                    + ctx.paraShape(nextPara.paraShapeId).spacingBefore) {
                        keepBlank = false;
                    }
                    // [한글] 저장된 줄이 없는 문단의 표가 다음 쪽으로 이어지면, 이 쪽에 자리가 남아도 줄은 표의 나머지가 끝난 뒤에 온다.
                    // When a table of a paragraph without stored lines continues on the next page, its line comes after
                    // the rest of the table even with room left here.
                    if (synth && j[0] == 0 && !parallel && columnHasContent && !showsInline && anchorOnlyPara(para)
                            && tableGoesOn(para)) {
                        for (int guard = 0; guard < MAX_PAGES && tableGoesOn(para); guard++) nextColumn();
                        vp[0] = belowFloats(regionTop, adv, null, false);
                    }
                    if (vp[0] + fit > Lists.back(pages).bodyHeight - notesHeight && columnHasContent && !keepBlank) {
                        nextColumn();
                        overflowTop = true;
                        vp[0] = belowFloats(regionTop, adv, null, false);
                    }
                    if (synth) {
                        synthBase = vp[0] - seg.vertPos;
                    }
                    // [한글] 나뉜 표만 품은 문단의 줄은 나머지 표 옆에 있는 것과 같아 자리를 차지하지 않는다. 다음 문단은 표 끝 바로
                    // 아래에서 시작한다 (한컴 2024).
                    // The line of a paragraph holding only a split table takes no room below the table's rest either.
                    // 너비 0으로 저장된 줄도 그렇다. / So does a line stored with no width.
                    if ((synth || seg.segmentWidth == 0) && j[0] == 0 && segs.size() == 1 && floatsPlaced && ownTables <= 1
                            && pages.size() - 1 > anchorPage && anchorOnlyPara(para) && !showsInline) {
                        if (!controlsApplied) applyPageControls(para, 0);
                        flow = vp[0];
                        nextLineY = vp[0];
                        columnHasContent = true;
                        return;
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
                    // [한글] 첫 빈 줄을 감추는 구역에서 쪽 끝을 넘겨 저장된 빈 문단은 감춰진 줄이다: 새 쪽을 열지 않는다.
                    // Where a section hides the first empty lines of a page, an empty paragraph stored past the end of this
                    // page is such a hidden line: it opens no page.
                    if (hideFirstEmptyLine && j[0] == 0 && segs.size() == 1 && para.controls.isEmpty() && columnHasContent
                            && seg.vertPos > 0 && seg.vertPos + seg.lineHeight > Lists.back(pages).bodyHeight && vp[0] >= flow - 1
                            && onlySpaces(para.text)) {
                        if (!controlsApplied) applyPageControls(para, 0);
                        return;
                    }
                    // [한글] 문단 가운데 줄이 나뉜 표의 마지막 조각 아래 자리로 저장되어 있어도, 표에 저장된 첫 조각이 그 줄까지 놓고
                    // 남은 자리와 맞으면 줄은 표 위에 있다 (한컴 2020 PDF: 제목 상자와 표 이름을 한 문단에 둔 점검표).
                    // A later line stored below the last part of a split table still goes above it when the table's stored
                    // first part fills what is left of this page below that line.
                    if (j[0] > 0 && columnCount == 1 && !parallel && vp[0] > nextLineY + 5000) {
                        final double under = nextLineY + seg.lineHeight + Math.max(0, seg.lineSpacing);
                        for (Control c : para.controls) {
                            if (c.kind() != ControlKind.TABLE) continue;
                            TableControl table = (TableControl) c;
                            ObjectPlacement pl = table.placement;
                            if (pl.treatAsChar() || pl.textWrap() != 1 || pl.vertRelTo() != 2 || table.pageBreak != 2) continue;
                            final double rest = Lists.back(pages).bodyHeight - notesHeight - under - pl.height - pl.outerMargin[2]
                                    - pl.outerMargin[3];
                            if (rest < -200 || rest > 2000
                                    || TableRenderer.geometry(ctx, table).rowY.back() < pl.height + 1000) continue;
                            shift += nextLineY - vp[0];
                            vp[0] = nextLineY;
                            break;
                        }
                    }
                    // [한글] 한컴이 저장한 첫 줄 위치에는 '문단 위 여백'이 더해져 있다. 문단 기준 개체(위아래 배치
                    // 표 등)는 문단 맨 위(여백 앞)를 기준으로 놓이므로 그만큼 위로 올린다. 글이 있는 문단도 같다
                    // (한컴 2024 PDF로 확인). 그러지 않으면 표가 여백만큼 아래로 밀려 쪽 끝에서 줄이 잘리거나
                    // 다음 쪽으로 넘어간다.
                    // Objects anchored to a paragraph are placed from the paragraph's top, above its
                    // spacing before; the stored line position includes that spacing.
                    if (j[0] == 0 && ps.spacingBefore > 0) {
                        paraTop[0] = Math.max(regionTop, vp[0] - ps.spacingBefore);
                    }
                    // [한글] 첫 줄이 이 문단의 위아래 배치 개체 높이만큼 앞 문단 끝에서 떨어져 저장돼 있으면, 개체는
                    // 그 빈자리(앞 문단 끝)에 놓이고 줄은 개체 아래에 온다.
                    // A first line stored below the previous paragraph by the height of the paragraph's own
                    // top-and-bottom object leaves that room for the object: it goes at the previous end.
                    if (j[0] == 0 && ps.spacingBefore > 0 && columnHasContent && paraTop[0] > flow + 1) {
                        double room = ownFloatRoom(para, vp[0] - flow);
                        if (room > 0 && vp[0] - flow - room <= ps.spacingBefore + 1) paraTop[0] = flow;
                    }
                    // [한글] 개체만 품은 문단의 나뉘는 표는, 줄이 표의 마지막 조각 아래(뒤 쪽)에 저장된다. 저장된 표 높이(첫 조각)가 앞 문단
                    // 바로 아래에서 쪽 끝까지와 맞고 줄 위의 빈자리가 표 때문이 아니면, 표는 앞 문단 바로 아래에서 시작한다
                    // (고창 습지 보고서 2쪽의 한컴 2020·2022 PDF).
                    // The line of a paragraph holding only a split table is stored below the table's last part, pages on. When the
                    // stored height (the first part) fills this page from the previous paragraph's end, the table starts there.
                    if (j[0] == 0 && columnHasContent && columnCount == 1 && !parallel && paraTop[0] > flow + 1000
                            && anchorOnlyPara(para) && splitPartFrom(para, flow, paraTop[0])) {
                        paraTop[0] = flow;
                    }
                    // Empty lines that overflow the bottom of a page are stored stacked at the same
                    // position as the previous line; they stay on that page. A repeated position at the
                    // very top means the previous line filled the page.
                    // 단 구역의 맨 위도 쪽 맨 위와 같다: 구역 첫 줄 다음에 다시 맨 위로 저장된 줄은 다음 쪽(단)의 것이다.
                    // The top of a column region counts as the top of a page: a second line stored there is on the next one.
                    boolean[] stacked = {vp[0] == prevTop && vp[0] > 0 && !(seg.vertPos == 0 && vp[0] == regionTop)};
                    // [한글] 개체만 품은 문단이 앞 문단과 같은 자리에 저장돼 있고 앞 쪽(단)에 이미 개체가 놓였으면, 그
                    // 저장 값은 새 쪽(단)의 같은 자리다 (앞 표가 쪽을 채워 한컴이 다음 쪽에 놓음). 겹쳐 쌓인 빈 줄과
                    // 달리 다음 쪽으로 넘긴다.
                    // A paragraph holding only objects, stored at the previous paragraph's position on a
                    // page that already holds an object, is stored on the next page (the earlier object filled
                    // the page), unlike stacked empty lines.
                    if (stacked[0] && j[0] == 0 && anchorOnlyPara(para) && columnCount == 1
                            && !Lists.back(pages).blocks.isEmpty()) {
                        // 앞에 놓인 위아래 배치 개체 아래에 이 문단의 개체가 들어갈 자리가 없을 때만
                        PageLayout pg = Lists.back(pages);
                        double used = 0;
                        for (PageLayout.Block b : pg.blocks) {
                            if (b.control == null) continue;
                            ObjectPlacement op = LineLayout.placementOf(b.control);
                            if (op == null || op.treatAsChar() || (op.textWrap() != 0 && op.textWrap() != 1)) continue;
                            double oh = b.sliceBottom >= 0 ? b.sliceBottom - b.sliceTop + b.headerHeight
                                    : blockHeight(b.control, op);
                            used = Math.max(used, b.y - pg.bodyY + oh + op.outerMargin[3]);
                        }
                        double need = 0;
                        for (Control c : para.controls) {
                            if (!Document.isObjectKind(c.kind())) continue;
                            ObjectPlacement pl = LineLayout.placementOf(c);
                            if (pl == null || pl.treatAsChar() || pl.textWrap() != 1 || pl.vertRelTo() != 2) continue;
                            need = Math.max(need, pl.vertOffset + blockHeight(c, pl) + pl.outerMargin[2]
                                    + pl.outerMargin[3]);
                        }
                        if (need > 0 && used > vp[0] && used + need > pg.bodyHeight - notesHeight) {
                            stacked[0] = false;
                        }
                    }
                    boolean[] blankPara = {para.controls.isEmpty()};
                    for (int k2 = 0; k2 < para.text.length(); k2++) {
                        char c = para.text.charAt(k2);
                        blankPara[0] = blankPara[0] && c <= 32;
                    }
                    // [한글] 글이나 개체가 있는 문단의 저장 위치가 앞 줄과 같아도, 그 값이 '문단 위 여백'과 같으면(쪽 맨 위) 앞 줄이
                    // 쪽을 채워 한컴이 다음 쪽 맨 위에 둔 것이다 (쪽 높이만 한 표를 글자처럼 놓은 문단이 이어질 때). 두 줄이
                    // 이 쪽에 함께 들어가지 않을 때만 다음 쪽으로 넘긴다.
                    // A paragraph with content stored at the same position as the previous line, right at its
                    // spacing before (the top of a page), is on the next page when both do not fit here.
                    if (stacked[0] && j[0] == 0 && !blankPara[0] && seg.vertPos == ps.spacingBefore && shift == 0
                            && prevBottom + seg.lineHeight > Lists.back(pages).bodyHeight - notesHeight) {
                        stacked[0] = false;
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
                    if (!stacked[0] && j[0] == 0 && spacingPushedBlank) {
                        stacked[0] = true;
                    }
                    // Text wrapped around an object stores one segment on each side at the same position.
                    if (j[0] > 0 && seg.vertPos == segs.get(j[0] - 1).vertPos
                            && seg.columnStart != segs.get(j[0] - 1).columnStart) {
                        stacked[0] = true;
                    }
                    // Text stored below a table that continues on the next page is stored on that page.
                    if (splitAnchor != null && para != splitAnchor && vp[0] >= splitTop && !stacked[0]
                            && columnHasContent) {
                        nextColumn();
                        vp[0] = seg.vertPos + regionTop;
                        if (j[0] == 0) {
                            paraTop[0] = Math.max(regionTop, vp[0] - ps.spacingBefore - ownFloatRoom(para,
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
                    // [한글] 저장 위치가 저장된 나머지 높이(표 전체 - 저장된 첫 조각)와 꼭 맞으면, 우리 첫 조각이 저장된 것보다 짧아 나머지가 길어진
                    // 것이다. 차이가 커도 나머지 아래로 민다.
                    // A position explained by the stored rest of the table: our first part was shorter, so the line goes below our longer rest.
                    HoldsTextFn belowStoredRest = () -> {
                        PageLayout pg = Lists.back(pages);
                        if (!pg.lines.isEmpty() || pg.blocks.size() != 1 || columnCount != 1) return false;
                        PageLayout.Block last = pg.blocks.get(0);
                        if (last.sliceTop <= 0 || last.control == null
                                || last.control.kind() != ControlKind.TABLE) return false;
                        TableControl t = (TableControl) last.control;
                        double total = TableRenderer.geometry(ctx, t).rowY.back();
                        double margins = Math.max(0, t.placement.outerMargin[2])
                                + Math.max(0, t.placement.outerMargin[3]);
                        return (last.sliceBottom < 0 || last.sliceBottom >= total - 1)
                                && last.sliceTop < t.placement.height && t.placement.height < total - 1
                                && Math.abs(seg.vertPos - (total - t.placement.height + margins)) <= 3;
                    };
                    if (afterSlice && seg.vertPos > 0 && vp[0] < prevBottom && (vp[0] + repeated + 2000 > prevBottom
                            || belowStoredRest.call())) {
                        shift += prevBottom - vp[0];
                        vp[0] = prevBottom;
                    }
                    // [한글] 이어진 표의 마지막 조각만 있는 쪽에서, 그 표를 품은 문단 바로 다음 문단이 조각 끝보다
                    // 아래(저장 위치)에 있으면 그 저장 값은 옛 행 높이로 표를 놓았을 때의 자리다. 한컴 2024는
                    // 표의 실제 끝 바로 아래(표 아래 바깥 여백 다음)에 이어 놓으므로 그 자리로 끌어올린다.
                    // (조각 끝과 차이가 작으면 문단 자체의 간격이므로 저장된 대로 둔다.)
                    // The paragraph right after a table whose last part fills the top of this page,
                    // stored further down (where the stored row heights put the table's end), follows the
                    // part directly, as Hancom 2024 lays it out. (A small gap is the paragraph's own spacing
                    // and stays as stored.)
                    // [한글] 아래 검사는 쪽을 넘기는 반복(앞 문단의 표가 여러 쪽에 걸쳐 이 문단 저장 위치보다 아래에서
                    // 끝나는 경우) 안에서 마지막 조각이 놓인 새 쪽에서도 다시 한다.
                    // Also checked again on the page the loop below opens for the last part.
                    LiftAfterSliceFn liftAfterSlice = () -> {
                        if (afterSlice && j[0] == 0 && !stacked[0] && seg.vertPos > 0
                                && Lists.back(pages).lines.isEmpty() && !Lists.back(pages).blocks.isEmpty()
                                && sectionParas != null) {
                            PageLayout.Block last = Lists.back(Lists.back(pages).blocks);
                            ArrayList<Paragraph> all = sectionParas;
                            boolean followsOwner = false;
                            int at = Lists.identityIndex(all, para);
                            if (at > 0) {
                                for (Control c : all.get(at - 1).controls) {
                                    followsOwner = followsOwner || c == last.control;
                                }
                            }
                            double target = prevBottom;
                            if (last.control != null) {
                                ObjectPlacement pl = LineLayout.placementOf(last.control);
                                if (pl != null) {
                                    target += Math.max(0, pl.outerMargin[3]);
                                }
                            }
                            // 저장 위치에 두면 문단(줄과 문단 기준 위아래 배치 표)이 이 쪽에 다 들어가지 않지만 끌어올리면
                            // 들어갈 때만 한다. 저장 위치에서도 들어가면 저장된 대로 둔다 (그 자리가 맞는 문서가 있다).
                            // 문단에 그런 표가 여럿이면 차례로 아래에 쌓이므로 (둘째 표부터는 다음 쪽으로 넘어가도 된다)
                            // 첫 표만 이 쪽에 들어가는지 본다.
                            // Only when the paragraph (its line and its first table placed above and below
                            // text; later tables stack below it and may move on) does not fit below the stored
                            // position but fits once moved up.
                            double need = seg.lineHeight;
                            for (Control c : para.controls) {
                                if (c.kind() != ControlKind.TABLE) continue;
                                TableControl t = (TableControl) c;
                                ObjectPlacement tp = t.placement;
                                if (tp.treatAsChar() || tp.vertRelTo() != 2 || tp.textWrap() != 1) continue;
                                need = Math.max(need, Math.max(0, tp.vertOffset) + tp.outerMargin[2]
                                        + TableRenderer.geometry(ctx, t).rowY.back() + tp.outerMargin[3]);
                                break; // 첫 표만
                            }
                            double room = Lists.back(pages).bodyHeight - notesHeight;
                            // [한글] 저장 위치가 "표 전체 높이 - 저장된 첫 조각 높이 + 위아래 바깥 여백"과 같으면, 저장할 때는 첫 조각이
                            // 쪽 중간에서 시작해 여기보다 짧았던 것이다. 여기서 첫 조각에 더 담은 만큼 마지막 조각이 짧아졌으므로
                            // 그만큼 끌어올린다.
                            // The stored position is explained by a first part shorter than ours (it started lower on
                            // its page when saved): move up by what our first part holds more.
                            if (followsOwner && last.sliceTop > 0 && last.control.kind() == ControlKind.TABLE) {
                                final TableControl t = (TableControl) last.control;
                                final double total = TableRenderer.geometry(ctx, t).rowY.back();
                                final double saved = t.placement.height; // 저장된 첫 조각 높이
                                final double more = last.sliceTop - saved;
                                final double margins = Math.max(0, t.placement.outerMargin[2])
                                        + Math.max(0, t.placement.outerMargin[3]);
                                if (saved < total - 1 && more > 1 && Math.abs(vp[0] - (total - saved + margins)) <= 3
                                        && vp[0] - more >= prevBottom) {
                                    shift -= more;
                                    vp[0] -= more;
                                    if (j[0] == 0) {
                                        paraTop[0] = Math.min(paraTop[0], Math.max(regionTop, vp[0] - ps.spacingBefore));
                                    }
                                    liftedPage = pages.size();
                                    return;
                                }
                            }
                            if (followsOwner && last.sliceTop > 0 && vp[0] > target + 2000 && vp[0] + need > room
                                    && target + need <= room) {
                                shift -= vp[0] - target;
                                vp[0] = target;
                                if (j[0] == 0) {
                                    paraTop[0] = Math.min(paraTop[0], Math.max(regionTop, vp[0] - ps.spacingBefore));
                                }
                            }
                        }
                    };
                    liftAfterSlice.call();
                    afterSlice = false;
                    // A page that so far holds only tables carried over from the previous page: a line of
                    // the paragraph that owns one of them, stored below the others, starts there as stored
                    // and its own table moves below it.
                    LiftAfterSliceFn ownTablesMove = () -> {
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
                    // [한글] 문서 끝의 빈 문단을 저장된 배치가 새 쪽 맨 위에 두었으면(앞 쪽에 자리가 없어서),
                    // 한컴 2024는 그 빈 쪽을 찍는다 (한컴 2020 PDF는 찍지 않았다). 그래서 앞 쪽에 붙이지 않는다.
                    // The empty paragraph that ends the document, stored at the top of a page of its own,
                    // opens that (blank) page in Hancom 2024 (Hancom 2020 printed none).
                    // 한 단 쪽에서 단 나누기 문단은 저장 위치가 0 으로 다시 시작하지만, 쪽에 빈 줄만 있으면
                    // 한컴은 새 쪽을 열지 않고 그 쪽에 둔다 (빈 줄은 아무것도 찍지 않는다).
                    if (!stacked[0] && j[0] == 0 && (para.breakType & 8) != 0 && columnCount == 1 && !parallel
                            && vp[0] >= 0 && vp[0] + BACKWARD_TOLERANCE < prevBottom
                            && !Lists.back(pages).lines.isEmpty() && onlyBlankLinesInColumn()
                            && vp[0] + seg.lineHeight <= Lists.back(pages).bodyHeight - notesHeight
                            && vp[0] + BACKWARD_TOLERANCE >= Lists.back(pages).lines.get(0).y
                            - Lists.back(pages).bodyY) {
                        stacked[0] = true; // (빈 줄보다 위로 올라가는 줄은 제외)
                    }
                    // [한글] 저장 위치가 앞 줄보다 위로 돌아갔지만 겹치는 앞 줄이 모두 빈 문단(아무것도 찍지 않음)이고
                    // 그 빈 줄이 본문 아래로 넘쳤으며, 그 앞 글줄 아래에서 시작해 이 쪽에 들어가면, 한컴은 넘친 빈 줄을
                    // 무시하고 이 쪽의 저장 위치에 둔다.
                    // 새 쪽을 여는 것으로 보면 장 제목 한 줄만 있는 쪽이 생긴다.
                    // A line stored back over blank lines only (they print nothing) that ran past the bottom,
                    // starting below the last text line and fitting on the page, stays at its stored position.
                    if (!stacked[0] && j[0] == 0 && !blankPara[0] && vp[0] > 0 && vp[0] + BACKWARD_TOLERANCE < prevBottom
                            && columnHasContent && columnCount == 1 && !parallel && (para.breakType & 15) == 0
                            && vp[0] + seg.lineHeight <= Lists.back(pages).bodyHeight - notesHeight) {
                        PageLayout pg = Lists.back(pages);
                        boolean overBlankOnly = pg.blocks.isEmpty();
                        boolean any = false;
                        boolean pastBottom = false; // 겹친 빈 줄이 본문 아래로 넘쳤다 (한컴이 그 빈 줄을 무시한 배치)
                        for (int li = pg.lines.size() - 1; overBlankOnly && li >= 0; li--) {
                            PageLayout.Line ln = pg.lines.get(li);
                            if (ln.para == null || ln.noteNumber > 0) {
                                overBlankOnly = false;
                                break;
                            }
                            ArrayList<LineSeg> ls = ctx.lineSegs(ln.para, columnWidth());
                            double top = ln.y - pg.bodyY;
                            double h = ln.seg >= 0 && ln.seg < ls.size() ? ls.get(ln.seg).lineHeight : 0;
                            if (top + h <= vp[0] + BACKWARD_TOLERANCE) break;
                            any = true;
                            boolean blank = ln.para.controls.isEmpty();
                            for (int k2 = 0; k2 < ln.para.text.length(); k2++) {
                                blank = blank && ln.para.text.charAt(k2) <= 32;
                            }
                            if (!blank) overBlankOnly = false;
                            if (top + h > pg.bodyHeight - notesHeight) pastBottom = true;
                        }
                        if (any && overBlankOnly && pastBottom) {
                            stacked[0] = true;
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
                    // [한글] 저장된 위치가 다시 위에서 시작하는(옛 배치에서 새 쪽으로 넘어간) 문단이 글 위아래로
                    // 놓이는 나눌 수 있는 표를 품고 있고, 지금 쪽에 글줄이 있으며 남은 자리가 본문 높이의 10%
                    // 이상이고 그 자리에 표의 제목 행 다음 첫 행까지 들어가면, 한컴 2024는 새 쪽을 열지 않고 표를
                    // 여기서 시작해 나눈다. 옛 버전이 표를 다음 쪽으로 보낸 저장 위치는 따르지 않는다.
                    // A paragraph whose stored position restarts at the top (the stored layout moved it to a
                    // new page) and that holds a splittable table placed above and below text starts here
                    // when the page already has text, at least a tenth of the body is left and the table's
                    // rows past its title rows begin to fit: Hancom 2024 splits the table instead.
                    if (j[0] == 0 && !stacked[0] && columnHasContent
                            && (!Lists.back(pages).lines.isEmpty() || !Lists.back(pages).blocks.isEmpty())
                            && (para.breakType & 13) == 0) {
                        final boolean restarted = vp[0] + BACKWARD_TOLERANCE < prevBottom;
                        final boolean textAbove = !Lists.back(pages).lines.isEmpty();
                        TableControl first = null;
                        boolean savedHere = false;
                        for (Control c : para.controls) {
                            if (c.kind() != ControlKind.TABLE) continue;
                            TableControl t = (TableControl) c;
                            if (t.placement.treatAsChar() || t.placement.vertRelTo() != 2) continue;
                            // [한글] 저장된 줄 위치가 표의 나머지(전체 높이 - 저장된 첫 조각 높이) 바로 아래면, 한컴이 이 쪽에서 표를
                            // 시작해 나눴고 그 줄은 다음 쪽의 나머지 아래에 있는 것이다. 글이 옆으로 흐르는 표는 이때만 여기서
                            // 시작하고, 위아래로 놓이는 표는 남은 자리가 적어도 여기서 시작한다.
                            // A line stored right below the rest of a table whose first part (the stored height) was on this
                            // page: the table starts here, also with text beside it or with little room left.
                            final double rest = TableRenderer.geometry(ctx, t).rowY.back() - t.placement.height;
                            // (나머지가 여러 쪽이면 쪽마다 위아래 바깥 여백과 줄 하나가 안 되는 자리를 비우고 이어진다)
                            // (A rest of several pages leaves the outer margins and less than a line free on each.)
                            final double margins = Math.max(0, t.placement.outerMargin[2])
                                    + Math.max(0, t.placement.outerMargin[3]);
                            final double pagePart = Lists.back(pages).bodyHeight - margins - TableRenderer.headerHeight(ctx, t);
                            final int full = rest > 0 && pagePart > 0 ? (int) (rest / pagePart) : 0;
                            final double below = seg.vertPos - (rest - full * pagePart) - Math.max(0, t.placement.outerMargin[3]);
                            savedHere = t.pageBreak == 2 && rest > 1 && t.placement.vertOffset >= 0 && below > -1
                                    && below <= t.placement.vertOffset + 500 + full * 3000;
                            if (t.placement.textWrap() != 1 && !(t.placement.textWrap() == 0 && savedHere)) continue;
                            if (!textAbove && !savedHere) continue;
                            first = t;
                            break;
                        }
                        // [한글] 앞 문단의 위아래 배치 개체가 앞 줄보다 아래까지 차지하면 남은 자리는 그 개체 아래부터다.
                        // The room left starts below the objects of earlier paragraphs, not just below the last line.
                        // (앞 줄과 개체 사이의 틈은 자리로 치지 않는다: 표가 거기서 시작하면 개체 위로 이어진다)
                        // (the gap above such an object does not count: a table started there would run over the object)
                        final double restOfPage = Math.max(1.0, Lists.back(pages).bodyHeight - prevBottom);
                        double room = Lists.back(pages).bodyHeight - notesHeight
                                - belowFloats(prevBottom, restOfPage, null, false) - seg.lineHeight;
                        // [한글] 저장 위치가 이 쪽 아래쪽이어도, 글이 옆으로 흐르는 표의 나머지 바로 아래면 그 줄은 표가 끝난 뒤의 것이다.
                        // Even without a restart, a line stored right below the rest of a square table comes after that table.
                        if (!restarted) {
                            lineAfterRest[0] = first != null && savedHere && first.placement.textWrap() == 0;
                        } else if (first != null && first.pageBreak != 0
                                && (room > Lists.back(pages).bodyHeight * 0.1 || (savedHere && room > 1000))) {
                            TableGeometry tg = TableRenderer.geometry(ctx, first);
                            double head = TableRenderer.headerHeight(ctx, first);
                            double part = TableRenderer.cut(ctx, first, 0, room - first.placement.vertOffset,
                                    Lists.back(pages).bodyHeight);
                            if (tg.rowY.size() > 1 && ((part > head + 1 && part > tg.rowY.get(1) + 1) || savedHere)) {
                                shift += prevBottom - vp[0];
                                vp[0] = prevBottom;
                                // 표는 앞 줄의 줄 간격과 문단 아래 간격 아래에서 시작한다.
                                // The table starts below the last line's spacing and its paragraph's space after.
                                paraTop[0] = Math.max(vp[0], flow);
                                lineAfterRest[0] = savedHere;
                            }
                        }
                    }
                    // [한글] 이 쪽에서 표 마지막 조각 뒤의 글을 끌어올렸으면(liftAfterSlice), 문단 가운데의 저장된 쪽 나눔은
                    // 끌어올리기 전의 것이다. 남은 줄이 이 쪽에 다 들어가고 다음 문단이 새 쪽에서 시작하면 이 쪽에 이어 놓는다.
                    // Text lifted on this page makes a stored page break inside a paragraph stale: the remaining
                    // lines stay when they all fit and the next paragraph starts a new page.
                    if (j[0] > 0 && !stacked[0] && liftedPage == pages.size() && vp[0] + BACKWARD_TOLERANCE < prevBottom
                            && (nextPara == null || (nextPara.breakType & 5) != 0)) {
                        final double next = prevBottom + Math.max(0, segs.get(j[0] - 1).lineSpacing);
                        final double lastEnd = next + Lists.back(segs).vertPos - seg.vertPos + Lists.back(segs).lineHeight;
                        if (Lists.back(segs).vertPos >= seg.vertPos && lastEnd <= Lists.back(pages).bodyHeight - notesHeight) {
                            shift += next - vp[0];
                            vp[0] = next;
                        }
                    }
                    // [한글] 새 쪽의 첫 글은 쪽 맨 위에 저장된다. 앞 줄보다 위이면서 쪽 가운데보다 아래로 돌아간 자리는 (앞뒤에 떠 있는
                    // 개체도 없는데) 글을 고친 뒤 다시 매기지 않은 값이므로, 앞 글에 이어 놓는다 (한컴 2020 PDF).
                    // The first text of a new page is stored at its top. A place above the line before it yet down in the
                    // page, with no floating object around, was left from before an edit: the text goes on below.
                    if (j[0] == 0 && !stacked[0] && columnCount == 1 && !parallel && (para.breakType & 13) == 0 && pending.isEmpty()
                            && vp[0] + BACKWARD_TOLERANCE < prevBottom && seg.vertPos > Lists.back(pages).bodyHeight * 0.3
                            && plainTextAround(para)) {
                        double next = nextLineY + ps.spacingBefore;
                        if (next + seg.lineHeight > Lists.back(pages).bodyHeight - notesHeight) {
                            nextColumn();
                            next = regionTop + ps.spacingBefore;
                        }
                        shift += next - vp[0];
                        vp[0] = next;
                        paraTop[0] = vp[0] - ps.spacingBefore;
                        shiftedPage = pages.size();
                    }
                    // [한글] 앞 문단이 저장된 자리에 들어가지 않아 이 쪽으로 밀려 왔으면, 저장된 다음 쪽 나눔은 밀리기 전의 것이다. 이 쪽에
                    // 자리가 있으면 이어 놓는다 (issue8947의 한컴 2024 PDF).
                    // Text pushed to this page from where it was stored makes the next stored page break stale: what
                    // follows goes on below it while it fits.
                    if (j[0] == 0 && !stacked[0] && shiftedPage == pages.size() && columnCount == 1
                            && (para.breakType & 13) == 0 && vp[0] + BACKWARD_TOLERANCE < prevBottom) {
                        double next = nextLineY + ps.spacingBefore;
                        if (next + seg.lineHeight <= Lists.back(pages).bodyHeight - notesHeight) {
                            shift += next - vp[0];
                            vp[0] = next;
                            paraTop[0] = vp[0] - ps.spacingBefore;
                        }
                    }
                    // [한글] 이 쪽에 앞 문단의 나뉘지 않은 표 하나만 있고, 저장된 높이는 그 표보다 작다 (저장할 때는 나뉘었다).
                    // This page holds only one undivided table of an earlier paragraph, stored with less than its height.
                    MovedWholeFn movedWhole = (self) -> {
                        PageLayout pg2 = Lists.back(pages);
                        if (!pg2.lines.isEmpty() || pg2.blocks.size() != 1 || columnCount != 1) return false;
                        PageLayout.Block b = pg2.blocks.get(0);
                        if (b.control == null || b.control.kind() != ControlKind.TABLE
                                || b.sliceTop > 0) return false;
                        for (Control c : self.controls) {
                            if (c == b.control) return false;
                        }
                        TableControl t = (TableControl) b.control;
                        double total = TableRenderer.geometry(ctx, t).rowY.back();
                        return (b.sliceBottom < 0 || b.sliceBottom >= total - 1) && t.placement.height < total - 1000;
                    };
                    int guard = 0;
                    ownTablesMove.call();
                    while (vp[0] + BACKWARD_TOLERANCE < prevBottom && columnHasContent && !stacked[0]
                            && guard++ < 1000) {
                        if (j[0] == 0 && nextColumnCovered(para)) newPage();
                        else nextColumn();
                        vp[0] = seg.vertPos + regionTop;
                        if (besideSquareSlices.call()) {
                            stacked[0] = true;
                        }
                        ownTablesMove.call();
                        if (j[0] == 0) {
                            paraTop[0] = Math.max(regionTop, vp[0] - ps.spacingBefore - ownFloatRoom(para,
                                    vp[0] - regionTop));
                        }
                        // 새 쪽에 이어진 표 조각 위에 제목 행이 반복되면 그만큼 저장 위치보다 아래로 밀린다
                        // (위의 같은 규칙과 똑같이 반복된 제목 행 높이를 더해 준다).
                        double carriedHeader = 0;
                        if (Lists.back(pages).lines.isEmpty() && !Lists.back(pages).blocks.isEmpty()) {
                            carriedHeader = Lists.back(Lists.back(pages).blocks).headerHeight;
                        }
                        if (afterSlice && seg.vertPos > 0 && vp[0] < prevBottom
                                && (vp[0] + carriedHeader + 2000 > prevBottom || belowStoredRest.call())) {
                            shift += prevBottom - vp[0];
                            vp[0] = prevBottom;
                        }
                        // [한글] 앞 쪽에서 시작하려던 표가 통째로 이 쪽으로 넘어왔으면, 나뉜 나머지 아래로 저장된 줄은 표 전체 아래로 밀린다
                        // (또 새 쪽을 열지 않는다).
                        // A table that moved to this page as a whole pushes down the line stored below only the rest of it.
                        if (vp[0] > regionTop + 1 && vp[0] + BACKWARD_TOLERANCE < prevBottom
                                && movedWhole.call(para)) {
                            shift += prevBottom - vp[0];
                            vp[0] = prevBottom;
                            if (j[0] == 0) {
                                paraTop[0] = vp[0];
                            }
                        }
                        liftAfterSlice.call();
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
                            if (j[0] == 0) {
                                paraTop[0] = Math.max(paraTop[0], vp[0] - ps.spacingBefore);
                            }
                            if (vp[0] + adv > Lists.back(pages).bodyHeight - notesHeight) {
                                nextColumn();
                                vp[0] = belowFloats(regionTop, adv, para, true);
                                // 그 쪽도 통째로 넘어온 개체로 차 있으면 더 넘긴다. / That page may be full of an object moved there as well.
                                for (int more = 0; more < 100 && vp[0] > regionTop + 1
                                        && vp[0] + adv > Lists.back(pages).bodyHeight - notesHeight; more++) {
                                    columnHasContent = true;
                                    nextColumn();
                                    vp[0] = belowFloats(regionTop, adv, para, true);
                                }
                                shift = vp[0] - seg.vertPos;
                                shiftedPage = pages.size();
                                if (j[0] == 0) {
                                    paraTop[0] = vp[0];
                                }
                            }
                        }
                    }
                    // Stored positions that run on past the bottom of the page (the stored layout never
                    // restarted them) continue at the top of the next page.
                    // (Empty lines stored past the bottom before more text stay on their page, where
                    // they print nothing, as Hancom keeps them; the document's last one still moves.)
                    boolean below = runOn ? vp[0] > Lists.back(pages).bodyHeight + BACKWARD_TOLERANCE
                            : vp[0] >= Lists.back(pages).bodyHeight && ((overflowing.contains(seg) ? 1 : 0) != 0
                            ? !(blankPara[0] && segs.size() == 1 && para != lastPara)
                            : holdsInlineObject(para, seg.textStart, j[0] + 1 < segs.size()
                            ? segs.get(j[0] + 1).textStart : para.text.length()));
                    // 다음 문단의 자리가 그렇게 옛 값이면 쪽 아래로 넘친 이 줄의 자리도 옛 값이다.
                    // With such a stale place in the next paragraph, a line running past the bottom is stale as well.
                    if (!below && j[0] == 0 && !stacked[0] && !blankPara[0] && columnCount == 1 && nextPara != null
                            && !nextPara.lineSegs.isEmpty()
                            && vp[0] + seg.lineHeight > Lists.back(pages).bodyHeight - notesHeight + BACKWARD_TOLERANCE
                            && plainTextAround(nextPara) && (nextPara.breakType & 13) == 0
                            && nextPara.lineSegs.get(0).vertPos + BACKWARD_TOLERANCE < seg.vertPos
                            && nextPara.lineSegs.get(0).vertPos > Lists.back(pages).bodyHeight * 0.3) {
                        below = true;
                    }
                    // [한글] 쪽 아래 끝을 넘는 글 줄 다음 줄이 새 쪽 맨 위에서 이 줄 한 줄 몫(줄 높이 + 줄 간격)만큼
                    // 아래에 저장돼 있으면, 저장한 쪽 나눔은 이 줄을 이미 다음 쪽 맨 위에 둔 것이다 (이 줄 자리만
                    // 옛 값으로 남음). 한컴 2024도 이 줄을 다음 쪽으로 넘긴다.
                    // A text line running past the bottom whose next line is stored one line pitch below
                    // the top of the page was moved to the top of that page by the stored layout.
                    if (!below && !stacked[0] && !blankPara[0] && columnHasContent && j[0] + 1 < segs.size() && seg.lineHeight > 0
                            && vp[0] + seg.lineHeight > Lists.back(pages).bodyHeight - notesHeight + BACKWARD_TOLERANCE) {
                        LineSeg nx = segs.get(j[0] + 1);
                        int pitch = seg.lineHeight + Math.max(0, seg.lineSpacing);
                        if (nx.vertPos < seg.vertPos && Math.abs(nx.vertPos - pitch) <= 2) {
                            nextColumn();
                            // 다음 줄들은 저장된 (새 쪽 기준) 위치 그대로 / later lines keep their stored positions
                            shift = regionTop;
                            vp[0] = regionTop;
                            if (j[0] == 0) {
                                paraTop[0] = regionTop;
                            }
                        }
                    }
                    if (below && columnHasContent && !stacked[0]) {
                        nextColumn();
                        shift = regionTop - seg.vertPos + (j[0] == 0 ? ps.spacingBefore : 0);
                        shiftedPage = pages.size();
                        vp[0] = seg.vertPos + shift;
                        if (j[0] == 0) {
                            paraTop[0] = regionTop;
                        }
                    }
                }
                if (j[0] == 0) {
                    anchorPage = pages.size() - 1;
                    anchorX = columnX();
                }
                if (!controlsApplied) {
                    applyPageControls(para, 0);
                    controlsApplied = true;
                }
                PageLayout.Line line = new PageLayout.Line();
                line.para = para;
                line.seg = j[0];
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
                int to = j[0] + 1 < segs.size() ? segs.get(j[0] + 1).textStart : para.text.length();
                collectNotes(para, from, to);
                // Floating objects go with the first line, before later lines can move to another page
                // (a table split from here must continue on the very next page).
                if (j[0] == 0 && !floatsPlaced) {
                    // A paragraph that starts beside an earlier object placed above and below text
                    // starts below it (its stored line shows where), so its own objects go there too.
                    if (anchorPage == pages.size() - 1) {
                        double below = belowFloats(paraTop[0], 1, null, false);
                        if (below > paraTop[0]) {
                            paraTop[0] = Math.max(paraTop[0], Math.min(below, vp[0]));
                        }
                    }
                    // [한글] 표 하나만 품은 문단의 다음 문단이 표 높이와 위아래 바깥 여백만큼만 아래에 저장돼 있으면, 한컴은 표의 세로
                    // 위치를 쓰지 않고 문단 맨 위에 놓은 것이다 (세로 위치를 쓴 배치에서는 그만큼 더 아래에 저장된다).
                    // When the next paragraph is stored below by just the table's height and margins, the stored
                    // layout put the table at the paragraph's top without its vertical offset.
                    if (!flowed && !synth) paraTop[0] -= unusedTableOffset(para);
                    // [한글] '쪽 영역 안으로 제한'하지 않은 위아래 배치 개체에 밀린 첫 줄이 다음 쪽 맨 위에 저장돼 있고 그 위에 개체 자리가
                    // 없으면, 개체는 문단이 시작하던 앞 쪽 자리에 남는다 (보도자료 로고 상자의 한컴 2022 PDF).
                    // An object above and below text that is not kept inside the page pushed the first line to the next
                    // page: stored at the top there with no room for the object, the object stays where the paragraph began.
                    if (!flowed && !synth && columnCount == 1 && anchorPage == startPage + 1
                            && startTop < pages.get(startPage).bodyHeight && (para.breakType & 5) == 0
                            && leavesFloatsBehind(para, seg, startTop)) {
                        placeFloats(para, startPage, pages.get(startPage).bodyY + startTop, anchorX, 0);
                    } else {
                        placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop[0], anchorX, 0);
                    }
                    // A table set in the line as a character goes below the paragraph's own object
                    // placed above and below text (the stored line may sit on top of it); when it no
                    // longer fits there it moves to the next page (on pages of one column).
                    boolean inlineTable = false;
                    for (Control c : para.controls) {
                        ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
                        inlineTable = inlineTable || (c.kind() == ControlKind.TABLE && pl != null
                                && pl.treatAsChar());
                    }
                    if (!flowed && !synth && inlineTable && columnCount == 1 && anchorPage == pages.size() - 1) {
                        double pushed = belowFloats(vp[0], advance, null, false);
                        if (pushed > vp[0] + 1) {
                            PageLayout.Line moved = Lists.back(Lists.back(pages).lines).copy();
                            if (pushed + advance > Lists.back(pages).bodyHeight - notesHeight) {
                                Lists.back(pages).lines.remove(Lists.back(pages).lines.size() - 1);
                                nextColumn();
                                pushed = belowFloats(0, advance, null, false);
                                // [한글] 그 쪽도 이 문단의 다른 표가 채웠으면 다음 쪽으로 더 간다 (44529의 한컴 2020 PDF: 표 셋이 세 쪽).
                                // Another table of the paragraph may fill that page too: then it goes on further.
                                for (int tries = 0; tries < 8 && pushed > 1
                                        && pushed + advance > Lists.back(pages).bodyHeight - notesHeight; tries++) {
                                    nextColumn();
                                    pushed = belowFloats(0, advance, null, false);
                                }
                                moved.x = columnX();
                                moved.width = columnWidth();
                                Lists.back(pages).lines.add(moved);
                                columnHasContent = true;
                                shift = pushed - seg.vertPos;
                                shiftedPage = pages.size();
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
                    // [한글] 이 문단의 위아래 배치 표가 이 쪽에서 끝나지 않고 다음 쪽으로 이어지는데, 이 줄(글이 있는
                    // 줄)이 그 표 위치보다 아래에 저장돼 있으면, 줄은 표의 마지막 조각 바로 아래로 간다. 저장된
                    // 자리(첫 조각 아래)에 두면 표 조각과 겹친다. 한컴 2024는 표가 끝난 뒤에 그린다. (한 단 쪽만)
                    // A text line of the paragraph whose own table continues on the next page, stored below
                    // the table's top, follows the table's last part (pages of one column).
                    // (줄의 첫 글자가 개체이고 그 뒤에 글이 있는 줄만: 글 뒤에 묶인 표는 줄이 표 앞에 온다)
                    boolean textLine = false;
                    boolean objectFirst = false;
                    boolean seen = false;
                    for (int t = seg.textStart; t < to && t < para.text.length(); t++) {
                        char ch = para.text.charAt(t);
                        if (ch <= 32) continue;
                        if (!seen) objectFirst = ch == Document.OBJECT_CHAR;
                        seen = true;
                        textLine = textLine || ch != Document.OBJECT_CHAR;
                    }
                    textLine = textLine && objectFirst;
                    // (이 쪽에 이 문단 표의 첫 조각이 실제로 놓였을 때만: 통째로 다음 쪽으로 밀린 표는 해당하지 않는다)
                    boolean startedHere = false;
                    // [한글] 저장된 줄 위치가 표의 나머지 바로 아래였으면(위의 savedHere) 글이 없는 줄도 표가 끝난 뒤의 저장 위치에 둔다.
                    // A line stored below the rest of its table goes there, also when it holds nothing but the table.
                    if (j[0] == 0 && lineAfterRest[0]) textLine = true;
                    if (textLine && (splitAnchor == para || lineAfterRest[0])) {
                        for (PageLayout.Block b : Lists.back(pages).blocks) {
                            boolean own = false;
                            for (Control c : para.controls) {
                                own = own || c == b.control;
                            }
                            if (own && b.sliceBottom > b.sliceTop + 1) {
                                for (Pending p : pending) {
                                    startedHere = startedHere || p.table == b.control;
                                }
                            }
                        }
                    }
                    // (개체가 하나인 문단만: 표가 여럿 쌓인 문단은 줄을 저장된 대로 둔다)
                    int objectCount = 0;
                    for (Control c : para.controls) {
                        objectCount += Document.isObjectKind(c.kind()) ? 1 : 0;
                    }
                    textLine = textLine && startedHere && objectCount == 1;
                    if ((splitAnchor == para || lineAfterRest[0]) && textLine && columnCount == 1
                            && anchorPage == pages.size() - 1
                            && (vp[0] >= splitTop || (j[0] == 0 && lineAfterRest[0])) && !Lists.back(pages).lines.isEmpty()) {
                        PageLayout.Line moved = Lists.back(Lists.back(pages).lines);
                        Lists.back(pages).lines.remove(Lists.back(pages).lines.size() - 1);
                        int guard = 0;
                        while (ownPending(para) && guard++ < 1000) {
                            nextColumn();
                        }
                        splitAnchor = null;
                        double pushed = belowFloats(0, advance, null, false);
                        if (j[0] == 0 && lineAfterRest[0]) pushed = Math.max(pushed, (double) seg.vertPos);
                        moved.x = columnX();
                        moved.width = columnWidth();
                        moved.y = Lists.back(pages).bodyY + pushed;
                        Lists.back(pages).lines.add(moved);
                        columnHasContent = true;
                        shift = pushed - seg.vertPos;
                        vp[0] = pushed;
                        prevTop = vp[0];
                        prevBottom = vp[0] + advance + Math.min(0, seg.lineSpacing);
                        nextLineY = prevBottom + Math.max(0, seg.lineSpacing);
                    }
                }
                if (j[0] > 0 && !floatsEarly) {
                    placeFloats(para, pages.size() - 1, Lists.back(pages).bodyY + vp[0], columnX(), j[0]);
                }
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
            placeFloats(para, anchorPage, pages.get(anchorPage).bodyY + paraTop[0], anchorX, -1);
        }
    }

    private double ownFloatRoom(Paragraph para, double room) {
        // Room the stored layout left above a paragraph's first line for its own objects placed
        // above and below text (they go above the line, at the top of the page).
        // [한글] 개체마다 따로 본다. 한 문단에 위아래 배치 개체가 여럿이면(앞 표는 이 쪽, 뒤 표는 다음
        // 쪽 등) 가장 큰 개체만 보면 저장된 첫 줄 위의 빈 자리가 어느 개체 몫인지 놓친다.
        // Each object on its own: with several, the room above the line may belong to one of them.
        // (Up to 2000 more than the object: the line spacing and paragraph spacing stored with it.)
        double best = 0;
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
            double extent = (double) (pl.vertOffset + pl.outerMargin[2] + pl.height + pl.outerMargin[3]);
            if (extent > 0 && room >= extent - 100 && room <= extent + 2000) {
                best = Math.max(best, extent);
            }
            // [한글] 위나 아래에 캡션이 달린 개체는 캡션 높이만큼 자리를 더 차지한다 (prism-1140100 65쪽의 한컴 2024 PDF).
            // A caption above or below the object takes its room as well.
            Caption cap = c.caption;
            if (cap.list < 0 || cap.list >= c.lists.size() || cap.side < 2) continue;
            double whole = extent + cap.gap + ParagraphRenderer.listHeight(ctx, c.lists.get(cap.list), pl.width);
            if (extent > 0 && room >= whole - 600 && room <= whole + 2000) {
                best = Math.max(best, whole);
            }
        }
        return best;
    }

    /** [한글] 이 문단이 품은 표가 다음 쪽으로 이어지는지. Whether a table of the paragraph continues on the next page. */
    private boolean tableGoesOn(Paragraph para) {
        for (Pending w : pending) {
            if (w.sliceTop <= 0) continue;
            for (Control c : para.controls) {
                if (c == w.table) return true;
            }
        }
        return false;
    }

    /** [한글] 빈칸과 줄바꿈뿐인 글인가. / Whether the text holds only spaces and line breaks. */
    private static boolean onlySpaces(String text) {
        for (int i = 0; i < text.length(); i++) {
            if (text.charAt(i) != ' ' && text.charAt(i) != '\n') return false;
        }
        return true;
    }

    /**
     * [한글] 이 문단과 앞 문단들(12개까지)에 개체가 하나도 없는지. 앞 문단의 개체가 새 쪽 위쪽을 차지하면 글이 쪽 가운데에서 시작할 수 있다.
     * Whether this paragraph and up to 12 before it hold no object: one could fill the top of the new page.
     */
    private boolean plainTextAround(Paragraph para) {
        if (sectionParas == null || sectionParas.isEmpty() || para == sectionParas.get(0)) return false;
        int at = sectionParas.size() - 1;
        while (at >= 0 && sectionParas.get(at) != para) at--;
        if (at < 0) return false;
        for (int k = Math.max(0, at - 12); k <= at; k++) {
            for (Control c : sectionParas.get(k).controls) {
                if (Document.isObjectKind(c.kind())) return false;
            }
        }
        return true;
    }

    /** Whether the first line, stored at the top of the next page, left its objects where the paragraph began. */
    private boolean leavesFloatsBehind(Paragraph para, LineSeg first, double startTop) {
        boolean any = false;
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar()) continue;
            if (pl.textWrap() != 1 || pl.vertRelTo() != 2 || pl.vertAlign() != 0 || pl.flowWithText() || pl.vertOffset < 0) {
                return false;
            }
            final double extent = pl.vertOffset + pl.outerMargin[2] + pl.height + pl.outerMargin[3];
            if (first.vertPos + 100 >= extent) return false;
            // [한글] 다음 문단이 개체 아래에 저장돼 있으면 개체도 새 쪽에 있다. 이 문단의 줄 바로 아래에서 이어지는 문단은 그렇지 않다.
            // The next paragraph stored below the object means the object is on the new page too, but not when it
            // just follows this paragraph's own line.
            if (nextPara != null && !nextPara.lineSegs.isEmpty() && nextPara.lineSegs.get(0).vertPos >= pl.height
                    && nextPara.lineSegs.get(0).vertPos > first.vertPos + first.lineHeight
                            + Math.max(0, first.lineSpacing) + 2000) {
                return false;
            }
            if (startTop + pl.vertOffset >= Lists.back(pages).bodyHeight) return false;
            any = true;
        }
        return any;
    }

    private double unusedTableOffset(Paragraph para) {
        if (sectionParas == null || sectionParas.isEmpty() || paraIndex < 0 || paraIndex >= sectionParas.size() - 1
                || sectionParas.get(paraIndex) != para || para.lineSegs.size() != 1 || para.lineSegs.get(0).segmentWidth != 0
                || !anchorOnlyPara(para)) {
            return 0;
        }
        Paragraph next = sectionParas.get(paraIndex + 1);
        if (next.lineSegs.isEmpty() || ctx.synthesized(next) || ctx.paraShape(next.paraShapeId).spacingBefore != 0) return 0;
        ObjectPlacement table = null;
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (table != null || pl == null || c.kind() != ControlKind.TABLE) return 0;
            table = pl;
        }
        if (table == null || table.treatAsChar() || table.textWrap() != 1 || table.vertRelTo() != 2 || table.vertOffset <= 0) {
            return 0;
        }
        int extent = table.height + table.outerMargin[2] + table.outerMargin[3];
        int stored = next.lineSegs.get(0).vertPos - para.lineSegs.get(0).vertPos;
        return Math.abs(stored - extent) <= 2 ? table.vertOffset : 0;
    }

    // [한글] 쪽 아래에 고정된 위아래 배치 개체(결재란 표 등)의 위 끝 (본문 기준, 위아래 바깥 여백 포함). 없으면 아주 큰 값.
    // 이 개체를 품은 줄이 줄 간격까지 그 위에 들어가지 않으면 한컴은 문단과 개체를 다음 쪽으로 넘긴다 (한컴이 저장한 줄 위치 80여
    // 개 문서에서 확인: 남은 자리 1916은 넘기고 2716은 남김, 줄 높이와 간격은 1920).
    // Top, in the body, of an object with text above and below fixed to the bottom of the page. A line that does
    // not fit above it with its spacing goes to the next page together with the object.
    private double bottomTableTop(Paragraph para) {
        if (columnCount != 1 || parallel) return 1e18;
        PageLayout page = Lists.back(pages);
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar() || pl.textWrap() != 1 || pl.vertAlign() != 2 || pl.vertRelTo() > 1) {
                continue;
            }
            double end = pl.vertRelTo() == 1 ? page.bodyHeight : page.pageDef.paperHeight() - page.bodyY;
            return end - pl.vertOffset - pl.height - pl.outerMargin[2] - pl.outerMargin[3];
        }
        return 1e18;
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

    private boolean onlyBlankLinesInColumn() {
        // 한 단 쪽에서 단 나누기 앞에 빈 줄만 있으면 한컴은 새 쪽을 열지 않는다 (빈 줄은 아무것도 찍지 않음).
        PageLayout pg = Lists.back(pages);
        if (!pg.blocks.isEmpty()) return false;
        for (PageLayout.Line l : pg.lines) {
            if (l.para == null || l.noteNumber > 0) return false;
            if (!l.para.controls.isEmpty()) return false;
            for (int k = 0; k < l.para.text.length(); k++) {
                char c = l.para.text.charAt(k);
                if (c > 32) return false;
            }
        }
        return true;
    }

    /** The paragraph holds only objects placed above and below text (and blanks). */
    // [한글] 이 문단의 나뉘는 표의 저장된 첫 조각이 top 에서 쪽 끝까지와 맞는지 (저장된 줄은 마지막 조각 아래 자리일 때).
    // Whether the stored first part of the paragraph's split table fills the page from `top`.
    private boolean splitPartFrom(Paragraph para, double top, double storedTop) {
        TableControl table = null;
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            if (table != null || c.kind() != ControlKind.TABLE) return false;
            table = (TableControl) c;
        }
        if (table == null) return false;
        ObjectPlacement pl = table.placement;
        if (table.pageBreak == 0 || pl.treatAsChar() || pl.textWrap() != 1 || pl.vertRelTo() != 2
                || pl.vertOffset != 0 || pl.height <= 0) {
            return false;
        }
        if (TableRenderer.geometry(ctx, table).rowY.back() < pl.height + 1000.0) return false;
        PageLayout page = Lists.back(pages);
        double extent = pl.outerMargin[2] + pl.height + pl.outerMargin[3];
        double left = page.bodyHeight - notesHeight - top - extent;
        return left >= -1 && left <= 3000 && storedTop + extent > page.bodyHeight + 3000 && belowFloats(top, 1, null,
                false) <= top + 1;
    }

    private boolean anchorOnlyPara(Paragraph para) {
        boolean anchorOnly = false;
        for (Control c : para.controls) {
            ObjectPlacement pl = Document.isObjectKind(c.kind()) ? LineLayout.placementOf(c) : null;
            if (pl != null && !pl.treatAsChar() && pl.textWrap() == 1) {
                anchorOnly = true;
            }
            // [한글] 어울림 개체라도 단 폭을 거의 다 차지해 옆에 글이 못 오면 위아래 배치와 같다.
            // A square-wrapped object that leaves no room beside it acts as one placed above and below.
            if (pl != null && !pl.treatAsChar() && pl.textWrap() == 0 && c.kind() == ControlKind.TABLE
                    && pl.width >= columnWidth() * 0.9) {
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
                    h = b.sliceBottom >= 0 ? Math.min(b.sliceBottom, TableRenderer.tailBottom(ctx, table, b.sliceTop, b.carry, b.used))
                            - b.sliceTop + b.headerHeight : TableRenderer.geometry(ctx, table).rowY.back();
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
            rule.length = shape.separatorLength(width);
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
        // [한글] 쪽이나 종이 기준으로 놓인 개체는 그 개체가 적힌 줄이 다음 쪽에 있으면 다음 쪽에 놓인다.
        // An object placed from the page or the paper goes to the page of the line that holds its anchor.
        final boolean fromPage = pl != null && (pl.vertRelTo() == 0 || pl.vertRelTo() == 1);
        if (pl == null || !(fromPage || (pl.textWrap() >= 1 && pl.vertRelTo() == 2))) return 0;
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
                if (!fromPage) return line;
                for (int j = line; j > 0; j--) {
                    if (segs.get(j).vertPos < segs.get(j - 1).vertPos) return line;
                }
                return 0;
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
     * [한글] 한 문단에 붙은 위아래 배치 표가 둘 이상이고, 저장된 첫 줄이 문단 맨 위에서 그 표들의 높이와 바깥 여백을 모두
     * 더한 만큼 아래에 있으면 한컴은 표를 차례로 쌓아 놓은 것이다. '서로 겹침 허용'이 켜져 있어도 겹치지 않는다.
     * Two or more top-and-bottom tables of one paragraph whose stored first line sits below all their
     * heights and margins were stacked by Hancom, even when they are allowed to overlap.
     */
    private boolean ownTablesStoredStacked(Paragraph para, double paraTop) {
        if (para.lineSegs.isEmpty() || ctx.synthesized(para)) return false;
        int count = 0;
        double sum = 0;
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar() || pl.textWrap() != 1 || pl.vertRelTo() != 2) continue;
            if (c.kind() != ControlKind.TABLE) return false;
            count++;
            sum += (double) pl.height + pl.outerMargin[2] + pl.outerMargin[3];
        }
        return count > 1 && para.lineSegs.get(0).vertPos + shift - paraTop >= sum - 2;
    }

    /**
     * Places the floating objects of `para` whose anchor is in line `line` (-1: all of them).
     * Objects above and below text anchored after the first line go with their own line;
     * the others go with the first.
     */
    private void placeFloats(Paragraph para, int pageIndex, double paraTop, double colX, int line) {
        int firstOwn = pages.get(pageIndex).blocks.size();
        final boolean storedStack = ownTablesStoredStacked(para, paraTop - pages.get(pageIndex).bodyY);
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
            ParaShape shape = ctx.paraShape(para.paraShapeId);
            // [한글] 글 앞·글 뒤 개체의 문단 기준 세로 위치는 같은 문단의 위아래 배치 개체에 밀려 내려간 첫 줄에서 잰다.
            // An object in front of or behind text is placed from the paragraph's first line, which the
            // paragraph's own top-and-bottom objects push down.
            double refTop = paraTop;
            if (pl.vertRelTo() == 2 && (pl.textWrap() == 2 || pl.textWrap() == 3)) {
                for (Control d : para.controls) {
                    ObjectPlacement dp = LineLayout.placementOf(d);
                    if (dp == null || dp.treatAsChar() || dp.textWrap() != 1 || dp.vertRelTo() != 2 || dp.vertOffset > 0) continue;
                    final double below = paraTop + dp.outerMargin[2] + blockHeight(d, dp) + dp.outerMargin[3];
                    if (below < page.bodyY + page.bodyHeight) refTop = Math.max(refTop, below);
                }
            }
            ObjectRenderer.floatPosition(ctx, pl, refTop, colX, columnWidth(), x, y, shape.leftMargin,
                    shape.rightMargin);
            // [한글] 쪽(본문) 기준으로 위에 맞춘 표는 문단 기준 표처럼 위 바깥 여백만큼 내려 놓인다 (종이 기준은 그대로).
            // A table placed from the top of the body stays its top outer margin below, as one placed from its
            // paragraph does (not one placed from the paper's edge).
            if (c.kind() == ControlKind.TABLE && pl.vertRelTo() == 1 && pl.vertAlign() == 0) y[0] += pl.outerMargin[2];
            // [한글] 쪽이나 종이의 왼쪽 위에서 잰 어울림 그림과 도형은 바깥 여백만큼 안쪽에 놓인다 (한컴 2024 PDF: 여백 852 인
            // 그림이 8.5pt 오른쪽 아래).
            // A picture or shape with text around it, placed from the page or the paper, stays its outer margin inside.
            if (c.kind() != ControlKind.TABLE && pl.textWrap() == 0) {
                if (pl.vertRelTo() <= 1 && pl.vertAlign() == 0) y[0] += Math.max(0, pl.outerMargin[2]);
                if (pl.horzRelTo() <= 1 && pl.horzAlign() == 0) x[0] += Math.max(0, pl.outerMargin[0]);
            }
            // [한글] 쪽 영역 안으로 제한한 위아래 배치·어울림 표는 세로 위치가 음수여도 문단 맨 위보다 올라가지 않는다.
            // A table kept inside the page, with text around it or above and below, never rises above its paragraph's top.
            if (c.kind() == ControlKind.TABLE && pl.textWrap() <= 1 && pl.vertRelTo() == 2 && pl.flowWithText()
                    && pl.vertOffset < 0) {
                y[0] -= pl.vertOffset;
            }
            // [한글] 쪽 아래에 맞춘 표는 아래 바깥 여백만큼 올라간다. 그 표가 앵커 줄까지 덮으면 한컴은 그 표만 다음 쪽의 같은
            // 자리로 넘긴다 (issue8864의 한컴 2020 PDF).
            // A table placed from the bottom of the body stays its bottom outer margin above; one that would cover
            // its own paragraph's line goes alone to the same place on the next page.
            if (c.kind() == ControlKind.TABLE && pl.vertRelTo() == 1 && pl.vertAlign() == 2) {
                y[0] -= Math.max(0, pl.outerMargin[3]);
                if (pl.textWrap() == 1 && columnCount == 1 && !parallel && pageIndex + 1 == pages.size()
                        && y[0] - pl.outerMargin[2] + 1 < paraTop && paraTop > page.bodyY + 1) {
                    PendingObject o = new PendingObject();
                    o.control = c;
                    o.x = x[0];
                    o.y = y[0];
                    o.zOrder = pl.zOrder;
                    pendingObjects.add(o);
                    continue;
                }
            }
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
            boolean afterSplit = false; // below a table of an earlier paragraph that continues on the next page
            boolean belowSplit = false; // stacked below an object of the paragraph that continues on the next page
            final boolean ownStack = storedStack && wrap == 1 && pl.vertRelTo() == 2;
            if (ownStack || ((wrap == 0 || wrap == 1) && pl.vertRelTo() == 2 && pl.flowWithText() && !pl.allowOverlap())) {
                double w = pl.width;
                double h = blockHeight(c, pl);
                final double startY = y[0];
                // [한글] 앞 문단의 개체까지 피해 내린 자리가 쪽에 안 들어가면, 전처럼 이 문단의 개체만 피한다
                // (쪽을 넘기는 일은 문단 차례를 따르는 다른 규칙에 맡긴다).
                // When avoiding earlier paragraphs' objects would push this one off the page, only
                // the paragraph's own objects are avoided, as before.
                for (int round = 0; round < 2; round++) {
                final boolean earlier = round == 0;
                y[0] = startY;
                stackedDown = false;
                belowSplit = false;
                boolean pushedByEarlier = false;
                for (int pass = 0; pass < 16; pass++) {
                    boolean moved = false;
                    for (int bi = earlier ? 0 : firstOwn; bi < page.blocks.size(); bi++) {
                        PageLayout.Block o = page.blocks.get(bi);
                        if (o.control == null) continue;
                        ObjectPlacement op = LineLayout.placementOf(o.control);
                        if (op == null || op.vertRelTo() != 2) continue;
                        if ((op.allowOverlap() || !op.flowWithText()) && !(ownStack && bi >= firstOwn)) continue;
                        int ow = op.textWrap();
                        if (ow != 0 && ow != 1) continue;
                        double oh = o.sliceBottom >= 0 ? o.sliceBottom - o.sliceTop + o.headerHeight
                                : blockHeight(o.control, op);
                        // [한글] 앞 문단의 개체는 이 문단 맨 위 아래에서 시작하는 것만 본다 (앞 문단 개체가
                        // 이 문단보다 아래에 놓였으면 한컴은 이 문단의 개체를 그 아래로 민다).
                        // Objects of earlier paragraphs count only when they start below this paragraph's top.
                        if (bi < firstOwn && o.y <= paraTop + 1) continue;
                        boolean across = x[0] - pl.outerMargin[0] < o.x + op.width + op.outerMargin[1]
                                && o.x - op.outerMargin[0] < x[0] + w + pl.outerMargin[1];
                        boolean down = y[0] - pl.outerMargin[2] < o.y + oh + op.outerMargin[3]
                                && o.y - op.outerMargin[2] < y[0] + h + pl.outerMargin[3];
                        if (across && down) {
                            y[0] = o.y + oh + op.outerMargin[3] + pl.outerMargin[2];
                            moved = true;
                            stackedDown = true;
                            if (bi < firstOwn) {
                                pushedByEarlier = true;
                            }
                            if (o.sliceBottom >= 0 && o.control.kind() == ControlKind.TABLE
                                    && o.sliceBottom < TableRenderer.geometry(ctx,
                                    (TableControl) o.control).rowY.back() - 1) {
                                belowSplit = true;
                            }
                        }
                    }
                    if (!moved) break;
                }
                if (!pushedByEarlier || y[0] + h + pl.outerMargin[3] <= bottom + 1) break;
                // [한글] 앞 문단의 표가 이 쪽에서 끝나지 않고 다음 쪽으로 이어지면, 그 표와 겹쳐 놓지 않고 앞 표가 끝난 뒤에
                // 놓는다. 앞 표가 끝난 쪽의 남은 자리에 통째로 들어가지 않으면 그다음 쪽에서 시작한다.
                // Under an earlier paragraph's table that continues on the next page, this one follows that table's last
                // part instead of being drawn over it, or starts on the page after when it does not fit whole there.
                if (pushedByEarlier && belowSplit && c.kind() == ControlKind.TABLE) {
                    afterSplit = true;
                    break;
                }
                }
                b.y = y[0];
            }
            // [한글] 같은 문단의 앞 표가 이 쪽에서 끝나지 않고 다음 쪽으로 이어지면, 그 아래에 쌓일 표는
            // 앞 표가 끝난 뒤에 온다. 이 쪽 바닥(앞 표 조각 바로 아래)에 놓아 두 표가 나란히 이어지게
            // 하지 않고, 앞 표의 남은 조각 다음 차례로 기다리게 한다.
            // A table stacked below a table of the same paragraph that continues on the next page
            // follows that table's last part instead of starting beside its continuation.
            if (belowSplit && c.kind() == ControlKind.TABLE) {
                Pending p = new Pending();
                p.table = (TableControl) c;
                p.x = x[0];
                p.sliceTop = 0;
                p.zOrder = b.zOrder;
                p.ownPage = afterSplit;
                if (columnCount > 1 && !parallel && pl.width <= columnWidth() + 300) {
                    p.columnOffset = x[0] - colX;
                }
                pending.add(p);
                continue;
            }
            if (c.kind() == ControlKind.TABLE) {
                TableControl table = (TableControl) c;
                double height = TableRenderer.geometry(ctx, table).rowY.back(); // rows may have grown
                // Tables kept inside the page split across pages, even in front of or behind text.
                // 저장된 높이가 표보다 한참 작으면 한컴이 첫 쪽 조각의 높이를 적어 둔 것이니 그런 표도 나눈다 (한컴 2020 PDF).
                // So does one stored with much less than its height: that is its first part.
                boolean splits = wrap == 0 || wrap == 1 || pl.flowWithText()
                        || (table.pageBreak == 2 && pl.height > 0 && pl.height < height - 2000 && y[0] + height > bottom);
                // [한글] '셀 단위로 나눔' 표가 '쪽 영역 안으로 제한'하지 않고 아래로 내려 놓여(세로 오프셋) 여러 쪽에 걸치고, 저장된 첫 조각이
                // 내리지 않아야만 들어가면 문단 맨 위에서 시작한다 (한컴 2020 PDF: 39pt 내려 놓은 여러 쪽짜리 표).
                // A table that splits between cells only, is not kept inside the page body and runs over several pages
                // gives up its offset down when its stored first part fits only without it.
                if (!pl.flowWithText() && table.pageBreak == 1 && wrap <= 1 && pl.vertRelTo() == 2 && pl.vertAlign() == 0 && columnCount == 1
                        && pl.vertOffset > 0 && height > page.bodyHeight && y[0] - pl.vertOffset >= page.bodyY
                        && pl.height > 0 && pl.height < height - 1 && y[0] + pl.height > bottom + 1
                        && y[0] - pl.vertOffset + pl.height <= bottom + 1) {
                    y[0] -= pl.vertOffset;
                    b.y = y[0];
                }
                // The outer margin below the table may hang past the bottom of the body.
                // A table whose stored object height fits stays whole when its rows came out a little
                // taller.
                double fitHeight = height;
                // [한글] 저장된 높이가 남은 자리에서 아래 바깥 여백과 1pt를 뺀 값과 같으면 표 전체가 아니라 첫 쪽에 넣은 조각의
                // 높이다. 한컴이 이 쪽에서 나눠 저장한 표이므로 통째로 두지 않는다.
                // A stored height equal to the room for a first part (less the outer margin and 1 pt) is that part's
                // height: Hancom split the table here.
                // (행 안에서 나뉘고 다음 쪽으로 넘어갈 줄이 있을 때만; 빈 자리만 넘치면 전처럼 통째로 둔다.)
                // (Only when the cut is inside a row and leaves a line for the next page.)
                boolean savedPart = false;
                final double partRoom = bottom - y[0] - Math.max(0, pl.outerMargin[3]);
                // 1pt를 빼지 않은 값으로 저장한 표도 있다. Some are stored without the 1 pt taken off.
                if (table.pageBreak == 2 && pl.height < height - 1
                        && (Math.abs(partRoom - FIRST_PART_ROW_GAP - pl.height) <= 3 || Math.abs(partRoom - pl.height) <= 3)) {
                    final DoubleList ry = TableRenderer.geometry(ctx, table).rowY;
                    final double at = TableRenderer.cut(ctx, table, 0, partRoom, page.bodyHeight);
                    boolean onRow = false;
                    for (int k = 0; k < ry.size(); k++) {
                        if (Math.abs(ry.get(k) - at) <= 1) onRow = true;
                    }
                    savedPart = !onRow && at < partRoom - FIRST_PART_ROW_GAP - 1;
                }
                if (pl.height > 0 && height > pl.height && height - pl.height < 1000 && !savedPart) {
                    fitHeight = pl.height;
                }
                // [한글] 표는 아래 바깥 여백까지 본문 아래로 넘쳐도 이 쪽에 둔다. 다만 나뉜 채 저장된 표(저장 높이 < 전체 높이)는
                // 한컴이 나눈 것이므로 아래 바깥 여백까지 들어가야 통째로 둔다.
                // A table may reach below the body by its bottom margin, but one stored split has to fit with that margin.
                final boolean storedSplit = table.pageBreak != 0 && fitHeight == height && pl.height > 0 && pl.height < height - 1;
                final double slack = storedSplit ? 1 - Math.max(0, pl.outerMargin[3]) : Math.max(1, pl.outerMargin[3]);
                // [한글] 쪽에서 나누지 않고 '쪽 영역 안으로 제한'도 하지 않은 표는 본문 아래로 넘쳐도 종이 안이면 그 자리에 둔다
                // (한컴 2020 PDF: 본문 끝을 43pt 넘긴 신청서 표).
                // A table that neither splits nor is kept inside the page body stays where it is, past the bottom of the
                // body, as long as the paper holds it.
                final boolean hangs = table.pageBreak == 0 && !pl.flowWithText() && columnCount == 1
                        && y[0] + fitHeight <= page.pageDef.paperHeight();
                final boolean over = splits && !hangs && pl.vertRelTo() == 2 && y[0] + fitHeight > bottom + slack;
                if (over && planCells(table, page, y[0])) {
                    // [한글] 나란한 칸이 저마다 여러 쪽짜리 표를 품으면 칸마다 따로 쪽을 나눈다 (CellPager).
                    // Side-by-side cells holding tables of several pages are split cell by cell.
                    height = TableRenderer.geometry(ctx, table).rowY.back();
                    b.sliceTop = 0;
                    b.sliceBottom = CellPager.partEnd(ctx, table, 0);
                    Pending p = new Pending();
                    p.table = table;
                    p.x = x[0];
                    p.sliceTop = b.sliceBottom;
                    p.zOrder = b.zOrder;
                    pending.add(p);
                    if (wrap == 1) {
                        splitTop = y[0] - page.bodyY;
                        splitAnchor = para;
                    }
                } else if (over) {
                    b.sliceTop = 0;
                    // [한글] 칸 안에서 나누는 표(pageBreak 2)의 첫 조각은 쪽 끝에서 아래 바깥 여백만큼 덜 쓴다.
                    // 그렇게 자른 곳이 행 안이면, 한컴 2024는 1pt(100 HU) 더 위에서 자른다 (그 1pt 안에 걸린 줄이
                    // 없을 때; 줄을 잃게 되면 그대로 둔다). 한컴이 저장한 개체 높이(첫 쪽 조각의 높이)와 맞춰 본 값.
                    // The first part of a table that splits inside cells leaves the bottom outer margin free;
                    // a cut that lands inside a row moves 1 pt (100 HU) up unless that would drop a line.
                    // 이 쪽의 각주 자리도 비운다. / Room for the page's footnotes stays free too.
                    double firstSpace = bottom - y[0] - (table.pageBreak == 0 ? 0.0 : notesHeight);
                    if (table.pageBreak == 2 || storedSplit) {
                        firstSpace -= Math.max(0, pl.outerMargin[3]);
                    }
                    firstSpace -= TableRenderer.captionRoom(ctx, table);
                    boolean endedInGap = false; // 저장된 조각 높이를 따라 줄 사이 빈 자리에서 끝남
                    b.sliceBottom = TableRenderer.cut(ctx, table, 0, Math.max(0.0, firstSpace), page.bodyHeight);
                    if (table.pageBreak == 2) {
                        DoubleList ry = TableRenderer.geometry(ctx, table).rowY;
                        boolean inside = true;
                        for (int k = 0; k < ry.size(); k++) {
                            if (Math.abs(ry.get(k) - b.sliceBottom) <= 1) inside = false;
                        }
                        // [한글] 표에 저장된 높이가 남은 자리와 거의 같으면(3 이내) 한컴이 첫 조각을 거기까지 넣어 저장한 것이므로
                        // 1pt 올리지 않는다.
                        // A stored height equal to the room left here is the first part Hancom saved: keep the cut.
                        final boolean savedHere = pl.height < height - 1 && Math.abs(b.sliceBottom - pl.height) <= 3;
                        if (inside && !savedHere && !table.noAdjust && firstSpace > FIRST_PART_ROW_GAP) {
                            double lower = TableRenderer.cut(ctx, table, 0, firstSpace - FIRST_PART_ROW_GAP, page.bodyHeight);
                            if (lower >= firstSpace - FIRST_PART_ROW_GAP - 1) {
                                b.sliceBottom = lower;
                            } else if (Math.abs(pl.height - (firstSpace - FIRST_PART_ROW_GAP)) <= 2 && lower > 1500) {
                                // [한글] 1pt 위에서는 줄 하나가 안 들어가도, 표에 저장된 높이가 그 자리(1pt 위)와 같으면 한컴이 그
                                // 줄을 다음 쪽으로 넘겨 저장한 것이다.
                                // The stored height says Hancom moved the line that does not fit 1 pt higher.
                                b.sliceBottom = lower;
                            }
                        }
                    }
                    // [한글] 저장된 높이(첫 쪽 조각의 높이)가 자른 위치보다 조금 위이고 거기에 걸친 줄이 없으면, 한컴이 저장한 대로
                    // 그 높이에서 끝낸다. 줄 간격이나 문단 간격의 빈 자리에서 끊긴 조각이다.
                    // A stored first-part height a little above the cut that no line crosses is where Hancom ended the
                    // part (inside the space between lines).
                    if (table.pageBreak == 2 && b.sliceBottom - pl.height > 1 && b.sliceBottom - pl.height <= 2000
                            && pl.height > 1500 && !TableRenderer.lineCrosses(ctx, table, pl.height)) {
                        final DoubleList ry = TableRenderer.geometry(ctx, table).rowY;
                        final double savedEnd = pl.height;
                        final double cutEnd = b.sliceBottom;
                        boolean sameRow = true;
                        for (int k = 0; k < ry.size(); k++) {
                            if (ry.get(k) >= savedEnd - 1 && ry.get(k) <= cutEnd + 1) sameRow = false;
                        }
                        if (sameRow && TableRenderer.gapStart(ctx, table, savedEnd) >= 0) {
                            b.sliceBottom = savedEnd;
                            endedInGap = true;
                        }
                    }
                    // [한글] 저장된 개체 높이가 표 전체보다 작고 행 경계와 꼭 맞으면, 한컴이 첫 쪽에 넣은 조각의
                    // 높이다. 우리가 그보다 조금(행 한두 개) 더 넣게 되면 한컴 2024처럼 그 행 경계에서 자른다.
                    // 훨씬 더 들어가면 저장 값이 다른 배치의 것이므로 따르지 않는다.
                    {
                        DoubleList rowY = TableRenderer.geometry(ctx, table).rowY;
                        double stored = pl.height;
                        if (stored > 1 && stored < height - 1 && b.sliceBottom > stored + 1
                                && b.sliceBottom - stored <= STORED_PART_SLACK) {
                            for (int r = 1; r + 1 < rowY.size(); r++) {
                                if (Math.abs(rowY.get(r) - stored) <= 1) {
                                    b.sliceBottom = stored;
                                    break;
                                }
                            }
                        }
                    }
                    // Almost nothing of the table fits: it starts on the next page instead.
                    boolean sliver = b.sliceBottom < 1500 && y[0] > page.bodyY + 1;
                    // [한글] 행 경계에서만 나누는 표는 첫 행이 다 들어가지 않으면 다음 쪽에서 시작한다 (한컴 2020 PDF: 위임전결 표).
                    // A table that splits only between rows starts on the next page when its first row does not fit.
                    if (table.pageBreak == 1 && y[0] > page.bodyY + 1) {
                        final double first = TableRenderer.geometry(ctx, table).rowY.get(1);
                        sliver = sliver || (b.sliceBottom < first - 1 && first <= page.bodyHeight);
                    }
                    // [한글] 반복되는 제목 행만 들어가도(내용 행은 하나도 안 들어감) 다음 쪽에서 시작한다.
                    // 한컴 2024는 제목 행만 쪽 끝에 남기지 않는다.
                    // Only the repeated title rows fit: the table starts on the next page as well.
                    if (!sliver && y[0] > page.bodyY + 1) {
                        double title = TableRenderer.headerHeight(ctx, table);
                        sliver = title > 0 && b.sliceBottom <= title + 1;
                    }
                    // [한글] 앞 쪽에서 이어진 표의 끝조각 바로 아래에서 시작하는 표가 전체 높이로 저장되어 있으면(나뉜 적이 없음) 나누지
                    // 않고 다음 쪽으로 통째로 넘긴다 (한컴 2020 PDF: 방목장 시설 표).
                    // A table right below the last part of a table from the page before, stored with its full height (so
                    // never split), moves whole to the next page.
                    boolean belowTail = false;
                    if (table.pageBreak == 2 && Math.abs(pl.height - height) <= 1) {
                        for (PageLayout.Block o : page.blocks) {
                            belowTail = belowTail || (o.control != null && o.control.kind() == ControlKind.TABLE && o.sliceTop > 0
                                    && o.sliceBottom > o.sliceTop
                                    && Math.abs(o.y + o.sliceBottom - o.sliceTop + o.headerHeight - y[0]) < 2000);
                        }
                    }
                    if (b.sliceBottom < height - 1
                            && (sliver || ((table.pageBreak == 0 || stackedDown || belowTail) && height <= page.bodyHeight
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
                        // [한글] 칸이 하나뿐인 표는 줄 단위로 끝나고 이어진다 (placePending 과 같은 규칙).
                        // A one-cell table ends and goes on by lines, as in placePending.
                        final double[] endHolder = {b.sliceBottom};
                        final double[] lineTop = {0};
                        final double[][] lineCarry = {p.carry};
                        final boolean byLines = TableRenderer.oneCellPart(ctx, table, 0, endHolder, lineTop, lineCarry);
                        b.sliceBottom = endHolder[0];
                        p.carry = lineCarry[0];
                        p.sliceTop = byLines ? lineTop[0] : b.sliceBottom;
                        // [한글] 첫 조각이 끝난 행에 남은 것이 빈 자리뿐이면 다음 조각은 그 행 아래 경계에서 시작한다
                        // (이어지는 조각과 같은 규칙, placePending).
                        // The next part skips the empty rest of the row the first part ends in, as in placePending.
                        double fillHere = 0;
                        boolean nextColumn = columnCount > 1 && !parallel && pl.width <= columnWidth() + 300;
                        // [한글] 첫 조각을 쪽 끝까지 늘려 그렸으면 다음 조각은 늘린 끝에서 시작한다 (placePending 과 같은 규칙).
                        // A first part filled down to the page end has used that height of its row.
                        if (!byLines && page.notes.isEmpty()) {
                            double fill = TableRenderer.partFill(ctx, table, b.sliceBottom, y[0] + b.sliceBottom, bottom);
                            fillHere = fill;
                            final double[] carryIn = p.carry != null ? p.carry : new double[0];
                            p.sliceTop = TableRenderer.filledPartTop(ctx, table, b.sliceBottom, fill, carryIn);
                            p.carry = TableRenderer.carryCrossing(ctx, table, b.sliceBottom, p.sliceTop, carryIn);
                        }
                        if (!byLines && p.sliceTop <= b.sliceBottom + 0.5) {
                            double next = TableRenderer.nextPartTop(ctx, table, b.sliceBottom);
                            // [한글] 다음 단으로 이어질 때, 그 행을 지나 아래로 걸친 칸은 남은 높이를 다음 단에서 그대로 쓴다
                            // (n029 504쪽). 걸친 칸이 없을 때만 건너뛴다.
                            // In the next column a cell spanning past that row keeps its rest, so nothing is skipped.
                            if (next > b.sliceBottom + 0.5
                                    && (!nextColumn || !TableRenderer.spansPast(ctx, table, b.sliceBottom, next))) {
                                p.sliceTop = next;
                                p.carry = TableRenderer.carryCrossing(ctx, table, b.sliceBottom, next, p.carry);
                            }
                        }
                        // [한글] 마지막 행의 남은 부분이 비어 있어 건너뛸 때도, 다음 문단이 저장된 첫 조각을 뺀 나머지 바로 아래에 저장돼
                        // 있으면 그 빈 나머지는 다음 쪽에 있다 (한컴 2020 PDF: 37787 규제영향분석서).
                        // The empty rest of the last row stays for the next page when the next paragraph is stored right below it.
                        if (!byLines && wrap == 1 && p.sliceTop >= height - 1 && table.pageBreak == 2 && columnCount == 1
                                && nextPara != null && !nextPara.lineSegs.isEmpty() && anchorOnlyPara(para)
                                && pl.height < height - 500 && pl.height >= b.sliceBottom - 1) {
                            final double stored = nextPara.lineSegs.get(0).vertPos
                                    - ctx.paraShape(nextPara.paraShapeId).spacingBefore
                                    - Math.max(0, pl.outerMargin[2]) - Math.max(0, pl.outerMargin[3]);
                            if (Math.abs(stored - (height - pl.height)) <= 3) p.sliceTop = pl.height;
                        }
                        if (endedInGap && !byLines) {
                            p.sliceTop = Math.max(p.sliceTop, TableRenderer.gapStart(ctx, table, b.sliceBottom));
                        }
                        // [한글] 이어지는 줄들이 남은 행에 들어가지 않으면 그만큼 위에서 시작한다 (placePending 과 같은 규칙).
                        // The next part starts higher when its lines would not fit in the rest of the row, as in placePending.
                        if (!byLines && !nextColumn && p.sliceTop > b.sliceBottom - 0.5) {
                            p.sliceTop = TableRenderer.carryFitTop(ctx, table, p.sliceTop, b.sliceBottom, p.carry);
                        }
                        if (!byLines && fillHere > 0) {
                            p.carry = TableRenderer.carryFilled(ctx, table, 0, b.sliceBottom, fillHere, p.sliceTop, p.carry);
                        }
                        if (!byLines) TableRenderer.settleSpans(ctx, table, b.sliceBottom, p.sliceTop, fillHere);
                        if (!byLines) TableRenderer.growSpans(ctx, table, b.sliceBottom, p.sliceTop, p.carry);
                        p.used = page.notes.isEmpty()
                                ? TableRenderer.usedRest(ctx, table, 0, b.sliceBottom, fillHere, p.sliceTop)
                                : 1e18;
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
            } else if (pl.vertRelTo() == 2 && pl.flowWithText() && columnCount == 1 && pageIndex
                    + 1 == pages.size()) {
                // [한글] 쪽 아래로 넘치는 그림과 도형은 다음 쪽 맨 위로 가고 문단은 남는다. 글 앞이나 글 뒤 개체, 쪽보다 큰 개체도
                // 같다 (issue8660, issue9528의 한컴 2020 PDF).
                // A picture or drawing that runs past the bottom goes to the top of the next page; its paragraph
                // stays. So does one in front of or behind the text, or taller than the page.
                double h = blockHeight(c, pl);
                // A stored layout shows it: the next paragraph starts again on the next page just
                // below where the object went.
                boolean moves = true;
                if (wrap <= 1 && !flowAll && !ctx.synthesized(para) && !para.lineSegs.isEmpty()) {
                    moves = false;
                    ArrayList<Paragraph> ps = sectionParas;
                    // 구역의 마지막 문단이면 견줄 다음 문단이 없다: 쪽보다 큰 개체만 옮긴다.
                    // The section's last paragraph has nothing after it to tell: only an object taller than a page moves.
                    if (sectionParas != null && !ps.isEmpty() && para == Lists.back(ps)) {
                        moves = h > page.bodyHeight;
                    }
                    // [한글] 바로 다음 문단뿐 아니라, 이 쪽을 마저 채운 글 뒤 처음으로 위로 돌아가는 줄을 본다 (issue9698의 한컴 2020 PDF:
                    // 제목이 위에 달린 그림이 다음 쪽으로 가고 글은 이 쪽 끝까지 이어진다).
                    // Not only the next paragraph: text may go on to the end of this page, and the first line stored back at
                    // the top tells.
                    int at = -1;
                    if (ps != null) {
                        if (paraIndex >= 0 && paraIndex < ps.size() && ps.get(paraIndex) == para) at = paraIndex;
                        for (int k = 0; k < ps.size() && at < 0; k++) {
                            if (ps.get(k) == para) at = k;
                        }
                    }
                    if (at >= 0) {
                        double extent = h + pl.outerMargin[2] + pl.outerMargin[3];
                        double last = Lists.back(para.lineSegs).vertPos;
                        boolean found = false;
                        for (int k = at + 1; k < ps.size() && !found && !ps.get(k).lineSegs.isEmpty(); k++) {
                            for (LineSeg seg : ps.get(k).lineSegs) {
                                double v = seg.vertPos;
                                if (v + BACKWARD_TOLERANCE < last) {
                                    double capH = 0;
                                    Caption cap = c.caption;
                                    if (cap.list >= 0 && cap.list < c.lists.size() && cap.side >= 2) {
                                        capH = ParagraphRenderer.listHeight(ctx, c.lists.get(cap.list), pl.width) + cap.gap;
                                    }
                                    moves = v >= extent - 100 && v <= extent + capH + 3000;
                                    found = true;
                                    break;
                                }
                                last = v;
                            }
                        }
                    }
                }
                // [한글] 쪽에 이 문단밖에 없으면(다음 쪽으로 옮겨도 이 쪽이 비기만 함), 세로 오프셋을 빼고 문단 위에
                // 붙였을 때 들어가는 개체는 옮기지 않고 그 자리에 둔다 (한컴 2024: 부록 첫 쪽의 큰 그림).
                // On a page holding only this paragraph, an object that fits without its vertical offset
                // stays there, moved up by the offset.
                boolean onlyPara = page.blocks.isEmpty();
                for (PageLayout.Line ln : page.lines) onlyPara = onlyPara && ln.para == para;
                if (onlyPara && moves && y[0] + h > bottom + 1 && pl.vertOffset > 0
                        && y[0] - pl.vertOffset + h <= bottom + 1) {
                    y[0] -= pl.vertOffset;
                    b.y -= pl.vertOffset;
                    moves = false;
                }
                if (moves && y[0] + h > bottom + 1 && y[0] > page.bodyY + 1) {
                    PendingObject o = new PendingObject();
                    o.control = c;
                    o.x = x[0];
                    o.zOrder = b.zOrder;
                    o.captionTop = capY[0];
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
