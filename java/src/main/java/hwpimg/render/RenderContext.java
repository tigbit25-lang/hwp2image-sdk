// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.codec.ImageDecoder;
import hwpimg.codec.JpegDecoder;
import hwpimg.font.FontManager;
import hwpimg.font.FontSet;
import hwpimg.font.HancomMetrics;
import hwpimg.metafile.EmfPlayer;
import hwpimg.metafile.OlePreview;
import hwpimg.metafile.VtChart;
import hwpimg.metafile.SvgPlayer;
import hwpimg.metafile.WmfPlayer;
import hwpimg.model.Align;
import hwpimg.model.BinDataItem;
import hwpimg.model.BorderFill;
import hwpimg.model.Bullet;
import hwpimg.model.CharShape;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.DocInfo;
import hwpimg.model.Document;
import hwpimg.model.EquationControl;
import hwpimg.model.FaceName;
import hwpimg.model.GenericControl;
import hwpimg.model.Lang;
import hwpimg.model.LineSeg;
import hwpimg.model.NoteShape;
import hwpimg.model.Numbering;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.ParaHead;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.Section;
import hwpimg.model.TabDef;
import hwpimg.model.TableControl;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Maps;
import hwpimg.util.Str;

import java.util.ArrayList;
import hwpimg.util.DoubleList;
import java.util.Collections;
import java.util.IdentityHashMap;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;

/**
 * [한글] 그리기에 필요한 문서 단위 캐시 (글자 모양, 표 배치, 그림).
 *
 * Per-document rendering state shared by the painters: fonts, resolved
 * character styles, decoded pictures and numbering. Not thread-safe.
 */
public final class RenderContext {
    private static final int DEFAULT_OUTLINE = -1; // outline numbering of a section that names none

    // Decoded pictures kept in memory per document (pixels).
    private static final long MAX_CACHED_PIXELS = 64L * 1024 * 1024;

    private static final int[] OUTLINES = {Device.LINE_NONE, Device.LINE_SOLID, Device.LINE_DOT, Device.LINE_SOLID,
            Device.LINE_DASH, Device.LINE_DASH_DOT, Device.LINE_DASH_DOT_DOT, Device.LINE_NONE};
    private static final int[] VALUES = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    private static final String[] UPPER = {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
    private static final String SYLLABLES = "가나다라마바사아자차카타파하";
    private static final String JAMO = "ㄱㄴㄷㄹㅁㅂㅅㅇㅈㅊㅋㅌㅍㅎ";
    private static final char[][] STEMS = {{'갑', '을', '병', '정', '무', '기', '경', '신', '임', '계'},
            {'\u7532', '\u4E59', '\u4E19', '\u4E01', '\u620A', '\u5DF1', '\u5E9A', '\u8F9B', '\u58EC', '\u7678'}};
    private static final String HANGUL = "\0일이삼사오육칠팔구";
    private static final String HANJA = "\0一二三四五六七八九";
    private static final String SYMBOLS = "*†‡§";

    // Numbering state set by the paginator and the page renderer.
    public int pageNumber = 1;
    public int totalPages = 1;
    public int pageNumberFormat = 0;
    /** Footnote/endnote numbers by control. */
    public Map<Control, Integer> noteNumbers = new IdentityHashMap<>();
    /** Number of the note whose text is being drawn (for its own AutoNumber). */
    public int currentNote = 1;
    /** True while drawing endnote text (selects the endnote number decoration). */
    public boolean inEndnote = false;
    public NoteShape footnoteShape = new NoteShape();
    public NoteShape endnoteShape = new NoteShape();
    // Frame of the page being drawn (HWPUNIT), for objects placed relative to the paper or page.
    public double paperWidth = 59528;
    public double paperHeight = 84188;
    public double bodyX = 0;
    public double bodyY = 0;
    public double bodyWidth = 59528;
    public double bodyHeight = 84188;
    /** Solved table boundaries (see TableRenderer.geometry). */
    public Map<TableControl, TableGeometry> tableGeometries = new IdentityHashMap<>();
    /** [한글] 본문 폭이 다른 쪽에 맞춰 줄 폭을 고친 머리말·꼬리말 문단 (머리말 → 폭 → 문단). */
    public Map<Control, Map<Integer, ArrayList<Paragraph>>> marginLists = new IdentityHashMap<>();
    /** [한글] 칸마다 따로 쪽을 나눈 표(layout.CellPager)의 조각 끝. / Part ends of tables split cell by cell. */
    public Map<hwpimg.model.TableControl, DoubleList> cellPages = new IdentityHashMap<>();
    /**
     * [한글] 그런 표의 칸 목록마다 정해 둔 줄 위치 (칸 내용 위 끝 기준). ParagraphRenderer.lineTops 가 그대로 돌려준다.
     * 목록의 주소로 찾는다 (C++ 와 같음). / Line positions fixed for the cell lists of such tables, found by list identity.
     */
    public Map<ArrayList<Paragraph>, ArrayList<DoubleList>> cellTops = new IdentityHashMap<>();

    /** [한글] 그런 칸 속 표의 조각: 표의 from ~ to 를, 표가 놓인 자리에서 y 만큼 아래에 그린다. */
    public static final class NestedPart {
        public double y;
        public final double from, to;

        /** 앞 조각에서 넘어온 줄 (TableRenderer.carryCrossing), 없으면 null / lines carried over from the piece before. */
        public final double[] carry;

        public NestedPart(double y, double from, double to, double[] carry) {
            this.y = y;
            this.from = from;
            this.to = to;
            this.carry = carry;
        }
    }

    public Map<hwpimg.model.TableControl, ArrayList<NestedPart>> nestedParts = new IdentityHashMap<>();
    /** Nesting depth of tables/text boxes being drawn, to stop runaway recursion. */
    public int depth = 0;
    /**
     * Top of the header or footer area being drawn: objects there that push text aside stay
     * inside the area even with a negative offset (as Hancom draws them). Unlimited elsewhere.
     */
    public double floatMinY = -1e18;
    /** Top of the cell list the next drawList call draws (set by TableRenderer; drawList resets it). */
    public double cellListTop = -1e18;
    /**
     * [한글] 쪽에서 나뉜 칸의 내용을 그리는 중이면 그 조각의 위·아래 끝(장치 좌표). 칸 속 셀 나눔 표가 이 끝에
     * 걸리면 표를 통째로 그려 자르지 않고 그 조각만 나눠 그린다. 나뉜 칸을 그리지 않을 때는 sliceWinTop > sliceWinBottom.
     * The part window of a split cell being drawn.
     */
    public double sliceWinTop = 1;
    public double sliceWinBottom = 0;
    /**
     * [한글] 나뉜 칸이 쪽 끝까지 늘려 그려지면(partFill) 칸 속 셀 나눔 표가 늘어날 아래 끝(장치 좌표, 늘린 칸 끝에서
     * 칸 아래 안쪽 여백만큼 위). 늘리지 않으면 0 (C++ 와 같음).
     */
    public double sliceWinFill = 0;

    /** [한글] 늘린 칸 속 표의 늘어난 부분을 칸 자르기 영역 밖에서 다시 그릴 일 (C++ RenderContext::NestedFill). */
    public static final class NestedFill {
        public final hwpimg.model.TableControl table;
        public final double x, y, sliceTop, sliceBottom, fill;

        public NestedFill(hwpimg.model.TableControl table, double x, double y, double sliceTop, double sliceBottom,
                double fill) {
            this.table = table;
            this.x = x;
            this.y = y;
            this.sliceTop = sliceTop;
            this.sliceBottom = sliceBottom;
            this.fill = fill;
        }
    }

    public final java.util.List<NestedFill> nestedFills = new ArrayList<>();

    /** [한글] 칸에서 잘리지 않는 개체와 그 자리 (cellFloats). / An object its cell does not clip, and its place. */
    public static final class CellFloat {
        public final Control control;
        public final double x, y;

        public CellFloat(Control control, double x, double y) {
            this.control = control;
            this.x = x;
            this.y = y;
        }
    }

    /**
     * [한글] 칸 속 글에 고정됐지만 종이나 쪽 기준 자리에 놓이고 쪽 영역 제한이 없는 개체. 가장 바깥 표를 다 그린 뒤에 그린다.
     * 표 밖이거나 나뉜 칸이면 null.
     * Objects anchored in a cell but placed on the paper or page: drawn after the outermost table. Null outside tables
     * and in split cells.
     */
    public ArrayList<CellFloat> cellFloats = null;
    /** [한글] 머리말·꼬리말 목록을 그리는 중: 문단 테두리 선도 그린다 (칸·글상자 속 문단은 배경만). */
    public boolean listParagraphBorders = false;
    /** [한글] 세로쓰기 구역의 문단을 나누는 중: 한중일 글자 폭을 글자 크기(정사각 칸)로 잰다. */
    public boolean verticalText = false;
    /** [한글] 바탕쪽을 그리는 중이다 (ParagraphRenderer.drawFloats). A master page is being drawn. */
    public boolean masterPage = false;
    private Document doc;
    private FontManager fonts;
    private Map<Long, CharStyle> styles = new TreeMap<>();
    private Map<Integer, Boolean> hftSpace = new TreeMap<>();
    private Map<Control, ObjectPlacement> refitted = new IdentityHashMap<>();
    private Map<Control, Double> refittedAscents = new IdentityHashMap<>();
    private Map<Control, Integer> objectNumbers = new IdentityHashMap<>();
    private boolean objectNumbersReady = false;
    private Map<Control, Section> noteSections = new IdentityHashMap<>(); // footnotes and endnotes
    private boolean noteSectionsReady = false;
    private Map<Paragraph, ParaHeadText> paraHeads = new IdentityHashMap<>();
    private boolean paraHeadsReady = false;
    private boolean defaultOutlineReady = false;
    private Numbering defaultOutline = new Numbering();
    // Counters by numbering id (levels 1..10, 0 = not started at that level).
    private Map<Integer, IntList> headCounters = new TreeMap<>();
    private Map<Integer, Bitmap> images = new TreeMap<>();
    private Map<Integer, ByteList> metafiles = new TreeMap<>();
    private Map<Integer, ChartEntry> charts = new TreeMap<>();
    private Map<ByteList, ChartEntry> ooxmlCharts = new IdentityHashMap<>();
    private long imagePixels = 0;
    private ParaShape defaultParaShape = new ParaShape();
    private Map<Paragraph, ArrayList<LineSeg>> brokenLines = new IdentityHashMap<>();
    private Map<Paragraph, Boolean> usable = new IdentityHashMap<>(); // storedLinesUsable() results
    // paragraphs given to discardStoredLines()
    private Set<Paragraph> discarded = Collections.newSetFromMap(new IdentityHashMap<>());

    /**
     * Number or bullet shown before the first line of a paragraph (outline, numbering or
     * bullet paragraph head), or null. Numbers are counted in document order.
     */
    public static class ParaHeadText {
        public String text = "";
        public ParaHead head = null;
        public boolean symbolBullet = false; // a bullet from a symbol font (Wingdings), drawn with a look-alike
    }

    public static class ChartEntry {
        public double width = 0;
        public double height = 0;
        public ByteList wmf;

        /** Deep copy (C++ value semantics). */
        public ChartEntry copy() {
            ChartEntry c = new ChartEntry();
            c.width = width;
            c.height = height;
            c.wmf = wmf;
            return c;
        }
    }

    public Document document() { return doc; }
    public FontManager fonts() { return fonts; }

    /** Has lineSegs() break the paragraph here from now on (its stored lines are stale). */
    public void discardStoredLines(Paragraph para) {
        usable.put(para, false);
        discarded.add(para);
    }

    /**
     * [한글] 줄 나눔까지 믿을 수 없는 문단: 저장된 자리도 지키지 않고 다시 나눈다.
     * Has lineSegs() break the paragraph anew, without keeping its stored breaks.
     */
    public void rebreakLines(Paragraph para) { usable.put(para, false); }

    /**
     * True when discardStoredLines() was called for the paragraph.
     * [한글] 낡은 줄 정보를 버리고 다시 배치하기로 한 문단인지. 목록을 다시 잴 때도 처음과 같이
     * "다시 배치한 목록"으로 다뤄야 표 높이 계산과 그리기가 같은 위치를 쓴다.
     */
    public boolean storedLinesDiscarded(Paragraph para) {
        return (discarded.contains(para) ? 1 : 0) != 0;
    }

    /**
     * [한글] 문단에 쓸 수 있는 줄 정보가 저장되어 있는지 (discardStoredLines 로 버렸더라도).
     * Whether the paragraph has stored lines that belong to its text, even when they were discarded.
     */
    public boolean storedLinesFit(Paragraph para) {
        return !para.lineSegs.isEmpty() && storedLinesUsable(para, doc.docInfo) && !storedLinesDangling(para)
                && !storedLinesTooWide(para);
    }

    /** [한글] discardStoredLines 를 되돌린다: 저장된 줄을 다시 쓴다 (칸마다 쪽을 나누는 표, CellPager). */
    public void keepStoredLines(Paragraph para) {
        usable.put(para, true);
        discarded.remove(para);
    }

    /**
     * Number shown by an AutoNumber control of a picture, table or equation caption (types 3-5):
     * counted in document order, restarted by NewNumber controls.
     */
    public int objectNumber(Control control) {
        if (!objectNumbersReady) {
            objectNumbersReady = true;
            int[] next = {1, 1, 1}; // picture, table, equation
            for (Section sec : doc.sections) {
                countObjectNumbers(sec.paragraphs, next);
            }
        }
        Integer it = objectNumbers.get(control);
        return it != null ? it : 1;
    }

    private void countObjectNumbers(ArrayList<Paragraph> paras, int[] next) {
        for (Paragraph para : paras) {
            for (Control c : para.controls) {
                GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
                if (g != null && g.numberType >= 3 && g.numberType <= 5) {
                    if (c.kind() == ControlKind.AUTO_NUMBER) {
                        objectNumbers.put(c, next[g.numberType - 3]++);
                    } else if (c.kind() == ControlKind.NEW_NUMBER) {
                        next[g.numberType - 3] = g.newNumber;
                    }
                }
                for (ArrayList<Paragraph> list : c.lists) {
                    countObjectNumbers(list, next);
                }
                for (Control child : c.children) {
                    for (ArrayList<Paragraph> list : child.lists) {
                        countObjectNumbers(list, next);
                    }
                }
            }
        }
    }

    public RenderContext(Document doc, FontManager fonts) {
        this.doc = doc;
        this.fonts = fonts;
        if (!doc.sections.isEmpty()) {
            footnoteShape = doc.sections.get(0).footnoteShape.copy();
            endnoteShape = doc.sections.get(0).endnoteShape.copy();
        }
    }

    /** Language slot (model.Lang) HWP uses for a character. */
    public static int langOf(int c) {
        if ((c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F)
                || (c >= 0xA960 && c <= 0xA97F) || (c >= 0xD7B0 && c <= 0xD7FF)) {
            return Lang.LANG_HANGUL;
        }
        if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF)
                || c >= 0x20000) {
            return Lang.LANG_HANJA;
        }
        if ((c >= 0x3040 && c <= 0x30FF) || (c >= 0x31F0 && c <= 0x31FF)) return Lang.LANG_JAPANESE;
        // [한글] 굽은 따옴표는 기호 글꼴이 아니라 영문 글꼴로 놓는다 (한컴 2018~2024 PDF 30여 개에서 확인).
        // Curly quotes are set in the Latin face, not the symbol one.
        if (c == 0x2018 || c == 0x2019 || c == 0x201C || c == 0x201D) return Lang.LANG_LATIN;
        if (c < 0x0250 || (c >= 0x1E00 && c <= 0x1EFF)) {
            // ASCII punctuation counts as Latin, except a few marks Korean fonts usually carry.
            return Lang.LANG_LATIN;
        }
        if ((c >= 0x2000 && c <= 0x2BFF) || (c >= 0x3000 && c <= 0x303F) || (c >= 0x3200 && c <= 0x33FF)
                || (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x2E80 && c <= 0x2FFF) || (c >= 0xE000 && c <= 0xF8FF)) {
            return Lang.LANG_SYMBOL;
        }
        return Lang.LANG_OTHER;
    }

    /** COLORREF (0x00BBGGRR) to ARGB; `none` (0xFFFFFFFF) gives transparent. */
    public static int colorRef(int c) {
        if (c == -1) return 0;
        int r = c & 0xFF;
        int g = (c >> 8) & 0xFF;
        int b = (c >> 16) & 0xFF;
        return Bitmap.argb(255, r, g, b);
    }

    /** Style of `charShapeId` for characters of language `lang`. */
    public CharStyle style(int charShapeId, int lang) {
        return style(charShapeId, lang, false);
    }

    /** style() keeping the document's own face even when it is an old HCI face with a substitute. */
    public CharStyle style(int charShapeId, int lang, boolean ownFace) {
        if (lang < 0 || lang >= Lang.LANG_COUNT) {
            lang = Lang.LANG_OTHER;
        }
        long[] key = {((long) charShapeId << 5) | (ownFace ? 16 : 0) | lang};
        CharStyle it = styles.get(key[0]);
        if (it != null) return it;
        DocInfo info = doc.docInfo;
        CharShape cs = new CharShape();
        if (charShapeId >= 0 && charShapeId < info.charShapes.size()) {
            cs = info.charShapes.get(charShapeId).copy();
        }
        CharStyle s = new CharStyle();
        String face = "";
        int faceType = 0;
        String substitute = "";
        ArrayList<FaceName> faces = info.faceNames[lang];
        int faceId = cs.faceIds[lang];
        if (faceId >= 0 && faceId < faces.size()) {
            FaceName fn = faces.get(faceId);
            face = fn.name;
            faceType = fn.type;
            substitute = fn.substituteName;
            // [한글] 한컴 2024에 없는 옛 HCI 글꼴(HCI Poppy 등)은 문서가 대체 글꼴을 적어 두었고 그 글꼴의
            // 너비 표가 있으면 대체 글꼴로 줄을 나누고 그린다 (한컴 2024 PDF에는 HCI 글꼴이 없다).
            // 글꼴 종류가 한컴 글꼴(HFT)로 적혀 있으면 대체 글꼴이 있어도 HCI 글꼴의 폭 그대로다.
            // Old HCI faces recorded as TrueType use the substitute the document names; HFT ones keep their own widths.
            if (!ownFace && fn.type != 2 && lang == Lang.LANG_LATIN && face.startsWith("HCI ") && HancomMetrics.find(fn.substituteName) >= 0) {
                face = fn.substituteName;
                faceType = 0;
            }
        }
        if (face.isEmpty() && !info.faceNames[Lang.LANG_HANGUL].isEmpty()) {
            int hid = cs.faceIds[Lang.LANG_HANGUL];
            ArrayList<FaceName> hf = info.faceNames[Lang.LANG_HANGUL];
            if (hid >= 0 && hid < hf.size()) {
                face = hf.get(hid).name;
            }
        }
        s.fonts = fonts.resolve(face, cs.bold(), cs.italic());
        s.metrics = HancomMetrics.find(face, faceType, substitute);
        s.ownWidths = HancomMetrics.ownWidths(face, s.metrics);
        s.bold = cs.bold();
        // [한글] 한컴 2024 PDF 에서 잰 어센트: 맑은 고딕과 함초롬 글꼴은 1.07, 휴먼명조 등 한컴 글꼴은 0.86.
        // Ascents measured in Hancom 2024 PDFs.
        if (face.startsWith("\uB9D1\uC740") || face.startsWith("\uD568\uCD08\uB86C") || face.equals("Malgun Gothic")) s.ascent = 1.07;
        double rel = cs.relSizes[lang] > 0 ? cs.relSizes[lang] / 100.0 : 1.0;
        s.lineSize = cs.baseSize > 0 ? cs.baseSize : 1000;
        s.size = s.lineSize * rel;
        s.scaleX = cs.ratios[lang] > 0 ? cs.ratios[lang] / 100.0 : 1.0;
        // [한글] 자간은 글자 크기가 아니라 그 글자 폭에 대한 비율이다 (한컴 2024, C++ 와 같음).
        s.spacing = cs.spacings[lang] / 100.0;
        s.fontSpace = cs.useFontSpace();
        // Position offset: percent of the size, positive moves down.
        s.baselineShift = s.size * cs.offsets[lang] / 100.0;
        if (cs.superscript() || cs.subscript()) {
            double base = s.size;
            s.size *= 0.6;
            s.baselineShift += cs.superscript() ? -base * 0.35 : base * 0.15;
        }
        s.color = colorRef(cs.textColor);
        if (s.color >> 24 == 0) {
            s.color = Bitmap.argb(255, 0, 0, 0);
        }
        int ul = cs.underlineType();
        s.underline = ul == 1 || ul == 3;
        s.underlineAbove = ul == 3;
        s.underlineColor = colorRef(cs.underlineColor);
        if (s.underlineColor >> 24 == 0) {
            s.underlineColor = s.color;
        }
        s.strike = cs.strikeout() != 0; // underline type 2 is unused (no line)
        s.strikeColor = colorRef(cs.strikeColor);
        if (s.strikeColor >> 24 == 0) {
            s.strikeColor = s.color;
        }
        s.underlineShape = Math.min(12, cs.underlineShape()) + 1;
        s.strikeShape = cs.strikeShape() + 1;
        // [한글] 외곽선(규격 표 35): 1 실선, 2 점선, 3 굵은 실선, 4 파선, 5 일점쇄선, 6 이점쇄선.
        s.outline = OUTLINES[cs.outlineType()];
        s.outlineThick = cs.outlineType() == 3;
        s.shadow = cs.shadowType() <= 2 ? cs.shadowType() : 0;
        s.shadowColor = colorRef(cs.shadowColor);
        s.shadowX = s.size * cs.shadowX / 100.0;
        s.shadowY = s.size * cs.shadowY / 100.0;
        s.relief = cs.emboss() ? 1 : cs.engrave() ? -1 : 0;
        s.emphasis = cs.emphasisMark();
        s.shadeColor = colorRef(cs.shadeColor);
        if (cs.shadeColor == -1 || cs.shadeColor == 0xFFFFFF) {
            s.shadeColor = 0;
        }
        return Maps.emplace(styles, key[0], s);
    }

    /**
     * Style used for code point `codePoint` in `charShapeId`. Like style(id, langOf(cp)),
     * except that a space takes the Hangul slot when the Hangul face is an old HFT face:
     * Hancom then spaces words by that face's half-em space, not by the Latin face's space.
     * (한글 글꼴이 옛 HFT 글꼴이면 빈칸은 영문 글꼴이 아니라 그 글꼴의 반 칸 폭을 쓴다.)
     */
    public CharStyle styleFor(int charShapeId, int codePoint) {
        int lang = langOf(codePoint);
        if (codePoint == 0x20) {
            if ((hftSpace.containsKey(charShapeId) ? 1 : 0) == 0) {
                boolean hft = false;
                DocInfo info = doc.docInfo;
                if (charShapeId >= 0 && charShapeId < info.charShapes.size()) {
                    CharShape cs = info.charShapes.get(charShapeId);
                    int hid = cs.faceIds[Lang.LANG_HANGUL];
                    ArrayList<FaceName> hf = info.faceNames[Lang.LANG_HANGUL];
                    if (hid >= 0 && hid < hf.size()) {
                        hft = HancomMetrics.oldHancomFont(HancomMetrics.find(hf.get(hid).name, hf.get(hid).type,
                                hf.get(hid).substituteName));
                    }
                }
                hftSpace.put(charShapeId, hft);
            }
            if (hftSpace.getOrDefault(charShapeId, false)) {
                lang = Lang.LANG_HANGUL;
            }
            // [한글] 공백은 옛 HCI 글꼴의 대체 글꼴로 바꾸지 않는다 (한컴 2024는 공백을 반 칸 폭으로 둔다).
            return style(charShapeId, lang, true);
        }
        return style(charShapeId, lang);
    }

    /** Paragraph shape by id (a default shape when out of range). */
    public ParaShape paraShape(int id) {
        ArrayList<ParaShape> v = doc.docInfo.paraShapes;
        if (id >= 0 && id < v.size()) return v.get(id);
        return defaultParaShape;
    }

    /** Border/fill by its 1-based id, or null. */
    public BorderFill borderFill(int id) {
        ArrayList<BorderFill> v = doc.docInfo.borderFills;
        if (id >= 1 && id <= v.size()) return v.get(id - 1);
        return null;
    }

    /** Tab definition by id, or null. */
    public TabDef tabDef(int id) {
        ArrayList<TabDef> v = doc.docInfo.tabDefs;
        if (id >= 0 && id < v.size()) return v.get(id);
        return null;
    }

    /**
     * False when the stored line segments cannot belong to the paragraph's text (fewer lines
     * than forced line breaks, or far more text on a line than its width holds): such
     * paragraphs are broken again.
     * An object placed like a character far taller than every stored line: the stored layout
     * never laid the paragraph out (written by another program).
     */
    public static boolean tallInlineObject(Paragraph para) {
        int tallest = 0;
        for (LineSeg s : para.lineSegs) {
            tallest = Math.max(tallest, s.lineHeight);
        }
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl != null && pl.treatAsChar() && pl.height > tallest * 1.5 + 500) return true;
        }
        return false;
    }

    /**
     * [한글] 저장된 줄 가운데 글이 끝난 자리에서 시작하는 빈 줄이 있는지 (앞 줄이 강제 줄바꿈으로 끝나지 않았는데).
     * 글을 고친 뒤 줄 정보를 다시 만들지 않고 저장한 문서에서 나온다. 한컴 2024는 이런 문단의 줄을 다시 나눈다
     * (그 앞 줄이 너비를 넘으면 마지막 글자들이 다음 줄로 내려간다). 줄 정보가 맞으면 넘쳐도 줄을 지키고 좁혀 찍는다.
     * True when a stored line starts where the text ends without a line break before it.
     */
    public boolean storedLinesDangling(Paragraph para) {
        ArrayList<LineSeg> segs = para.lineSegs;
        int n = para.text.length();
        // 개체를 품은 문단은 개체 줄 뒤에 빈 줄을 두는 것이 정상 배치일 수 있어 보지 않는다.
        if (para.text.indexOf(Document.OBJECT_CHAR) >= 0) return false;
        for (int j = 1; j < segs.size(); j++) {
            if (segs.get(j).textStart >= n && n > 0 && para.text.charAt(n - 1) != '\n') return true;
        }
        return false;
    }

    /**
     * [한글] 문단이 다음 쪽으로 넘어간 첫 줄에 쪽 기준으로 놓인 어울림 개체가 적혀 있으면, 저장된 그 줄의 너비는 개체를 놓기
     * 전의 전체 너비다. 한컴은 다음 줄들처럼 개체 옆 너비에 놓는다. 그런 줄의 번호, 없으면 -1.
     * The first line on a new page that holds the anchor of an object placed from the page with text around
     * it: its stored width is the one before the object was placed. Hancom sets it beside the object like the
     * lines after it. Returns that line, or -1.
     */
    public int lineBesidePageObject(Paragraph para) {
        ArrayList<LineSeg> segs = para.lineSegs;
        if (segs.size() < 3 || para.controls.isEmpty()) return -1;
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        for (int j = 1; j + 1 < segs.size(); j++) {
            if (segs.get(j).vertPos >= segs.get(j - 1).vertPos || segs.get(j + 1).vertPos <= segs.get(j).vertPos
                    || segs.get(j + 1).segmentWidth >= segs.get(j).segmentWidth * 0.9) {
                continue;
            }
            if (objects.isEmpty()) LineLayout.inlineControls(para, objects, fields);
            int idx = 0;
            for (int k = 0; k < para.text.length() && k < segs.get(j + 1).textStart; k++) {
                if (para.text.charAt(k) != Document.OBJECT_CHAR) continue;
                if (idx >= objects.size()) break;
                ObjectPlacement pl = LineLayout.placementOf(objects.get(idx++));
                if (k >= segs.get(j).textStart && pl != null && !pl.treatAsChar() && pl.textWrap() == 0
                        && (pl.vertRelTo() == 0 || pl.vertRelTo() == 1)) {
                    return j;
                }
            }
        }
        return -1;
    }

    private static boolean conjoiningJamo(char c) {
        return (c >= 0x1100 && c <= 0x11FF) || (c >= 0xA960 && c <= 0xA97F) || (c >= 0xD7B0 && c <= 0xD7FF) || c == 0x302E
                || c == 0x302F;
    }

    /**
     * [한글] 저장된 줄의 글이 빈칸을 '공백 최소값'까지 좁혀도 줄 너비를 12.5% 넘게 넘는지. 한컴 2024는 조금 넘치는 줄은 저장된
     * 자리를 지켜 글자를 좁혀 찍고, 크게 넘치면 문단의 줄을 다시 나눈다 (PDF에서 잼: 1.11 배까지는 저장된 자리, 1.14 배
     * 부터는 다시 나눔). 두세 글자만 들어가는 좁은 칸은 1.15 배여도 지키므로 열 글자보다 좁은 줄은 보지 않는다. 자기 폭 표가
     * 없는 글꼴이 섞이거나(폭을 어림한 것이므로 저장된 줄을 믿는다) 옛한글 자모, 개체, 탭, 필드가 든 문단과 양쪽 정렬이
     * 아닌 문단도 보지 않는다.
     * True when a stored line's text is over 1.125 times its width even with its spaces at their minimum:
     * Hancom 2024 squeezes a line a little over and breaks the paragraph again beyond that. Lines
     * narrower than ten characters keep their breaks, and so do faces whose widths are only estimated.
     */
    public boolean storedLinesTooWide(Paragraph para) {
        ArrayList<LineSeg> segs = para.lineSegs;
        if (segs.size() < 2 || !para.controls.isEmpty() || verticalText || paraHead(para) != null) return false;
        ParaShape ps = paraShape(para.paraShapeId);
        if (ps.align() != Align.JUSTIFY) return false;
        final double least = 1 - ps.minSpace() / 100.0;
        final int n = para.text.length();
        boolean wide = false;
        for (int j = 0; j < segs.size(); j++) {
            int from = segs.get(j).textStart;
            int to = j + 1 < segs.size() ? segs.get(j + 1).textStart : n;
            while (to > from && para.text.charAt(to - 1) <= ' ') to--;
            double used = 0;
            for (int i = from; i < to; i++) {
                final char c = para.text.charAt(i);
                if (c < ' ' || c == Document.OBJECT_CHAR || c == Document.FIELD_CHAR || (c >= 0xD800 && c < 0xF900)) return false;
                CharStyle st = styleFor(para.charShapeAt(i), c);
                if (st.metrics < 0 || !st.ownWidths || conjoiningJamo(c)) return false;
                used += LineLayout.charWidth(st, c) * (c == ' ' ? least : 1.0);
            }
            final double avail = segs.get(j).segmentWidth;
            if (to > from && avail >= styleFor(para.charShapeAt(from), 0xAC00).size * 10 && used > avail * 1.125) wide = true;
        }
        return wide;
    }

    public static boolean storedLinesUsable(Paragraph para, DocInfo info) {
        ArrayList<LineSeg> segs = para.lineSegs;
        if (segs.isEmpty() || para.reflow) return false;
        int n = para.text.length();
        int breaks = 0;
        for (int i = 0; i + 1 < n; i++) {
            if (para.text.charAt(i) == '\n') {
                breaks++;
            }
        }
        if (segs.size() < breaks + 1) return false;
        if (tallInlineObject(para)) return false;
        // [한글] 줄 너비를 거의 다 쓰는 글자처럼 놓인 표와 여러 글자가 한 줄에 저장돼 있으면, 글을 넣기 전의 줄 정보다 (표는 글
        // 다음 줄로 내려간다, issue8801의 한컴 PDF).
        // One stored line holding both text and an inline table about as wide as the line predates that text.
        if (segs.size() == 1 && segs.get(0).segmentWidth > 0) {
            int before = 0;
            for (int k = 0; k < para.text.length(); k++) {
                char ch = para.text.charAt(k);
                before += ch > ' ' && ch != Document.OBJECT_CHAR && ch != Document.FIELD_CHAR ? 1 : 0;
            }
            for (Control c : para.controls) {
                if (before < 5 || c.kind() != ControlKind.TABLE) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                if (pl != null && pl.treatAsChar() && pl.width + before * 300.0 > segs.get(0).segmentWidth * 1.03) {
                    return false;
                }
            }
        }
        for (int j = 0; j < segs.size(); j++) {
            int from = segs.get(j).textStart;
            int to = j + 1 < segs.size() ? segs.get(j + 1).textStart : n;
            if (from < 0 || from > n || to < from) return false;
            if (segs.get(j).segmentWidth <= 0) continue;
            // [한글] 글만 있는 문단의 두 줄이 같은 자리에 저장돼 있으면 (쪽이나 칸 맨 위가 아닌데) 줄 정보가 깨진 것이다.
            // Two lines of plain text stored at one place, away from the top of a page or cell, would print over each
            // other: Hancom lays such a paragraph out again.
            if (j > 0 && para.controls.isEmpty() && segs.get(j).vertPos > 0 && segs.get(j).vertPos == segs.get(j - 1).vertPos
                    && segs.get(j).lineHeight > 0 && segs.get(j).columnStart == segs.get(j - 1).columnStart
                    && from > segs.get(j - 1).textStart) {
                return false;
            }
            // Even narrow glyphs take about a third of the font size.
            int chars = 0;
            for (int i = from; i < to; i++) {
                char ch = para.text.charAt(i);
                if (ch > ' ' && ch != Document.OBJECT_CHAR && ch != Document.FIELD_CHAR) {
                    chars++;
                }
            }
            int cs = para.charShapeAt(from);
            double size = cs >= 0 && cs < info.charShapes.size() ? info.charShapes.get(cs).baseSize : 1000;
            if (chars > 8 && chars * size * 0.3 > segs.get(j).segmentWidth * 2.0) return false;
        }
        return true;
    }

    /**
     * Line segments of a paragraph: the stored ones, or lines broken here for
     * `width` HWPUNIT when the file has none (vertical positions start at 0).
     */
    public ArrayList<LineSeg> lineSegs(Paragraph para, double width) {
        if (!para.lineSegs.isEmpty()) {
            if ((usable.containsKey(para) ? 1 : 0) == 0) {
                boolean ok = storedLinesUsable(para, doc.docInfo);
                if (ok && (storedLinesDangling(para) || storedLinesTooWide(para))) ok = false;
                usable.put(para, ok);
            }
            if (usable.getOrDefault(para, false)) {
                final int line = lineBesidePageObject(para);
                if (line < 0) return para.lineSegs;
                ArrayList<LineSeg> fixed = brokenLines.get(para);
                if (fixed != null) return fixed;
                ArrayList<LineSeg> copy = new ArrayList<>(para.lineSegs);
                LineSeg seg = para.lineSegs.get(line).copy();
                seg.columnStart = para.lineSegs.get(line + 1).columnStart;
                seg.segmentWidth = para.lineSegs.get(line + 1).segmentWidth;
                copy.set(line, seg);
                return Maps.emplace(brokenLines, para, copy);
            }
        }
        ArrayList<LineSeg> it = brokenLines.get(para);
        if (it != null) return it;
        // [한글] 세로 위치만 낡아 버린 줄 정보라도 줄 너비가 지금과 같으면 줄을 나눈 자리는 그대로 쓰고,
        // 줄 높이와 세로 위치만 새로 잰다 (C++ 와 같음).
        if (discarded.contains(para) && !para.lineSegs.isEmpty() && storedLinesUsable(para, doc.docInfo)) {
            ParaShape ps = paraShape(para.paraShapeId);
            double segWidth = width - ps.leftMargin - ps.rightMargin;
            boolean sameWidth = true;
            for (LineSeg seg : para.lineSegs) {
                if (seg.segmentWidth > 0 && Math.abs(seg.segmentWidth - segWidth) > 100) sameWidth = false;
            }
            if (sameWidth) {
                int[] starts = new int[para.lineSegs.size()];
                for (int i = 0; i < starts.length; i++) starts[i] = para.lineSegs.get(i).textStart;
                return Maps.emplace(brokenLines, para, LineBreaker.breakLines(this, para, width, starts));
            }
        }
        return Maps.emplace(brokenLines, para, LineBreaker.breakLines(this, para, width));
    }

    /** True when lineSegs() had to break the paragraph itself. */
    public boolean synthesized(Paragraph para) {
        if (para.lineSegs.isEmpty()) return true;
        Boolean u = usable.get(para);
        if (u != null) return !u;
        return !storedLinesUsable(para, doc.docInfo);
    }

    /** [한글] 다시 잰 수식 상자(EquationRenderer.refit). 재지 않은 개체면 null. The box of an equation measured again, or null. */
    public ObjectPlacement refitted(Control control) {
        return refitted.get(control);
    }

    public ObjectPlacement keepRefitted(Control control, ObjectPlacement box, double ascent) {
        if (ascent > 0) refittedAscents.put(control, ascent);
        refitted.put(control, box);
        return box;
    }

    /**
     * [한글] 수식 상자 위 끝에서 기준선까지 (다시 잰 높이면 조판한 값, 아니면 저장된 기준선 비율).
     * From the top of an equation's box to its baseline.
     */
    public double equationAscent(EquationControl eq) {
        Double own = refittedAscents.get(eq);
        if (own != null) return own;
        return eq.placement.height * (eq.baseline > 0 && eq.baseline <= 100 ? eq.baseline : 85) / 100.0;
    }

    public ParaHeadText paraHead(Paragraph para) {
        if (!paraHeadsReady) {
            paraHeadsReady = true;
            for (Section sec : doc.sections) {
                // A section that names no outline numbering numbers its outline paragraphs
                // 1., 1.1., 1.1.1. ... (as Hancom shows them).
                int outline = sec.outlineNumberingId > 0 ? sec.outlineNumberingId : DEFAULT_OUTLINE;
                countParaHeads(sec.paragraphs, outline);
            }
            headCounters.clear();
        }
        ParaHeadText it = paraHeads.get(para);
        return it != null ? it : null;
    }

    private Numbering defaultOutline() {
        if (!defaultOutlineReady) {
            defaultOutlineReady = true;
            DocInfo info = doc.docInfo;
            for (int l = 0; l < Numbering.LEVELS; l++) {
                ParaHead h = defaultOutline.levels[l];
                if (!info.numberings.isEmpty()) {
                    h.assign(info.numberings.get(0).levels[l].copy()); // spacing and alignment
                }
                h.format = "";
                for (int k = 0; k <= l; k++) {
                    h.format += '^';
                    h.format += (char) ('1' + Math.min(k, 8));
                    h.format += '.';
                }
                h.numberFormat = 0;
                h.start = 1;
            }
        }
        return defaultOutline;
    }

    private void countParaHeads(ArrayList<Paragraph> paras, int outlineId) {
        DocInfo info = doc.docInfo;
        for (Paragraph para : paras) {
            ParaShape ps = paraShape(para.paraShapeId);
            int type = ps.headingType();
            if (type == 3) {
                int id = ps.numberingId;
                if (id >= 1 && id <= info.bullets.size()) {
                    Bullet b = info.bullets.get(id - 1);
                    ParaHeadText h = paraHeads.computeIfAbsent(para, k -> new ParaHeadText());
                    h.text = Str.repeat(bulletChar(b.bulletChar), 1);
                    h.symbolBullet = b.bulletChar >= 0xF000 && b.bulletChar <= 0xF0FF;
                    h.head = b.head;
                }
            } else if (type == 1 || type == 2) {
                int id = type == 1 ? outlineId : ps.numberingId;
                if (id == DEFAULT_OUTLINE || (id >= 1 && id <= info.numberings.size())) {
                    Numbering nb = id == DEFAULT_OUTLINE ? defaultOutline() : info.numberings.get(id - 1);
                    int level = Math.min(ps.headingLevel(), Numbering.LEVELS - 1);
                    IntList counters = headCounters.computeIfAbsent(id, k -> new IntList());
                    if (counters.isEmpty()) {
                        counters.assign(Numbering.LEVELS, 0);
                    }
                    counters.set(level, counters.get(level) == 0 ? nb.levels[level].start : counters.get(level) + 1);
                    for (int l = level + 1; l < Numbering.LEVELS; l++) {
                        counters.set(l, 0);
                    }
                    ParaHeadText h = paraHeads.computeIfAbsent(para, k -> new ParaHeadText());
                    h.text = formatParaHead(nb.levels, Numbering.LEVELS, level, counters.a);
                    h.head = nb.levels[level];
                }
            }
            for (Control c : para.controls) {
                for (ArrayList<Paragraph> list : c.lists) {
                    countParaHeads(list, outlineId);
                }
                for (Control child : c.children) {
                    for (ArrayList<Paragraph> list : child.lists) {
                        countParaHeads(list, outlineId);
                    }
                }
            }
        }
    }

    /** Number or bullet of a paragraph head given the counters of all levels (index 0 = level 1). */
    public static String formatParaHead(ParaHead[] levels, int levelCount, int level, int[] counters) {
        String f = levels[level].format;
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < f.length(); i++) {
            char c = f.charAt(i);
            if (c == '^' && i + 1 < f.length()) {
                char d = f.charAt(i + 1);
                int l = -1;
                if (d == 'N' || d == 'n') {
                    // [한글] ^N 은 윗단계 번호를 모두 이어 쓴 번호다: 1수준 "7.", 2수준 "7.1." (한컴 2024).
                    for (int k = 0; k <= level && k < levelCount; k++) {
                        int value = counters[k] > 0 ? counters[k] : levels[k].start;
                        out.append(formatNumber(value, levels[k].numberFormat));
                        out.append('.');
                    }
                    i++;
                    continue;
                } else if (d >= '1' && d <= '9') {
                    l = d - '1';
                }
                if (l >= 0 && l < levelCount) {
                    int value = counters[l] > 0 ? counters[l] : levels[l].start;
                    out.append(formatNumber(value, levels[l].numberFormat));
                    i++;
                    continue;
                }
            }
            out.append(c);
        }
        return out.toString();
    }

    /** Style the paragraph head is drawn in. */
    public CharStyle paraHeadStyle(Paragraph para, ParaHeadText head) {
        int shape = head.head != null && head.head.charShapeId >= 0
                && head.head.charShapeId < doc.docInfo.charShapes.size() ? head.head.charShapeId
                : para.charShapeAt(0);
        return style(shape, head.text.isEmpty() ? Lang.LANG_LATIN : langOf(head.text.charAt(0)));
    }

    /** Width the paragraph head takes before the text (number, its width adjustment and the gap). */
    public double paraHeadWidth(Paragraph para, ParaHeadText head) {
        CharStyle st = paraHeadStyle(para, head);
        double w = 0;
        for (int k = 0; k < head.text.length(); k++) {
            char c = head.text.charAt(k);
            w += LineLayout.advance(st, c, st.size);
        }
        // [한글] 기호 글꼴(Wingdings)의 글머리표는 글자 모양과 관계없이 한 칸(1em)을 차지한다 (한컴 2024 PDF에서 잼).
        // A bullet from a symbol font takes a full em whatever its glyph.
        if (head.symbolBullet) w = st.size * st.scaleX;
        if (head.head == null) return w;
        w += head.head.widthAdjust;
        w += head.head.textOffsetPercent ? st.size * head.head.textOffset / 100.0 : head.head.textOffset;
        return Math.max(0.0, w);
    }

    /** Unicode look of a bullet character (symbol-font code points are mapped). */
    public static char bulletChar(char c) {
        // Bullets from a symbol font (Wingdings layout in the private use area).
        if (c >= 0xF000 && c <= 0xF0FF) {
            int alike = FontSet.symbolLookAlike(c);
            return (char) (alike != 0 ? alike : 0x2022);
        }
        if (c == 0x2022) return (char) 0x25CF; // [한글] '•' 글머리표는 한컴 2024가 '●'로 찍는다 (PDF)
        if (c == 0xAD) return '-'; // soft hyphen used as a dash bullet
        return c;
    }

    /** Text of a number in an HWP number format (0 digits, 1 circled, 2/3 roman, 4/5 latin letters ...). */
    public static String formatNumber(int value, int format) {
        StringBuilder out = new StringBuilder();
        if (value == 0 && format == 0) return "0"; // [한글] 0쪽부터 세는 문서
        if (value < 1) {
            value = 1;
        }
        if (format == 1 && value <= 20) {
            out.append((char) (0x2460 + value - 1)); // circled digits
            return out.toString();
        }
        if ((format == 2 || format == 3) && value < 4000) {
            int v = value;
            for (int i = 0; i < 13; i++) {
                while (v >= VALUES[i]) {
                    String chars = UPPER[i];
                    for (int k2 = 0; k2 < chars.length(); k2++) {
                        char c = chars.charAt(k2);
                        out.append((char) (format == 2 ? c : c - 'A' + 'a'));
                    }
                    v -= VALUES[i];
                }
            }
            return out.toString();
        }
        if (format == 6 || format == 7) {
            if (value <= 26) {
                out.append((char) ((format == 6 ? 0x24B6 : 0x24D0) + value - 1));
                return out.toString();
            }
            format -= 2;
        }
        if (format == 8 || format == 9 || format == 10 || format == 11) {
            int k = (value - 1) % 14;
            if (format == 9) {
                out.append((char) (0x326E + k)); // circled syllable
            } else if (format == 11) {
                out.append((char) (0x3260 + k)); // circled jamo
            } else {
                out.append(format == 8 ? SYLLABLES.charAt(k) : JAMO.charAt(k));
            }
            return out.toString();
        }
        if (format == 15 || format == 16) {
            // [한글] 십간 (규격 표 134): 갑을병정무기경신임계 / 甲乙丙丁戊己庚辛壬癸. The ten heavenly stems.
            out.append(STEMS[format - 15][(value - 1) % 10]);
            return out.toString();
        }
        if ((format == 12 || format == 13 || format == 14) && value < 100) {
            if (format == 14 && value <= 10) {
                out.append((char) (0x3280 + value - 1)); // circled ideograph
                return out.toString();
            }
            String digits = format == 12 ? HANGUL : HANJA;
            char ten = format == 12 ? '십' : '\u5341';
            if (value >= 20) {
                out.append(digits.charAt(value / 10));
            }
            if (value >= 10) {
                out.append(ten);
            }
            if (value % 10 != 0) {
                out.append(digits.charAt(value % 10));
            }
            return out.toString();
        }
        if (format == 4 || format == 5) {
            int v = value;
            StringBuilder rev = new StringBuilder();
            while (v > 0) {
                v--;
                rev.append((char) ((format == 4 ? 'A' : 'a') + v % 26));
                v /= 26;
            }
            return Str.reversed(rev.toString());
        }
        String digits = String.valueOf(value);
        for (int k2 = 0; k2 < digits.length(); k2++) {
            char c = digits.charAt(k2);
            out.append(c);
        }
        return out.toString();
    }

    /**
     * [한글] 각주·미주 번호의 글자: 앞뒤 장식 문자와 각주 전용 번호 모양(0x80, 0x81)까지 넣는다.
     * Number of a note with its decoration; also handles the formats only notes have.
     */
    public static String formatNote(int value, NoteShape shape) {
        StringBuilder out = new StringBuilder();
        if (shape.prefix != 0) {
            out.append(shape.prefix);
        }
        if (value < 1) {
            value = 1;
        }
        if (shape.numberFormat == 0x80) {
            // [한글] 네 가지 기호가 차례로 나온다. 규격은 기호 이름을 적지 않아 흔히 쓰는 *, †, ‡, § 로 하고, 한 바퀴를
            // 돌 때마다 같은 기호를 하나씩 더 쓴다.
            // Four symbols in turn. The specification does not name them; the usual ones are used, doubled on each round.
            char symbol = "*\u2020\u2021\u00A7".charAt((value - 1) % 4);
            for (int k = Math.min(10, (value - 1) / 4 + 1); k > 0; k--) out.append(symbol);
        } else if (shape.numberFormat == 0x81 && shape.userChar != 0) {
            for (int k = Math.min(20, value); k > 0; k--) out.append(shape.userChar);
        } else {
            out.append(formatNumber(value, shape.numberFormat < 0x80 ? shape.numberFormat : 0));
        }
        if (shape.suffix != 0) {
            out.append(shape.suffix);
        }
        return out.toString();
    }

    // [한글] 문단 목록의 각주·미주 컨트롤이 어느 구역 것인지 적어 둔다.
    private void findNotes(ArrayList<Paragraph> paras, Section section, int level) {
        if (level > 16) return;
        for (Paragraph para : paras) {
            for (Control c : para.controls) {
                if (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE) {
                    noteSections.put(c, section);
                }
                for (ArrayList<Paragraph> list : c.lists) {
                    findNotes(list, section, level + 1);
                }
                for (Control child : c.children) {
                    for (ArrayList<Paragraph> list : child.lists) {
                        findNotes(list, section, level + 1);
                    }
                }
            }
        }
    }

    /**
     * [한글] 각주·미주 컨트롤이 놓인 구역의 각주(미주) 모양.
     * Note shape of the section a footnote or endnote control belongs to.
     */
    public NoteShape noteShapeOf(Control note) {
        if (!noteSectionsReady) {
            noteSectionsReady = true;
            for (Section sec : doc.sections) {
                findNotes(sec.paragraphs, sec, 0);
            }
        }
        boolean end = note.kind() == ControlKind.ENDNOTE;
        boolean itFound = noteSections.containsKey(note);
        Section it = noteSections.get(note);
        if (!itFound) return end ? endnoteShape : footnoteShape;
        return end ? it.endnoteShape : it.footnoteShape;
    }

    /** Decoded picture for a BinData id, or null when it is missing or not a supported raster image. */
    public Bitmap image(int binDataId) {
        boolean itFound = images.containsKey(binDataId);
        Bitmap it = images.get(binDataId);
        if (itFound) return it;
        Bitmap result = null;
        BinDataItem item = doc.findBinData(binDataId);
        if (item != null && !item.data.isEmpty()) {
            ByteList bytes = item.data;
            ByteList preview = new ByteList();
            if (!ImageDecoder.canDecode(item.data) && OlePreview.isOle(item.data)) {
                // OLE object: its cached presentation may be a bitmap.
                preview = OlePreview.extract(item.data);
                bytes = preview;
            }
            if (ImageDecoder.canDecode(bytes) && !WmfPlayer.isWmf(bytes) && !EmfPlayer.isEmf(bytes)) {
                try {
                    Bitmap bmp = ImageDecoder.decode(bytes);
                    long px = (long) bmp.width() * bmp.height();
                    if (imagePixels + px > MAX_CACHED_PIXELS) {
                        images.clear();
                        imagePixels = 0;
                    }
                    imagePixels += px;
                    // A vector PDF can embed the JPEG file itself instead of re-compressing pixels.
                    if (!JpegDecoder.pdfColorSpace(bytes).isEmpty()) {
                        bmp.setJpegSource(bytes.copy());
                    }
                    result = bmp;
                } catch (RuntimeException e) {
                    result = null;
                }
            }
        }
        images.put(binDataId, result);
        return result;
    }

    /**
     * WMF or EMF bytes for a BinData id (the item itself, or the preview of an OLE object),
     * or null when it holds no metafile.
     */
    public ByteList metafile(int binDataId) {
        boolean itFound = metafiles.containsKey(binDataId);
        ByteList it = metafiles.get(binDataId);
        if (itFound) return it;
        ByteList result = null;
        BinDataItem item = doc.findBinData(binDataId);
        if (item != null && !item.data.isEmpty()) {
            // [한글] SVG 그림도 여기서 넘겨 벡터로 그린다.
            if (WmfPlayer.isWmf(item.data) || EmfPlayer.isEmf(item.data) || SvgPlayer.isSvg(item.data)) {
                result = item.data.copy();
            } else if (OlePreview.isOle(item.data)) {
                ByteList preview = OlePreview.extract(item.data);
                if (WmfPlayer.isWmf(preview) || EmfPlayer.isEmf(preview)) {
                    result = preview;
                }
            }
        }
        metafiles.put(binDataId, result);
        return result;
    }

    /**
     * 미리보기가 없는 옛 차트 OLE 개체를 `width` x `height` (HWPUNIT) 상자에 맞춰 그린 WMF,
     * 차트가 아니면 null. (같은 개체·크기는 한 번만 만든다.)
     */
    public ByteList chart(int binDataId, double width, double height) {
        ChartEntry it = charts.get(binDataId);
        if (it != null && Math.abs(it.width - width) < 1 && Math.abs(it.height - height) < 1) return it.wmf;
        ChartEntry entry = new ChartEntry();
        entry.width = width;
        entry.height = height;
        BinDataItem item = doc.findBinData(binDataId);
        if (item != null && !item.data.isEmpty() && OlePreview.isOle(item.data)) {
            ByteList wmf = VtChart.render(item.data, width, height);
            if (!wmf.isEmpty()) {
                entry.wmf = wmf;
            }
        }
        charts.put(binDataId, entry.copy());
        return entry.wmf;
    }

    /** HWPX OOXML 차트 바이트를 상자에 맞춰 그린 WMF, 차트가 아니면 null. */
    public ByteList ooxmlChart(ByteList xml, double width, double height) {
        if (xml == null) return null;
        ChartEntry it = ooxmlCharts.get(xml);
        if (it != null && Math.abs(it.width - width) < 1 && Math.abs(it.height - height) < 1) return it.wmf;
        ChartEntry entry = new ChartEntry();
        entry.width = width;
        entry.height = height;
        VtChart.Data data = new VtChart.Data();
        if (VtChart.parseOoxml(xml, data)) {
            ByteList wmf = VtChart.toWmf(data, width, height);
            if (!wmf.isEmpty()) {
                entry.wmf = wmf;
            }
        }
        ooxmlCharts.put(xml, entry.copy());
        return entry.wmf;
    }

    private final Set<TableControl> nestedTables = Collections.newSetFromMap(new IdentityHashMap<>());
    private boolean nestedScanned = false;

    /**
     * [한글] 표 칸 안에 놓인 표인가: 처음 물을 때 문서의 모든 표(머리말·꼬리말·글상자 속 포함)를 따라가며
     * 칸 목록 안에서 만난 표를 모아 둔다. Whether the table sits inside a cell of another table.
     */
    public boolean nestedInCell(TableControl table) {
        if (!nestedScanned) {
            nestedScanned = true;
            ArrayList<ArrayList<Paragraph>> lists = new ArrayList<>();
            ArrayList<Boolean> inCells = new ArrayList<>();
            for (Section sec : doc.sections) {
                lists.add(sec.paragraphs);
                inCells.add(false);
            }
            while (!lists.isEmpty()) {
                ArrayList<Paragraph> list = lists.remove(lists.size() - 1);
                boolean inCell = inCells.remove(inCells.size() - 1);
                for (Paragraph p : list) {
                    for (Control c : p.controls) {
                        boolean isTable = c instanceof TableControl;
                        if (isTable && inCell) nestedTables.add((TableControl) c);
                        for (ArrayList<Paragraph> l : c.lists) {
                            lists.add(l);
                            inCells.add(isTable || inCell);
                        }
                    }
                }
            }
        }
        return nestedTables.contains(table);
    }
}
