// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.hwpx;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.crypto.OdfCrypto;
import hwpimg.io.ZipReader;
import hwpimg.model.BinDataItem;
import hwpimg.model.BinDataType;
import hwpimg.model.BorderFill;
import hwpimg.model.BorderLine;
import hwpimg.model.Bullet;
import hwpimg.model.CharShape;
import hwpimg.model.CharShapeRun;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.DocInfo;
import hwpimg.model.Document;
import hwpimg.model.EquationControl;
import hwpimg.model.FaceName;
import hwpimg.model.GenericControl;
import hwpimg.model.Lang;
import hwpimg.model.LineSeg;
import hwpimg.model.LineSpacingType;
import hwpimg.model.NoteShape;
import hwpimg.model.Numbering;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.PageBorder;
import hwpimg.model.PageDef;
import hwpimg.model.ParaHead;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.PictureControl;
import hwpimg.model.Section;
import hwpimg.model.SectionDefControl;
import hwpimg.model.ShapeGeometry;
import hwpimg.model.ShapeMath;
import hwpimg.model.SourceFormat;
import hwpimg.model.Style;
import hwpimg.model.TabDef;
import hwpimg.model.TabStop;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.Str;
import hwpimg.xml.XmlElement;
import hwpimg.xml.XmlParser;

import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] HWPX (ZIP + XML) 문서를 읽어 문서 모델로 만든다.
 *
 * Reads an HWPX package (OWPML, KS X 6101) into the same document model as HWP 5.0.
 */
public final class HwpxParser {
    private static final int MAX_NESTING = 32;
    private static final String[] LANG_NAMES = {"hangul", "latin", "hanja", "japanese", "other", "symbol", "user"};
    private static final String[] FONTFACE_LANGS = {"HANGUL", "LATIN", "HANJA", "JAPANESE", "OTHER", "SYMBOL",
            "USER"};
    private static final double[] BORDER_WIDTHS_MM = {0.1, 0.12, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.7, 1.0, 1.5,
            2.0, 3.0, 4.0, 5.0};

    // HWPX 의 DOT 은 한글의 2번 선(긴 토막), DASH 는 3번 선(점)이다 (같은 문서의 HWP 와 HWPX 에서 확인).
    // HWPX writes line 2 (long strokes) as DOT and line 3 (dots) as DASH.
    private static final String[] NAMES = {"NONE", "SOLID", "DOT", "DASH", "DASH_DOT", "DASH_DOT_DOT", "LONG_DASH",
            "CIRCLE", "DOUBLE_SLIM", "SLIM_THICK", "THICK_SLIM", "SLIM_THICK_SLIM", "WAVE", "DOUBLE_WAVE", "THICK_3D",
            "THICK_3D_REVERS", "3D", "3D_REVERS"};
    private static final String[] LINE_SHAPE_NAMES = {"SOLID", "DOT", "DASH", "DASH_DOT", "DASH_DOT_DOT", "LONG_DASH",
            "CIRCLE", "DOUBLE_SLIM", "SLIM_THICK", "THICK_SLIM", "SLIM_THICK_SLIM", "WAVE", "DOUBLEWAVE"};
    private static final String[] ALIGNS = {"LEFT", "CENTER", "RIGHT"};
    private static final String[] FORMATS = {"DIGIT", "CIRCLED_DIGIT", "ROMAN_CAPITAL", "ROMAN_SMALL",
            "LATIN_CAPITAL", "LATIN_SMALL", "CIRCLED_LATIN_CAPITAL", "CIRCLED_LATIN_SMALL", "HANGUL_SYLLABLE",
            "CIRCLED_HANGUL_SYLLABLE", "HANGUL_JAMO", "CIRCLED_HANGUL_JAMO", "HANGUL_PHONETIC", "IDEOGRAPH",
            "CIRCLED_IDEOGRAPH", "DECAGON_CIRCLE", "DECAGON_CIRCLE_HANJA"};
    private static final String[] PARSE_HEADER_NAMES = {"page", "footnote", "endnote", "pic", "tbl", "equation"};
    private static final String[] TAB_TYPES = {"LEFT", "RIGHT", "CENTER", "DECIMAL"};
    private static final String[] MARKS = {"NONE", "DOT_ABOVE", "RING_ABOVE", "CARON", "TILDE", "SIDE", "COLON",
            "GRAVE_ACCENT", "ACUTE_ACCENT", "CIRCUMFLEX", "MACRON", "HOOK_ABOVE", "DOT_BELOW"};
    private static final String[] KINDS = {"NONE", "SOLID", "DOT", "THICK", "DASH", "DASH_DOT", "DASH_DOT_DOT"};
    private static final String[] PARSE_HEADER_ALIGNS = {"JUSTIFY", "LEFT", "RIGHT", "CENTER", "DISTRIBUTE",
            "DISTRIBUTE_SPACE"};
    private static final String[] SPACING_TYPES = {"PERCENT", "FIXED", "BETWEEN_LINES", "AT_LEAST"};
    private static final String[] HEADINGS = {"NONE", "OUTLINE", "NUMBER", "BULLET"};
    private static final String[] PARSE_PARAGRAPH_ALIGNS = {"JUSTIFY", "LEFT", "RIGHT", "CENTER"};
    private static final String[] FRAMES = {"CHAR", "SHAPE_CIRCLE", "SHAPE_REVERSAL_CIRCLE", "SHAPE_RECTANGLE",
            "SHAPE_REVERSAL_RECTANGLE"};
    private static final String[] PARSE_CTRL_NAMES = {"page", "pic", "tbl", "equation"};
    private static final String[] TYPES = {"BOTH", "EVEN", "ODD", "LAST_PAGE", "OPTIONAL_PAGE"};
    private static final String[] APPLY = {"BOTH", "EVEN", "ODD"};
    private static final String[] PARSE_CTRL_TYPES = {"PAGE", "FOOTNOTE", "ENDNOTE", "PICTURE", "TABLE", "EQUATION",
            "TOTAL_PAGE"};
    private static final String[] COLUMN_TYPES = {"NEWSPAPER", "BALANCED_NEWSPAPER", "PARALLEL"};
    private static final String[] FLAGS = {"hideHeader", "hideFooter", "hideMasterPage", "hideBorder", "hideFill",
            "hidePageNum"};
    private static final String[] PARSE_CTRL_TYPES_2 = {"PAGE", "FOOTNOTE", "ENDNOTE", "PICTURE", "TABLE", "EQUATION",
            "TOTAL_PAGE"};
    private static final String[] POS = {"NONE", "TOP_LEFT", "TOP_CENTER", "TOP_RIGHT", "BOTTOM_LEFT",
            "BOTTOM_CENTER", "BOTTOM_RIGHT", "OUTSIDE_TOP", "OUTSIDE_BOTTOM", "INSIDE_TOP", "INSIDE_BOTTOM"};
    private static final String[] HATCHES = {"HORIZONTAL", "VERTICAL", "BACK_SLASH", "SLASH", "CROSS",
            "CROSS_DIAGONAL"};
    private static final String[] PARSE_FILL_TYPES = {"LINEAR", "RADIAL", "CONICAL", "SQUARE"};
    private static final String[] MODES = {"TILE", "TILE_HORZ_TOP", "TILE_HORZ_BOTTOM", "TILE_VERT_LEFT",
            "TILE_VERT_RIGHT", "TOTAL", "CENTER", "CENTER_TOP", "CENTER_BOTTOM", "LEFT_CENTER", "LEFT_TOP",
            "LEFT_BOTTOM", "RIGHT_CENTER", "RIGHT_TOP", "RIGHT_BOTTOM", "ZOOM"};
    private static final String[] EFFECTS = {"REAL_PIC", "GRAY_SCALE", "BLACK_WHITE"};
    private static final String[] READ_MATRIX_NAMES = {"e1", "e2", "e3", "e4", "e5", "e6"};
    private static final double[] IDENTITY = {1, 0, 0, 0, 1, 0};
    private static final String[] ENDS = {"NORMAL", "ARROW", "SPEAR", "CONCAVE_ARROW", "DIAMOND", "CIRCLE", "BOX"};
    private static final String[] SIZES = {"SMALL_SMALL", "SMALL_MEDIUM", "SMALL_LARGE", "MEDIUM_SMALL",
            "MEDIUM_MEDIUM", "MEDIUM_LARGE", "LARGE_SMALL", "LARGE_MEDIUM", "LARGE_LARGE"};
    private static final String[] PARSE_SHAPE_TYPES = {"NONE", "PARELLEL_LEFTTOP", "PARELLEL_RIGHTTOP",
            "PARELLEL_LEFTBOTTOM", "PARELLEL_RIGHTBOTTOM", "SHEAR_LEFTTOP", "SHEAR_RIGHTTOP", "SHEAR_LEFTBOTTOM",
            "SHEAR_RIGHTBOTTOM", "PERS_LEFTTOP", "PERS_RIGHTTOP", "PERS_LEFTBOTTOM", "PERS_RIGHTBOTTOM",
            "SCALE_NARROW", "SCALE_ENLARGE"};
    private static final String[] ARC_TYPES = {"NORMAL", "PIE", "CHORD"};
    private static final String[] VERT_REL = {"PAPER", "PAGE", "PARA"};
    private static final String[] HORZ_REL = {"PAPER", "PAGE", "COLUMN", "PARA"};
    private static final String[] V_ALIGN = {"TOP", "CENTER", "BOTTOM", "INSIDE", "OUTSIDE"};
    private static final String[] H_ALIGN = {"LEFT", "CENTER", "RIGHT", "INSIDE", "OUTSIDE"};
    private static final String[] WRAPS = {"SQUARE", "TOP_AND_BOTTOM", "BEHIND_TEXT", "IN_FRONT_OF_TEXT"};
    private static final String[] WIDTH_REL = {"PAPER", "PAGE", "COLUMN", "PARA", "ABSOLUTE"};
    private static final String[] HEIGHT_REL = {"PAPER", "PAGE", "ABSOLUTE"};
    private static final String[] SIDES = {"LEFT", "RIGHT", "TOP", "BOTTOM"};
    private static final String[] PARSE_OBJECT_EFFECTS = {"REAL_PIC", "GRAY_SCALE", "BLACK_WHITE"};
    private static final String[] FORMS = {"checkBtn", "radioBtn", "btn", "edit", "comboBox", "listBox", "scrollBar"};
    private static final String[] SHAPES = {"rect", "ellipse", "arc", "polygon", "curve", "line", "connectLine",
            "textart", "equation"};
    private static final String[] V_ALIGNS = {"TOP", "CENTER", "BOTTOM"};
    private static final String[] PARSE_OBJECT_ALIGNS = {"LEFT", "CENTER", "RIGHT"};
    private static final String[] PARSE_TABLE_V_ALIGNS = {"TOP", "CENTER", "BOTTOM"};
    private static final String[] PARA_VERTICAL_ALIGNS = {"BASELINE", "TOP", "CENTER", "BOTTOM"};

    private ZipReader zip;
    private Document doc;
    private Map<String, Integer> binDataIds = new TreeMap<>(); // manifest item id -> BinDataItem.id
    private Map<String, String> manifest = new TreeMap<>(); // item id -> href
    private boolean oldUnits = false; // [한글] xmlVersion 1.4 미만의 문단 여백 단위 (두 배 값). Doubled paragraph units.
    // [한글] 감춘 지운 글자의 번호. Ids of deletions recorded as hidden.
    private final java.util.HashSet<String> hiddenChanges = new java.util.HashSet<>();
    private boolean deletedParagraph = false; // [한글] 마지막으로 읽은 문단이 통째로 지워졌는지. Last paragraph was deleted whole.
    private int nesting = 0; // depth of paragraph lists inside objects, bounded against stack overflow

    private interface LengthFn {
        int call(XmlElement e);
    }

    private interface PutFn {
        void call(char ch, int width);
    }

    private interface MarkpenFn {
        void call(XmlElement el);
    }

    private interface MarkpenEndFn {
        void call();
    }

    private interface ToIndexFn {
        int call(long r);
    }

    private interface NoteShapeFn {
        void call(XmlElement pr, NoteShape ns);
    }

    private interface EndStyleFn {
        int call(String v, boolean[] fill);
    }

    private interface EndSizeFn {
        int call(String v);
    }

    private HwpxParser(ZipReader zip, Document doc) {
        this.zip = zip;
        this.doc = doc;
    }

    /** "#RRGGBB" / "#AARRGGBB" -&gt; HWP COLORREF 0x00BBGGRR; "none" -&gt; -1. */
    private static int parseColor(String s, int fallback) {
        if (s.isEmpty()) return fallback;
        if (s.equals("none")) return -1;
        if (s.charAt(0) != '#') return fallback;
        long v = Str.parseHex(s, 1);
        int r = 0;
        int g = 0;
        int b = 0;
        if (s.length() == 9) {
            if (v >> 24 == 0xFF) return -1; // fully transparent
            r = (int) ((v >> 16) & 0xFF);
            g = (int) ((v >> 8) & 0xFF);
            b = (int) (v & 0xFF);
        } else {
            r = (int) ((v >> 16) & 0xFF);
            g = (int) ((v >> 8) & 0xFF);
            b = (int) (v & 0xFF);
        }
        return r | (g << 8) | (b << 16);
    }

    private static int borderType(String s) {
        for (int i = 0; i < 18; i++) {
            if (s.equals(NAMES[i])) return i;
        }
        return s.isEmpty() ? 0 : 1;
    }

    private static int borderWidth(String s) {
        double mm = Str.parseDouble(s);
        int best = 0;
        double bestDiff = 1e9;
        for (int i = 0; i < 16; i++) {
            double d = mm > BORDER_WIDTHS_MM[i] ? mm - BORDER_WIDTHS_MM[i] : BORDER_WIDTHS_MM[i] - mm;
            if (d < bestDiff) {
                bestDiff = d;
                best = i;
            }
        }
        return best;
    }

    private static int indexOf(String v, String[] names, int count, int fallback) {
        for (int i = 0; i < count; i++) {
            if (v.equals(names[i])) return i;
        }
        return fallback;
    }

    private static String toU16(String s) { return s; }

    private static String dirOf(String path) {
        int slash = path.lastIndexOf('/');
        return slash == -1 ? "" : Str.substr(path, 0, slash + 1);
    }

    private static String extensionOf(String path) {
        int dot = path.lastIndexOf('.');
        return dot == -1 ? "" : path.substring(dot + 1);
    }

    /** Number format by name; footnotes and endnotes also have 0x80 (four symbols in turn) and 0x81 (the user's character). */
    // [한글] 번호 모양 이름을 HWP 5.0 의 값(규격 표 134)으로.
    private static int numberFormat(String name) {
        if (name.equals("SYMBOL")) return 0x80;
        if (name.equals("USER_CHAR")) return 0x81;
        return indexOf(name, FORMATS, 17, 0);
    }

    // [한글] 테두리/글자 선 종류를 HWP 5.0 의 값(규격 표 25: 0 실선 ... 12 물결 이중선)으로.
    private static int lineShape(String name) { return indexOf(name, LINE_SHAPE_NAMES, 13, 0); }

    // <hh:paraHead> of a numbering level or bullet.
    private static void readParaHead(XmlElement h, ParaHead head) {
        head.align = indexOf(h.attr("align", ""), ALIGNS, 3, 0);
        head.useInstWidth = !h.attr("useInstWidth", "").equals("0");
        head.autoIndent = !h.attr("autoIndent", "").equals("0");
        head.widthAdjust = h.attrInt("widthAdjust", 0);
        head.textOffsetPercent = !h.attr("textOffsetType", "").equals("HWPUNIT");
        head.textOffset = h.attrInt("textOffset", 50);
        // [한글] 길이로 적은 간격은 HWPX 의 다른 옛 길이 값처럼 두 배로 적혀 있다.
        // A distance is written doubled, like the other old HWPX lengths.
        if (!head.textOffsetPercent) head.textOffset /= 2;
        long cs = h.attrLong("charPrIDRef", -1);
        head.charShapeId = cs < 0 || cs >= 0xFFFFFFFFL ? -1 : (int) cs;
        head.numberFormat = indexOf(h.attr("numFormat", ""), FORMATS, 17, 0);
        head.start = h.attrInt("start", 1);
    }

    public static boolean isHwpx(ByteList data) {
        if (!ZipReader.isZip(data)) return false;
        try {
            ZipReader zip = new ZipReader(data.copy());
            return zip.has("Contents/header.xml") || zip.has("Contents/content.hpf");
        } catch (RuntimeException e) {
            return false;
        }
    }

    /** `password` (UTF-8) opens password-protected packages. */
    public static Document parse(ByteList data, String password) {
        ZipReader zip = new ZipReader(data.copy());
        Document doc = new Document();
        doc.format = SourceFormat.HWPX;
        HwpxParser p = new HwpxParser(zip, doc);
        // Password-protected packages list their encrypted parts in META-INF/manifest.xml.
        if (zip.has("META-INF/manifest.xml")) {
            ArrayList<OdfCrypto.Entry> entries = OdfCrypto.readManifest(zip.read("META-INF/manifest.xml"));
            if (!entries.isEmpty() && password.isEmpty()) {
                throw new HwpException(ErrorCode.ENCRYPTED, "This HWPX document needs a password");
            }
            for (OdfCrypto.Entry e : entries) {
                if (!zip.has(e.path)) continue;
                zip.replace(e.path, OdfCrypto.decrypt(e, password, zip.read(e.path)));
            }
        }
        if (zip.has("version.xml")) {
            try {
                XmlElement v = p.readXml("version.xml");
                doc.version = v.attr("major", "") + "." + v.attr("minor", "") + "." + v.attr("micro", "") + "."
                        + v.attr("buildNumber", "");
                final String xml = v.attr("xmlVersion", "");
                p.oldUnits = !xml.isEmpty() && xml.compareTo("1.4") < 0;
            } catch (RuntimeException e2) {
                doc.damaged = true;
            }
        }
        ArrayList<String> sections = new ArrayList<>();
        try {
            sections = p.readManifest();
        } catch (RuntimeException e2) {
            doc.damaged = true;
        }
        if (sections.isEmpty()) {
            // No usable manifest: take the section parts in order.
            for (int i = 0; zip.has("Contents/section" + String.valueOf(i) + ".xml"); i++) {
                sections.add("Contents/section" + String.valueOf(i) + ".xml");
            }
        }
        if (!zip.has("Contents/header.xml")) {
            if (!zip.damaged()) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "HWPX header.xml missing");
            }
            doc.damaged = true; // render the text with default shapes
        } else {
            try {
                p.parseHeader(p.readXml("Contents/header.xml"));
            } catch (RuntimeException error) {
                HwpException e = HwpException.of(error);
                if (e.code() == ErrorCode.WRONG_PASSWORD) {
                    throw error;
                }
                doc.damaged = true;
            }
        }
        for (String path : sections) {
            Section section = new Section();
            try {
                p.parseSection(p.readXml(path), section);
            } catch (RuntimeException error) {
                HwpException e = HwpException.of(error);
                if (e.code() == ErrorCode.WRONG_PASSWORD) {
                    throw error;
                }
                doc.damaged = true;
                if (section.paragraphs.isEmpty()) continue;
            }
            doc.sections.add(section);
        }
        if (zip.damaged()) {
            doc.damaged = true;
        }
        if (doc.sections.isEmpty()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "HWPX has no sections");
        }
        Document.finishSections(doc);
        return doc;
    }

    /** Reads and parses an XML part, keeping what can be read of a damaged one. */
    private XmlElement readXml(String path) {
        boolean[] complete = {true};
        ByteList bytes = zip.readSalvage(path, complete);
        boolean[] damaged = {false};
        XmlElement root = XmlParser.parseSalvage(bytes, damaged);
        if (!complete[0] || damaged[0]) {
            doc.damaged = true;
        }
        return root;
    }

    private ArrayList<String> readManifest() {
        ArrayList<String> sections = new ArrayList<>();
        String hpf = "Contents/content.hpf";
        if (zip.has(hpf)) {
            XmlElement root = readXml(hpf);
            XmlElement manifest = root.find("manifest");
            XmlElement spine = root.find("spine");
            if (manifest != null) {
                for (XmlElement item : manifest.childrenNamed("item")) {
                    String id = item.attr("id", "");
                    String href = item.attr("href", "");
                    // Hrefs are relative to the package root in practice; fall back to the hpf folder.
                    if (!zip.has(href) && zip.has(dirOf(hpf) + href)) {
                        href = dirOf(hpf) + href;
                    }
                    this.manifest.put(id, href);
                    if (Str.compare(href, 0, 8, "BinData/") == 0) {
                        BinDataItem b = new BinDataItem();
                        b.type = BinDataType.EMBEDDING;
                        b.id = doc.docInfo.binData.size() + 1;
                        b.extension = toU16(extensionOf(href));
                        if (zip.has(href)) {
                            try {
                                b.data = zip.read(href);
                            } catch (RuntimeException e) {
                                doc.damaged = true; // a damaged picture is left out
                            }
                        }
                        binDataIds.put(id, b.id);
                        doc.docInfo.binData.add(b);
                    }
                }
            }
            if (spine != null) {
                for (XmlElement ref : spine.childrenNamed("itemref")) {
                    String it = this.manifest.get(ref.attr("idref", ""));
                    if (it == null) continue;
                    String href = it;
                    int slash = href.lastIndexOf('/');
                    String file = slash == -1 ? href : href.substring(slash + 1);
                    if (Str.compare(file, 0, 7, "section") == 0 && zip.has(href)) {
                        sections.add(href);
                    }
                }
            }
        }
        if (sections.isEmpty()) {
            for (int i = 0; ; i++) {
                String path = "Contents/section" + String.valueOf(i) + ".xml";
                if (!zip.has(path)) break;
                sections.add(path);
            }
        }
        return sections;
    }

    // ----------------------------------------------------------------- header
    private void parseHeader(XmlElement head) {
        XmlElement changes = head.find("trackChanges");
        if (changes != null) {
            for (XmlElement t : changes.childrenNamed("trackChange")) {
                if (t.attr("type", "").equals("Delete") && t.attr("hide", "").equals("1")) hiddenChanges.add(t.attr("id", ""));
            }
        }
        DocInfo info = doc.docInfo;
        XmlElement begin = head.find("beginNum");
        if (begin != null) {
            for (int i = 0; i < 6; i++) {
                info.beginNumbers[i] = begin.attrInt(PARSE_HEADER_NAMES[i], 1);
            }
        }
        XmlElement refList = head.find("refList");
        if (refList == null) return;
        XmlElement faces = refList.child("fontfaces");
        if (faces != null) {
            for (XmlElement ff : faces.childrenNamed("fontface")) {
                int lang = indexOf(ff.attr("lang", ""), FONTFACE_LANGS, Lang.LANG_COUNT, -1);
                if (lang < 0) continue;
                for (XmlElement f : ff.childrenNamed("font")) {
                    FaceName fn = new FaceName();
                    fn.name = toU16(f.attr("face", ""));
                    fn.type = f.attr("type", "").equals("HFT") ? 2 : f.attr("type", "").equals("TTF") ? 1 : 0;
                    XmlElement sub = f.child("substFont");
                    if (sub != null) {
                        fn.substituteName = toU16(sub.attr("face", ""));
                    }
                    Lists.putAt(info.faceNames[lang], f.attrInt("id", 0), fn, FaceName::new);
                }
            }
        }
        XmlElement bfs = refList.child("borderFills");
        if (bfs != null) {
            for (XmlElement b : bfs.childrenNamed("borderFill")) {
                BorderFill bf = new BorderFill();
                String[] sides = {"leftBorder", "rightBorder", "topBorder", "bottomBorder"};
                BorderLine[] lines = {bf.left, bf.right, bf.top, bf.bottom};
                for (int i = 0; i < 4; i++) {
                    XmlElement s = b.child(sides[i]);
                    if (s != null) {
                        lines[i].type = borderType(s.attr("type", ""));
                        lines[i].width = borderWidth(s.attr("width", ""));
                        lines[i].color = parseColor(s.attr("color", ""), 0);
                    }
                }
                XmlElement sl = b.child("slash");
                if (sl != null) {
                    if (!sl.attr("type", "").isEmpty() && !sl.attr("type", "").equals("NONE")) {
                        bf.attr |= 2 << 2;
                    }
                }
                XmlElement bs = b.child("backSlash");
                if (bs != null) {
                    if (!bs.attr("type", "").isEmpty() && !bs.attr("type", "").equals("NONE")) {
                        bf.attr |= 2 << 5;
                    }
                }
                XmlElement d = b.child("diagonal");
                if (d != null) {
                    bf.diagonal.type = borderType(d.attr("type", ""));
                    bf.diagonal.width = borderWidth(d.attr("width", ""));
                    bf.diagonal.color = parseColor(d.attr("color", ""), 0);
                }
                int[] alpha = {0};
                parseFill(b, bf, alpha);
                // HWPX borderFill ids are 1-based like HWP references; store at id - 1.
                Lists.putAt(info.borderFills, b.attrInt("id", 1) - 1, bf, BorderFill::new);
            }
        }
        XmlElement tps = refList.child("tabProperties");
        if (tps != null) {
            for (XmlElement t : tps.childrenNamed("tabPr")) {
                TabDef td = new TabDef();
                td.autoTabLeft = t.attrInt("autoTabLeft", 0) != 0;
                td.autoTabRight = t.attrInt("autoTabRight", 0) != 0;
                for (XmlElement c : t.children) {
                    XmlElement item = null;
                    boolean doubled = false;
                    if (c.is("tabItem")) {
                        item = c;
                        doubled = !item.attr("unit", "").equals("HWPUNIT");
                    } else if (c.is("switch")) {
                        // <hp:case> (HwpUnitChar) holds HWPUNIT, <hp:default> doubled values.
                        XmlElement cs = c.child("case");
                        if (cs != null) {
                            item = cs.child("tabItem");
                        }
                        if (item == null) {
                            XmlElement d = c.child("default");
                            if (d != null) {
                                item = d.child("tabItem");
                            }
                            doubled = true;
                        }
                    }
                    if (item == null) continue;
                    TabStop stop = new TabStop();
                    stop.position = item.attrInt("pos", 0) / (doubled ? 2 : 1);
                    stop.type = indexOf(item.attr("type", ""), TAB_TYPES, 4, 0);
                    String leader = item.attr("leader", "");
                    stop.leader = leader.isEmpty() ? 0 : borderType(leader);
                    td.stops.add(stop);
                }
                Lists.putAt(info.tabDefs, t.attrInt("id", 0), td, TabDef::new);
            }
        }
        XmlElement cps = refList.child("charProperties");
        if (cps != null) {
            for (XmlElement c : cps.childrenNamed("charPr")) {
                CharShape cs = new CharShape();
                cs.baseSize = c.attrInt("height", 1000);
                // [한글] 한컴의 글자 크기 상한(4096pt)을 넘는 값은 깨진 값이다. 그대로 쓰면 쪽이 수만 개로 늘어난다.
                // A size beyond the 4096 pt Hancom allows is a damaged value and would open thousands of pages.
                if (cs.baseSize > 409600) cs.baseSize = 1000;
                cs.textColor = parseColor(c.attr("textColor", ""), 0);
                cs.shadeColor = parseColor(c.attr("shadeColor", ""), -1);
                cs.borderFillId = c.attrInt("borderFillIDRef", 0);
                String[] tables = {"fontRef", "ratio", "spacing", "relSz", "offset"};
                int[][] targets = {cs.faceIds, cs.ratios, cs.spacings, cs.relSizes, cs.offsets};
                int[] defaults = {0, 100, 0, 100, 0};
                for (int t = 0; t < 5; t++) {
                    XmlElement e = c.child(tables[t]);
                    for (int l = 0; l < Lang.LANG_COUNT; l++) {
                        targets[t][l] = e != null ? e.attrInt(LANG_NAMES[l], defaults[t]) : defaults[t];
                    }
                }
                long attr = 0;
                if (c.child("italic") != null) {
                    attr |= 0x1;
                }
                if (c.child("bold") != null) {
                    attr |= 0x2;
                }
                XmlElement u = c.child("underline");
                if (u != null) {
                    String type = u.attr("type", "");
                    if (type.equals("BOTTOM")) {
                        attr |= 1L << 2;
                    } else if (type.equals("CENTER")) {
                        attr |= 2L << 2;
                    } else if (type.equals("TOP")) {
                        attr |= 3L << 2;
                    }
                    attr |= (long) lineShape(u.attr("shape", "")) << 4;
                    cs.underlineColor = parseColor(u.attr("color", ""), 0);
                }
                XmlElement s = c.child("strikeout");
                if (s != null) {
                    String shape = s.attr("shape", "");
                    if (!shape.isEmpty() && !shape.equals("NONE") && !shape.equals("3D")) {
                        attr |= 1L << 18;
                        attr |= (long) lineShape(shape) << 26;
                    }
                    cs.strikeColor = parseColor(s.attr("color", ""), 0);
                }
                {
                    // [한글] 강조점: HWP 글자 모양 비트 21-24 와 같은 번호로 넣는다.
                    String[] marks = {"NONE", "DOT_ABOVE", "RING_ABOVE", "TILDE", "CARON", "SIDE", "COLON",
                        "GRAVE_ACCENT", "ACUTE_ACCENT", "CIRCUMFLEX", "MACRON", "HOOK_ABOVE", "DOT_BELOW"};
                    long mark = indexOf(c.attr("symMark"), marks, 13, 0);
                    attr |= mark << 21;
                }
                // [한글] 외곽선(8~10), 그림자(11~12), 양각(13), 음각(14)도 HWP 5.0 의 비트 자리에 둔다 (규격 표 35).
                XmlElement o = c.child("outline");
                if (o != null) {
                    attr |= (long) indexOf(o.attr("type", ""), KINDS, 7, 0) << 8;
                }
                XmlElement sh = c.child("shadow");
                if (sh != null) {
                    String type = sh.attr("type", "");
                    attr |= (type.equals("DROP") ? 1L : type.equals("CONTINUOUS") || type.equals("CONT") ? 2L
                            : 0L) << 11;
                    cs.shadowColor = parseColor(sh.attr("color", ""), 0xB2B2B2);
                    cs.shadowX = sh.attrInt("offsetX", 10);
                    cs.shadowY = sh.attrInt("offsetY", 10);
                }
                if (c.child("emboss") != null) {
                    attr |= 1L << 13;
                }
                if (c.child("engrave") != null) {
                    attr |= 1L << 14;
                }
                if (c.child("supscript") != null) {
                    attr |= 1L << 15;
                }
                if (c.child("subscript") != null) {
                    attr |= 1L << 16;
                }
                // [한글] 글꼴에 어울리는 빈칸(HWP 글자 모양 비트 25)과 커닝(비트 30)도 같은 비트에 둔다.
                if (c.attr("useFontSpace", "").equals("1")) {
                    attr |= 1L << 25;
                }
                if (c.attr("useKerning", "").equals("1")) {
                    attr |= 1L << 30;
                }
                cs.attr = attr;
                Lists.putAt(info.charShapes, c.attrInt("id", 0), cs, CharShape::new);
            }
        }
        XmlElement pps = refList.child("paraProperties");
        if (pps != null) {
            int[] baseSize = {1000}; // 바탕글 글자 크기
            XmlElement styles = refList.child("styles");
            if (styles != null) {
                for (XmlElement st : styles.childrenNamed("style")) {
                    if (st.attrInt("id", -1) != 0) continue;
                    int id = Math.max(0, st.attrInt("charPrIDRef", 0));
                    if (id < info.charShapes.size()) {
                        baseSize[0] = info.charShapes.get(id).baseSize;
                    }
                }
            }
            for (XmlElement p : pps.childrenNamed("paraPr")) {
                ParaShape ps = new ParaShape();
                int align = 0;
                XmlElement a = p.child("align");
                if (a != null) {
                    align = indexOf(a.attr("horizontal", ""), PARSE_HEADER_ALIGNS, 6, 0);
                }
                ps.attr1 = (long) align << 2;
                // [한글] 문단 세로 정렬(글꼴 기준·위·가운데·아래)도 HWP 5.0 의 비트 20-21 에 둔다.
                // Vertical alignment of the characters in a line, at its HWP 5.0 bits.
                if (a != null) ps.attr1 |= (long) indexOf(a.attr("vertical", ""), PARA_VERTICAL_ALIGNS, 4, 0) << 20;
                ps.tabDefId = p.attrInt("tabPrIDRef", 0);
                // [한글] 줄 나눔 기준과 공백 최소값을 HWP 5.0 의 속성 비트와 같은 자리에 넣는다.
                // 같은 문서를 HWP 와 HWPX 로 저장한 쌍(공개 표본 1만여 문단)에서 확인한 대응:
                //  - 라틴 문자(breakLatinWord): KEEP_WORD 0, HYPHENATION 1, BREAK_WORD 2 (비트 5-6)
                //  - 그 밖의 문자(breakNonLatinWord): KEEP_WORD 1, BREAK_WORD 0 (비트 7)
                //  - condense(공백 최소값 %): 비트 9-15
                // Line-break units and the minimum space, at the bits HWP 5.0 uses for them (mapping
                // checked on documents saved in both formats).
                XmlElement b = p.child("breakSetting");
                if (b != null) {
                    String latin = b.attr("breakLatinWord", "");
                    long latinUnit = latin.equals("HYPHENATION") ? 1 : latin.equals("BREAK_WORD") ? 2 : 0;
                    long otherUnit = b.attr("breakNonLatinWord", "").equals("BREAK_WORD") ? 0 : 1;
                    ps.attr1 |= (latinUnit << 5) | (otherUnit << 7);
                    // [한글] 쪽 나눔 설정은 HWP 5.0 과 같은 비트에 둔다: 외톨이줄 보호 16, 다음 문단과 함께 17,
                    // 문단 보호 18, 문단 앞에서 항상 쪽 나눔 19. Page-break settings at their HWP 5.0 bits.
                    if (b.attr("widowOrphan", "").equals("1")) {
                        ps.attr1 |= 1L << 16;
                    }
                    if (b.attr("keepWithNext", "").equals("1")) {
                        ps.attr1 |= 1L << 17;
                    }
                    if (b.attr("keepLines", "").equals("1")) {
                        ps.attr1 |= 1L << 18;
                    }
                    if (b.attr("pageBreakBefore", "").equals("1")) {
                        ps.attr1 |= 1L << 19;
                    }
                    // [한글] 한 줄로 입력: 속성2 비트 0-1 (표 45). Keep on one line: bits 0-1 of attribute 2.
                    if (b.attr("lineWrap", "").equals("SQUEEZE")) {
                        ps.attr2 |= 1;
                    }
                }
                ps.attr1 |= (long) Math.max(0, Math.min(127, p.attrInt("condense", 0))) << 9;
                // [한글] 편집 용지의 줄 격자 사용: HWP 5.0 의 8번 비트. Snap to the line grid (bit 8).
                if (p.attr("snapToGrid", "").equals("1")) ps.attr1 |= 1L << 8;
                // The first <margin>/<lineSpacing> found is the <hp:case> branch (HWPUNIT values).
                // [한글] 여백과 줄 간격은 <hp:switch> 안의 HwpUnitChar 값이 HWPUNIT 이고, switch 없이 바로 적힌 값은 옛 형식
                // (xmlVersion 1.4 미만)에서만 HWP 5 처럼 두 배 값이다 (저장된 줄 너비와 한컴 PDF로 확인, n014 문서). 1.4 부터는
                // 적힌 그대로다 (한컴 2020 PDF로 확인).
                // Values written directly in <hh:paraPr>, outside <hp:switch>, are doubled as in HWP 5 in files
                // older than xmlVersion 1.4 only.
                // [한글] 옛 형식에서 switch 안의 두 값이 어긋나면 한컴은 기본 분기(두 배 값)를 읽는다 (issue8474의 한컴 2020 PDF).
                // In those old files Hancom reads the default branch (doubled values) of a switch.
                XmlElement branches = p.child("switch");
                XmlElement fallback = oldUnits && branches != null ? branches.child("default") : null;
                boolean doubled = oldUnits && (p.child("margin") != null
                        || (fallback != null && fallback.child("margin") != null));
                int marginScale = doubled ? 2 : 1;
                XmlElement margins = fallback != null && fallback.child("margin") != null ? fallback.child("margin")
                        : p.find("margin");
                // [한글] 단위가 CHAR(글자)인 값은 1/100 글자이고, 한 글자는 바탕글(첫 스타일) 글자 크기의 반이다 (issue7816의 한컴 2020 PDF:
                // 바탕글 10pt에서 500은 25pt, 20pt에서는 50pt).
                // Values in CHAR units are hundredths of a character half as wide as the size of the first style.
                LengthFn length = (e) -> {
                    int v = e.attrInt("value", 0);
                    if (!e.attr("unit", "").equals("CHAR")) return v;
                    return (int) ((long) v * baseSize[0] / 200);
                };
                XmlElement m = margins;
                if (m != null) {
                    XmlElement e = m.child("intent");
                    if (e != null) {
                        ps.indent = length.call(e);
                    }
                    XmlElement e2 = m.child("left");
                    if (e2 != null) {
                        ps.leftMargin = length.call(e2);
                    }
                    XmlElement e3 = m.child("right");
                    if (e3 != null) {
                        ps.rightMargin = length.call(e3);
                    }
                    XmlElement e4 = m.child("prev");
                    if (e4 != null) {
                        ps.spacingBefore = length.call(e4);
                    }
                    XmlElement e5 = m.child("next");
                    if (e5 != null) {
                        ps.spacingAfter = length.call(e5);
                    }
                    ps.indent /= marginScale;
                    ps.leftMargin /= marginScale;
                    ps.rightMargin /= marginScale;
                    ps.spacingBefore /= marginScale;
                    ps.spacingAfter /= marginScale;
                }
                XmlElement ls = p.find("lineSpacing");
                if (ls != null) {
                    String type = ls.attr("type", "");
                    if (type.equals("SPACE_ONLY") || type.equals("SPACEONLY")) {
                        type = "BETWEEN_LINES";
                    }
                    ps.lineSpacingType = LineSpacingType.fromValue(indexOf(type, SPACING_TYPES, 4, 0));
                    ps.lineSpacing = ls.attrInt("value", 160);
                    if (ps.lineSpacingType != LineSpacingType.PERCENT && oldUnits && p.child("lineSpacing") != null) ps.lineSpacing /= 2;
                }
                XmlElement b2 = p.child("border");
                if (b2 != null) {
                    ps.borderFillId = b2.attrInt("borderFillIDRef", 0);
                    ps.borderSpacing[0] = b2.attrInt("offsetLeft", 0);
                    ps.borderSpacing[1] = b2.attrInt("offsetRight", 0);
                    ps.borderSpacing[2] = b2.attrInt("offsetTop", 0);
                    ps.borderSpacing[3] = b2.attrInt("offsetBottom", 0);
                }
                XmlElement h = p.child("heading");
                if (h != null) {
                    long type = indexOf(h.attr("type", ""), HEADINGS, 4, 0);
                    long level = Math.max(0, Math.min(7, h.attrInt("level", 0)));
                    ps.attr1 |= (type << 23) | (level << 25);
                    ps.numberingId = h.attrInt("idRef", 0);
                }
                Lists.putAt(info.paraShapes, p.attrInt("id", 0), ps, ParaShape::new);
            }
        }
        XmlElement nbs = refList.child("numberings");
        if (nbs != null) {
            for (XmlElement n : nbs.childrenNamed("numbering")) {
                Numbering nb = new Numbering();
                for (XmlElement h : n.childrenNamed("paraHead")) {
                    int level = h.attrInt("level", 1) - 1;
                    if (level < 0 || level >= Numbering.LEVELS) continue;
                    readParaHead(h, nb.levels[level]);
                    nb.levels[level].format = toU16(h.allText());
                }
                Lists.putAt(info.numberings, n.attrInt("id", 1) - 1, nb, Numbering::new);
            }
        }
        XmlElement bls = refList.child("bullets");
        if (bls != null) {
            for (XmlElement b : bls.childrenNamed("bullet")) {
                Bullet bl = new Bullet();
                XmlElement h = b.child("paraHead");
                if (h != null) {
                    readParaHead(h, bl.head);
                }
                String ch = toU16(b.attr("char", ""));
                if (!ch.isEmpty()) {
                    bl.bulletChar = ch.charAt(0);
                }
                Lists.putAt(info.bullets, b.attrInt("id", 1) - 1, bl, Bullet::new);
            }
        }
        XmlElement styles = refList.child("styles");
        if (styles != null) {
            for (XmlElement s : styles.childrenNamed("style")) {
                Style st = new Style();
                st.name = toU16(s.attr("name", ""));
                st.englishName = toU16(s.attr("engName", ""));
                st.type = s.attr("type", "").equals("CHAR") ? 1 : 0;
                st.paraShapeId = s.attrInt("paraPrIDRef", 0);
                st.charShapeId = s.attrInt("charPrIDRef", 0);
                Lists.putAt(info.styles, s.attrInt("id", 0), st, Style::new);
            }
        }
    }

    // ---------------------------------------------------------------- section
    private void parseSection(XmlElement sec, Section section) {
        section.paragraphs = parseParagraphs(sec);
        for (Paragraph p : section.paragraphs) {
            for (Control c : p.controls) {
                if (c.kind() == ControlKind.SECTION_DEF) {
                    section.pageDef = ((SectionDefControl) c).pageDef.copy();
                    section.hideFirstEmptyLine = ((SectionDefControl) c).hideFirstEmptyLine;
                    section.outlineNumberingId = ((SectionDefControl) c).outlineNumberingId;
                    section.sectionDef = (SectionDefControl) c;
                    section.pageBorder = ((SectionDefControl) c).pageBorder.copy();
                    section.endnoteShape = ((SectionDefControl) c).endnoteShape.copy();
                    section.footnoteShape = ((SectionDefControl) c).footnoteShape.copy();
                    return;
                }
            }
        }
    }

    private ArrayList<Paragraph> parseParagraphs(XmlElement container) {
        ArrayList<Paragraph> out = new ArrayList<>();
        if (nesting >= MAX_NESTING) {
            doc.damaged = true; // objects nested deeper than any real document: bounds the stack
            return out;
        }
        nesting++;
        java.util.List<XmlElement> elements = container.childrenNamed("p");
        for (XmlElement p : elements) {
            try {
                Paragraph para = parseParagraph(p);
                // [한글] 감춘 삭제가 문단 끝까지 덮어 남은 것이 없는 문단은 줄도 차지하지 않는다 (한컴 PDF로 확인).
                // A paragraph deleted whole, its end included, takes no line.
                if (deletedParagraph && (!out.isEmpty() || p != elements.get(elements.size() - 1))) continue;
                out.add(para);
            } catch (RuntimeException e) {
                nesting--;
                throw e;
            }
        }
        nesting--;
        return out;
    }

    private Paragraph parseParagraph(XmlElement p) {
        Paragraph para = new Paragraph();
        para.paraShapeId = p.attrInt("paraPrIDRef", 0);
        para.styleId = p.attrInt("styleIDRef", 0);
        if (p.attr("pageBreak", "").equals("1")) {
            para.breakType |= 0x4;
        }
        if (p.attr("columnBreak", "").equals("1")) {
            para.breakType |= 0x8;
        }
        IntList rawPos = new IntList(); // same position units as HWP 5.0 (controls take 8)
        int[] raw = {0};
        // 안내문뿐인 누름틀(CLICK_HERE, dirty="0")의 id 들: 그 안의 글자는 인쇄되지 않으므로 넣지 않는다.
        // raw 위치는 계속 세어 줄 정보(textpos)와의 대응은 유지한다.
        ArrayList<String> guideIds = new ArrayList<>();
        // [한글] 감춘 것으로 저장된 지운 글자(hide="1")도 인쇄되지 않으므로 넣지 않는다 (한컴 PDF로 확인).
        // Deleted text recorded as hidden is not printed either.
        boolean[] hiddenDelete = {false};
        boolean[] endDeleted = {false}; // 감춘 삭제가 문단 끝까지 덮는다
        PutFn put = (ch, width) -> {
            if (!guideIds.isEmpty() || hiddenDelete[0]) {
                para.reflow = true;
                raw[0] += width;
                return;
            }
            para.text += ch;
            rawPos.add(raw[0]);
            raw[0] += width;
        };
        // Highlighter pen: <hp:markpenBegin color="#RRGGBB"/> ... <hp:markpenEnd/>.
        int[] penStart = {-1};
        int[] penColor = {0};
        MarkpenFn markpen = (el) -> {
            penStart[0] = para.text.length();
            penColor[0] = parseColor(el.attr("color", ""), 0);
        };
        MarkpenEndFn markpenEnd = () -> {
            int end = para.text.length();
            if (penStart[0] >= 0 && end > penStart[0]) {
                para.highlights.add(new Paragraph.Highlight(penStart[0], end, penColor[0]));
            }
            penStart[0] = -1;
        };
        // [한글] 변경 추적: insertBegin/End, deleteBegin/End. 끝 표시가 없으면 문단 끝까지, 시작 없이 끝만
        // 있으면 문단 처음부터로 본다.
        int[] changeStart = {-1, -1, -1};
        java.util.function.Predicate<XmlElement> changeMark = (el) -> {
            int type = 0;
            boolean begin = false;
            if (el.is("insertBegin")) {
                type = 1;
                begin = true;
            } else if (el.is("insertEnd")) {
                type = 1;
            } else if (el.is("deleteBegin")) {
                type = 2;
                begin = true;
            } else if (el.is("deleteEnd")) {
                type = 2;
            }
            if (type == 0) return false;
            if (type == 2 && hiddenChanges.contains(el.attr("TcId", ""))) {
                hiddenDelete[0] = begin;
                if (!begin) endDeleted[0] = el.attr("paraend", "").equals("1");
                return true;
            }
            int at = para.text.length();
            if (begin) {
                changeStart[type] = at;
            } else {
                int start = changeStart[type] >= 0 ? changeStart[type] : 0;
                if (at > start) para.trackChanges.add(new Paragraph.TrackChange(start, at, type));
                changeStart[type] = -1;
            }
            return true;
        };
        for (XmlElement runPtr : p.children) {
            XmlElement run = runPtr;
            if (run.isText() || !run.is("run")) continue;
            CharShapeRun csr = new CharShapeRun();
            csr.start = para.text.length();
            csr.charShapeId = run.attrInt("charPrIDRef", 0);
            if (para.charShapeRuns.isEmpty() || Lists.back(para.charShapeRuns).charShapeId != csr.charShapeId) {
                if (!para.charShapeRuns.isEmpty() && Lists.back(para.charShapeRuns).start == csr.start) {
                    Lists.back(para.charShapeRuns).charShapeId = csr.charShapeId;
                } else {
                    para.charShapeRuns.add(csr);
                }
            }
            for (XmlElement itemPtr : run.children) {
                XmlElement item = itemPtr;
                if (item.isText()) continue;
                if (changeMark.test(item)) {
                    // 변경 추적 표시 (위에서 범위로 기록)
                } else if (item.is("markpenBegin")) {
                    markpen.call(item);
                } else if (item.is("markpenEnd")) {
                    markpenEnd.call();
                } else if (item.is("t")) {
                    for (XmlElement tPtr : item.children) {
                        XmlElement t = tPtr;
                        if (t.isText()) {
                            String chars = toU16(t.text);
                            for (int k2 = 0; k2 < chars.length(); k2++) {
                                char ch = chars.charAt(k2);
                                put.call(ch, 1);
                            }
                        } else if (t.is("tab")) {
                            put.call('\t', 8);
                        } else if (t.is("lineBreak")) {
                            put.call('\n', 1);
                        } else if (t.is("nbSpace")) {
                            put.call((char) 0x00A0, 1);
                        } else if (t.is("fwSpace")) {
                            put.call((char) 0x2007, 1);
                        } else if (t.is("hypen") || t.is("hyphen")) {
                            // [한글] 하이픈 (한컴은 hypen 으로 씀): 글자 자리 하나를 차지하고, 줄 끝에서만 '-' 로 보인다.
                            put.call(Document.SOFT_HYPHEN, 1);
                        } else if (changeMark.test(t)) {
                            // 변경 추적 표시
                        } else if (t.is("markpenBegin")) {
                            markpen.call(t);
                        } else if (t.is("markpenEnd")) {
                            markpenEnd.call();
                        } else {
                            // markpen, insertBegin, titleMark, ... : keep their text, if any
                            String chars = toU16(t.allText());
                            for (int k2 = 0; k2 < chars.length(); k2++) {
                                char ch = chars.charAt(k2);
                                put.call(ch, 1);
                            }
                        }
                    }
                } else if (item.is("dutmal")) {
                    // 덧말: 본문 글자는 문단 글자로 (HWP 처럼 컨트롤 한 개 = 8 위치), 덧말은 범위로.
                    Paragraph.Ruby ruby = new Paragraph.Ruby();
                    ruby.start = para.text.length();
                    XmlElement mainEl = item.child("mainText");
                    XmlElement subEl = item.child("subText");
                    if (mainEl != null) {
                        String chars = toU16(mainEl.allText());
                        for (int k2 = 0; k2 < chars.length(); k2++) {
                            char ch = chars.charAt(k2);
                            if (ch >= 32) {
                                put.call(ch, 0);
                            }
                        }
                    }
                    raw[0] += 8;
                    ruby.end = para.text.length();
                    if (subEl != null) {
                        String chars = toU16(subEl.allText());
                        for (int k2 = 0; k2 < chars.length(); k2++) {
                            char ch = chars.charAt(k2);
                            if (ch >= 32) {
                                ruby.text += ch;
                            }
                        }
                    }
                    ruby.position = item.attr("posType", "").equals("BOTTOM") ? 1 : 0;
                    ruby.sizeRatio = item.attrInt("szRatio", 0);
                    ruby.align = indexOf(item.attr("align", ""), PARSE_PARAGRAPH_ALIGNS, 4, 3);
                    if (!ruby.text.isEmpty() && ruby.end > ruby.start) {
                        para.rubies.add(ruby);
                    }
                } else if (item.is("compose")) {
                    // Overlapping characters, drawn in one character cell.
                    GenericControl c = new GenericControl(ControlKind.COMPOSE, 0);
                    String chars = toU16(item.attr("composeText", ""));
                    for (int k2 = 0; k2 < chars.length(); k2++) {
                        char ch = chars.charAt(k2);
                        if (ch >= 32) {
                            c.composeText += ch;
                        }
                    }
                    c.composeFrame = indexOf(item.attr("circleType", ""), FRAMES, 5, 0);
                    c.composeSpread = item.attr("composeType", "").equals("SPREAD");
                    para.controls.add(c);
                    put.call(Document.FIELD_CHAR, 8);
                } else if (item.is("secPr") || item.is("ctrl")) {
                    Control c = parseCtrl(item);
                    if (c != null) {
                        para.controls.add(c);
                        raw[0] += 8;
                    }
                    if (item.is("ctrl")) {
                        for (XmlElement sub : item.children) {
                            if (sub.isText()) continue;
                            if (sub.is("fieldBegin")) {
                                if (!guideIds.isEmpty() || (sub.attr("type", "").equals("CLICK_HERE")
                                        && sub.attr("dirty", "").equals("0"))) {
                                    guideIds.add(sub.attr("id", ""));
                                }
                            } else if (sub.is("fieldEnd") && !guideIds.isEmpty()) {
                                String ref = sub.attr("beginIDRef", "");
                                for (int k = guideIds.size(); k-- > 0; ) {
                                    if (guideIds.get(k).equals(ref)) {
                                        Lists.resize(guideIds, k, () -> "");
                                        break;
                                    }
                                }
                            }
                            Control c2 = parseCtrl(sub);
                            if (c2 != null) {
                                para.controls.add(c2);
                                if (Document.isFieldControl(c2.kind())) {
                                    put.call(Document.FIELD_CHAR, 8);
                                } else {
                                    raw[0] += 8;
                                }
                            } else {
                                // [한글] 필드 시작/끝, 책갈피처럼 그리지 않는 컨트롤도 줄 위치(textpos)에서는 8 자리다.
                                // Controls we do not draw still take 8 text positions.
                                raw[0] += 8;
                            }
                        }
                    }
                } else {
                    // <hp:switch>: newer objects (hp:chart) in <hp:case> with a fallback in <hp:default>.
                    // The fallback (an OLE object with its preview) is the one we can draw.
                    XmlElement target = item;
                    if (item.is("switch")) {
                        XmlElement branch = item.child("default");
                        if (branch == null) {
                            branch = item.child("case");
                        }
                        target = null;
                        if (branch != null) {
                            for (XmlElement c : branch.children) {
                                if (!c.isText()) {
                                    target = c;
                                    break;
                                }
                            }
                        }
                        if (target == null) continue;
                    }
                    Control obj = parseObject(target);
                    if (hiddenDelete[0]) {
                        raw[0] += 8; // 지운 것으로 감춘 개체는 그리지 않는다
                        para.reflow = true;
                        continue;
                    }
                    if (obj != null && item.is("switch") && obj.kind() == ControlKind.PICTURE) {
                        // 대체 OLE 에 미리보기가 없을 때를 위해 hp:case 의 OOXML 차트도 붙여 둔다.
                        PictureControl pic = (PictureControl) obj;
                        XmlElement cs = item.child("case");
                        XmlElement ch = cs != null ? cs.child("chart") : null;
                        if (pic.chartXml == null && ch != null) {
                            String ref = ch.attr("chartIDRef", "");
                            if (!ref.isEmpty() && zip.has(ref)) {
                                boolean[] complete = {true};
                                ByteList bytes = zip.readSalvage(ref, complete);
                                if (!bytes.isEmpty()) {
                                    pic.chartXml = bytes;
                                }
                            }
                        }
                    }
                    if (obj != null) {
                        para.controls.add(obj);
                        put.call(Document.OBJECT_CHAR, 8);
                    }
                }
            }
        }
        for (int type = 1; type <= 2; type++) {
            int end = para.text.length();
            if (changeStart[type] >= 0 && end > changeStart[type]) {
                para.trackChanges.add(new Paragraph.TrackChange(changeStart[type], end, type));
            }
        }
        ToIndexFn toIndex = (r) -> {
            int i = 0;
            while (i < rawPos.size() && rawPos.get(i) < r) {
                i++;
            }
            return i;
        };
        XmlElement segs = p.child("linesegarray");
        if (segs != null) {
            for (XmlElement s : segs.childrenNamed("lineseg")) {
                LineSeg ls = new LineSeg();
                ls.textStart = toIndex.call(s.attrLong("textpos", 0));
                ls.vertPos = s.attrInt("vertpos", 0);
                ls.lineHeight = s.attrInt("vertsize", 0);
                ls.textHeight = s.attrInt("textheight", 0);
                ls.baselineGap = s.attrInt("baseline", 0);
                ls.lineSpacing = s.attrInt("spacing", 0);
                ls.columnStart = s.attrInt("horzpos", 0);
                ls.segmentWidth = s.attrInt("horzsize", 0);
                ls.flags = s.attrLong("flags", 0);
                para.lineSegs.add(ls);
            }
        }
        // [한글] HWPX에는 '다단 나누기' 표시가 따로 없어, 단 나누기 문단이 자기 단 정의를 품으면 다단 나누기다
        // (지금까지의 내용 아래에서 새 단 구역을 시작, m068의 한컴 2024 PDF).
        // HWPX has no mark of its own for a column-region break: a column break whose paragraph defines columns is one.
        if ((para.breakType & 0xC) == 0x8) {
            for (Control c : para.controls) {
                if (c.kind() == ControlKind.COLUMN_DEF) para.breakType = (para.breakType & ~0x8) | 0x2;
            }
        }
        deletedParagraph = endDeleted[0] && para.text.isEmpty() && para.controls.isEmpty();
        return para;
    }

    private Control parseCtrl(XmlElement el) {
        if (el.is("secPr")) {
            SectionDefControl sec = new SectionDefControl();
            sec.columnGap = el.attrInt("spaceColumns", 0);
            XmlElement grid = el.child("grid");
            if (grid != null) sec.lineGrid = grid.attrInt("lineGrid", 0);
            {
                String dir = el.attr("textDirection");
                sec.textDirection = dir.equals("VERTICAL") ? 1 : dir.equals("VERTICALALL") ? 2 : 0;
            }
            XmlElement vis = el.child("visibility");
            if (vis != null) {
                sec.hideFirstEmptyLine = vis.attr("hideFirstEmptyLine", "").equals("1");
                if (vis.attr("hideFirstHeader", "").equals("1")) {
                    sec.firstPageHide |= 1;
                }
                if (vis.attr("hideFirstFooter", "").equals("1")) {
                    sec.firstPageHide |= 2;
                }
                if (vis.attr("hideFirstMasterPage", "").equals("1")) {
                    sec.firstPageHide |= 4;
                }
                if (vis.attr("border", "").equals("HIDE_FIRST")) {
                    sec.firstPageHide |= 8;
                }
                if (vis.attr("fill", "").equals("HIDE_FIRST")) {
                    sec.firstPageHide |= 16;
                }
                if (vis.attr("border", "").equals("SHOW_FIRST")) {
                    sec.firstPageOnly |= 8;
                }
                if (vis.attr("fill", "").equals("SHOW_FIRST")) {
                    sec.firstPageOnly |= 16;
                }
                if (vis.attr("hideFirstPageNum", "").equals("1")) {
                    sec.firstPageHide |= 32;
                }
            }
            sec.outlineNumberingId = el.attrInt("outlineShapeIDRef", 0);
            XmlElement start = el.child("startNum");
            if (start != null) {
                for (int i = 0; i < 4; i++) {
                    sec.startNumbers[i] = start.attrInt(PARSE_CTRL_NAMES[i], 0);
                }
            }
            // Master pages live in their own parts (Contents/masterpageN.xml).
            for (XmlElement mp : el.childrenNamed("masterPage")) {
                String id = mp.attr("idRef", "");
                String it = manifest.get(id);
                String path = it != null ? it : "Contents/" + id + ".xml";
                if (!zip.has(path)) continue;
                XmlElement root = XmlParser.parse(zip.read(path));
                XmlElement list = root.is("subList") ? root : root.find("subList");
                if (list == null) continue;
                sec.masterPageTypes.add(indexOf(root.attr("type", ""), TYPES, 5, 0));
                // [한글] 임의 쪽의 쪽 번째(pageNumber)와 '겹치게 하기'(pageDuplicate).
                sec.masterPageNumbers.add(root.attrInt("pageNumber", 0));
                sec.masterPageDuplicate.add(root.attr("pageDuplicate", "").equals("1") ? 1 : 0);
                sec.lists.add(parseParagraphs(list));
            }
            XmlElement pp = el.child("pagePr");
            if (pp != null) {
                PageDef pd = sec.pageDef;
                pd.width = pp.attrInt("width", pd.width);
                pd.height = pp.attrInt("height", pd.height);
                pd.attr = pp.attr("landscape", "").equals("NARROWLY") ? 1 : 0;
                // [한글] 제본 방법은 HWP 5.0 의 비트 1-2 와 같은 자리에 둔다. Binding at the bits HWP 5.0 uses.
                String gutter = pp.attr("gutterType", "");
                if (gutter.equals("LEFT_RIGHT")) {
                    pd.attr |= 1 << 1;
                } else if (gutter.equals("TOP_BOTTOM")) {
                    pd.attr |= 2 << 1;
                }
                XmlElement m = pp.child("margin");
                if (m != null) {
                    pd.marginLeft = m.attrInt("left", pd.marginLeft);
                    pd.marginRight = m.attrInt("right", pd.marginRight);
                    pd.marginTop = m.attrInt("top", pd.marginTop);
                    pd.marginBottom = m.attrInt("bottom", pd.marginBottom);
                    pd.marginHeader = m.attrInt("header", pd.marginHeader);
                    pd.marginFooter = m.attrInt("footer", pd.marginFooter);
                    pd.marginGutter = m.attrInt("gutter", pd.marginGutter);
                }
            }
            NoteShapeFn noteShape = (pr, ns) -> {
                if (pr == null) return;
                XmlElement af = pr.child("autoNumFormat");
                if (af != null) {
                    String pre = toU16(af.attr("prefixChar", ""));
                    String suf = toU16(af.attr("suffixChar", ""));
                    ns.prefix = (char) (pre.isEmpty() ? 0 : pre.charAt(0));
                    ns.suffix = (char) (suf.isEmpty() ? 0 : suf.charAt(0));
                    String user = toU16(af.attr("userChar", ""));
                    ns.userChar = (char) (user.isEmpty() ? 0 : user.charAt(0));
                    ns.numberFormat = numberFormat(af.attr("type", ""));
                }
                XmlElement nb = pr.child("numbering");
                if (nb != null) {
                    String type = nb.attr("type", "");
                    ns.numbering = type.equals("ON_SECTION") ? 1 : type.equals("ON_PAGE") ? 2 : 0;
                    ns.startNumber = nb.attrInt("newNum", 1);
                }
                XmlElement nl = pr.child("noteLine");
                if (nl != null) {
                    ns.lineLength = nl.attrInt("length", ns.lineLength);
                    ns.lineType = borderType(nl.attr("type", ""));
                    ns.lineWidth = borderWidth(nl.attr("width", ""));
                    ns.lineColor = parseColor(nl.attr("color", ""), 0);
                }
                XmlElement sp = pr.child("noteSpacing");
                if (sp != null) {
                    ns.betweenNotes = sp.attrInt("betweenNotes", ns.betweenNotes);
                    ns.belowLine = sp.attrInt("belowLine", ns.belowLine);
                    ns.aboveLine = sp.attrInt("aboveLine", ns.aboveLine);
                }
                XmlElement pl = pr.child("placement");
                if (pl != null) {
                    String place = pl.attr("place", "");
                    ns.placement = place.equals("END_OF_SECTION") || place.equals("MERGED_COLUMN") ? 1
                            : place.equals("RIGHT_MOST_COLUMN") ? 2 : 0;
                }
            };
            for (XmlElement pbf : el.children) {
                if (!pbf.localName().equals("pageBorderFill")) continue;
                String type = pbf.attr("type", "");
                if (!type.equals("BOTH") && !type.equals("ODD")) continue;
                PageBorder pb = sec.pageBorder;
                pb.borderFillId = pbf.attrInt("borderFillIDRef", 0);
                // "PAPER" places it from the body, see HwpParser
                pb.paper = !pbf.attr("textBorder", "").equals("PAPER");
                pb.headerInside = pbf.attr("headerInside", "").equals("1");
                pb.footerInside = pbf.attr("footerInside", "").equals("1");
                String area = pbf.attr("fillArea", "");
                pb.fillArea = area.equals("PAPER") ? 0 : area.equals("PAGE") ? 1 : 2;
                XmlElement o = pbf.child("offset");
                if (o != null) {
                    pb.offset[0] = o.attrInt("left", 0);
                    pb.offset[1] = o.attrInt("right", 0);
                    pb.offset[2] = o.attrInt("top", 0);
                    pb.offset[3] = o.attrInt("bottom", 0);
                }
                if (type.equals("BOTH")) break;
            }
            noteShape.call(el.child("footNotePr"), sec.footnoteShape);
            noteShape.call(el.child("endNotePr"), sec.endnoteShape);
            return sec;
        }
        ControlKind kind = ControlKind.fromValue(0);
        if (el.is("colPr")) {
            kind = ControlKind.COLUMN_DEF;
        } else if (el.is("header")) {
            kind = ControlKind.HEADER;
        } else if (el.is("footer")) {
            kind = ControlKind.FOOTER;
        } else if (el.is("footNote")) {
            kind = ControlKind.FOOTNOTE;
        } else if (el.is("endNote")) {
            kind = ControlKind.ENDNOTE;
        } else if (el.is("autoNum")) {
            kind = ControlKind.AUTO_NUMBER;
        } else if (el.is("pageNum")) {
            kind = ControlKind.PAGE_NUMBER_POS;
        } else if (el.is("pageHiding")) {
            kind = ControlKind.PAGE_HIDE;
        } else if (el.is("newNum")) {
            kind = ControlKind.NEW_NUMBER;
        } else {
            return null; // <hp:ctrl> wrapper itself and controls we ignore
        }
        GenericControl c = new GenericControl(kind, 0);
        if (kind == ControlKind.HEADER || kind == ControlKind.FOOTER) {
            c.applyPage = indexOf(el.attr("applyPageType", ""), APPLY, 3, 0);
        } else if (kind == ControlKind.AUTO_NUMBER) {
            c.numberType = indexOf(el.attr("numType", ""), PARSE_CTRL_TYPES, 7, 0);
        } else if (kind == ControlKind.COLUMN_DEF) {
            c.columnCount = el.attrInt("colCount", 1);
            if (c.columnCount < 1) {
                c.columnCount = 1;
            }
            c.columnGap = el.attrInt("sameGap", 0);
            c.columnType = indexOf(el.attr("type", ""), COLUMN_TYPES, 3, 0);
            if (el.attrInt("sameSz", 1) == 0) {
                for (XmlElement ch : el.children) {
                    if (ch.isText() || !ch.is("colSz")) continue;
                    c.columnWidths.add(ch.attrInt("width", 0));
                    c.columnGaps.add(ch.attrInt("gap", 0));
                }
                if (c.columnWidths.size() != c.columnCount) {
                    c.columnWidths.clear();
                    c.columnGaps.clear();
                } else {
                    c.columnGap = c.columnGaps.get(0);
                }
            }
            // [한글] 단 구분선.
            XmlElement line = el.child("colLine");
            if (line != null) {
                c.columnLineType = borderType(line.attr("type", ""));
                c.columnLineWidth = borderWidth(line.attr("width", ""));
                c.columnLineColor = parseColor(line.attr("color", ""), 0);
            }
        } else if (kind == ControlKind.PAGE_HIDE) {
            for (int i = 0; i < 6; i++) {
                if (el.attrInt(FLAGS[i], 0) != 0) {
                    c.hideFlags |= 1 << i;
                }
            }
        } else if (kind == ControlKind.NEW_NUMBER) {
            c.numberType = indexOf(el.attr("numType", ""), PARSE_CTRL_TYPES_2, 7, 0);
            c.newNumber = el.attrInt("num", 1);
        } else if (kind == ControlKind.PAGE_NUMBER_POS) {
            c.pageNumberPosition = indexOf(el.attr("pos", ""), POS, 11, 0);
            c.numberFormat = indexOf(el.attr("formatType", ""), FORMATS, 17, 0); // [한글] 쪽 번호 모양 (로마 숫자 등)
            String side = toU16(el.attr("sideChar", ""));
            if (!side.isEmpty()) {
                c.sideChar = side.charAt(0);
            }
        }
        collectSubLists(el, c, 0);
        return c;
    }

    private void parseFill(XmlElement el, BorderFill bf, int[] alpha) {
        XmlElement brush = el.find("winBrush");
        if (brush != null) {
            bf.backgroundColor = parseColor(brush.attr("faceColor", ""), -1);
            bf.patternColor = parseColor(brush.attr("hatchColor", ""), 0);
            String hatch = brush.attr("hatchStyle", "");
            bf.patternType = hatch.isEmpty() || hatch.equals("NONE") ? -1 : indexOf(hatch, HATCHES, 6, -1);
            if (bf.backgroundColor != -1 || bf.patternType >= 0) {
                bf.fillType |= 0x1;
            }
            alpha[0] = brush.attrInt("alpha", 0);
            bf.alpha = alpha[0];
        }
        XmlElement grad = el.find("gradation");
        if (grad != null) {
            bf.gradientType = indexOf(grad.attr("type", ""), PARSE_FILL_TYPES, 4, 0) + 1;
            bf.gradientAngle = grad.attrInt("angle", 0);
            bf.gradientCenterX = grad.attrInt("centerX", 0);
            bf.gradientCenterY = grad.attrInt("centerY", 0);
            for (XmlElement c : grad.childrenNamed("color")) {
                bf.gradientColors.add(parseColor(c.attr("value", ""), 0));
            }
            if (bf.gradientColors.size() >= 2) {
                bf.fillType |= 0x4;
            }
        }
        XmlElement img = el.find("imgBrush");
        if (img != null) {
            bf.imageMode = indexOf(img.attr("mode", ""), MODES, 16, 5);
            XmlElement i = img.find("img");
            if (i != null) {
                bf.imageBrightness = i.attrInt("bright", 0);
                bf.imageContrast = i.attrInt("contrast", 0);
                bf.imageEffect = indexOf(i.attr("effect", ""), EFFECTS, 3, 0);
                Integer it = binDataIds.get(i.attr("binaryItemIDRef", ""));
                if (it != null) {
                    bf.imageBinDataId = it;
                    bf.fillType |= 0x2;
                }
            }
        }
    }

    private static double attrDouble(XmlElement el, String name, double fallback) {
        String v = el.attr(name, "");
        if (v.isEmpty()) return fallback;
        return Str.parseDouble(v);
    }

    private static void readMatrix(XmlElement el, double[] m) {
        for (int k = 0; k < 6; k++) {
            m[k] = attrDouble(el, READ_MATRIX_NAMES[k], IDENTITY[k]);
        }
    }

    private static void addPoint(ShapeGeometry g, XmlElement pt) {
        g.points.add(pt != null ? pt.attrInt("x", 0) : 0);
        g.points.add(pt != null ? pt.attrInt("y", 0) : 0);
    }

    private void parseShape(XmlElement el, ShapeGeometry g) {
        g.inGroup = el.attrInt("groupLevel", 0) > 0;
        XmlElement sz = el.child("orgSz");
        if (sz != null) {
            g.originalWidth = sz.attrInt("width", 0);
            g.originalHeight = sz.attrInt("height", 0);
        }
        XmlElement sz2 = el.child("curSz");
        if (sz2 != null) {
            g.currentWidth = sz2.attrInt("width", 0);
            g.currentHeight = sz2.attrInt("height", 0);
        }
        XmlElement ri = el.child("renderingInfo");
        if (ri != null) {
            // A translation, then (scale, rotation) pairs, composed in order.
            double[] m = {1, 0, 0, 0, 1, 0};
            double[] scale = {1, 0, 0, 0, 1, 0};
            boolean haveScale = false;
            for (XmlElement c : ri.children) {
                if (c.isText()) continue;
                if (c.is("transMatrix")) {
                    readMatrix(c, m);
                } else if (c.is("scaMatrix")) {
                    readMatrix(c, scale);
                    haveScale = true;
                } else if (c.is("rotMatrix")) {
                    double[] rot = new double[6];
                    readMatrix(c, rot);
                    ShapeMath.compose(m, rot);
                    if (haveScale) {
                        ShapeMath.compose(m, scale);
                    }
                    haveScale = false;
                }
            }
            for (int k = 0; k < 6; k++) {
                g.matrix[k] = m[k];
            }
        }
        XmlElement ls = el.child("lineShape");
        if (ls != null) {
            g.lineColor = parseColor(ls.attr("color", ""), 0);
            g.lineWidth = ls.attrInt("width", 0);
            g.lineType = borderType(ls.attr("style", ""));
            if (g.lineColor == -1) {
                g.lineType = 0;
            }
            EndStyleFn endStyle = (v, fill) -> {
                String name = v;
                if (Str.compare(name, 0, 7, "FILLED_") == 0) {
                    name = name.substring(7);
                    fill[0] = true;
                } else if (Str.compare(name, 0, 6, "EMPTY_") == 0) {
                    name = name.substring(6);
                }
                return indexOf(name, ENDS, 7, 0);
            };
            EndSizeFn endSize = v -> indexOf(v.replace("BIG", "LARGE"), SIZES, 9, 0);
            g.headFill = ls.attr("headfill", "").equals("1");
            g.tailFill = ls.attr("tailfill", "").equals("1");
            boolean[] ref = {g.headFill};
            g.headStyle = endStyle.call(ls.attr("headStyle", ""), ref);
            g.headFill = ref[0];
            boolean[] ref2 = {g.tailFill};
            g.tailStyle = endStyle.call(ls.attr("tailStyle", ""), ref2);
            g.tailFill = ref2[0];
            g.headSize = endSize.call(ls.attr("headSz", ""));
            g.tailSize = endSize.call(ls.attr("tailSz", ""));
        }
        XmlElement fb = el.child("fillBrush");
        if (fb != null) {
            int[] ref = {g.fillAlpha};
            parseFill(fb, g.fill, ref);
            g.fillAlpha = ref[0];
        }
        XmlElement sh = el.child("shadow");
        if (sh != null) {
            g.shadowType = indexOf(sh.attr("type", ""), PARSE_SHAPE_TYPES, 15, 0);
            g.shadowColor = parseColor(sh.attr("color", ""), 0xB2B2B2);
            g.shadowOffsetX = sh.attrInt("offsetX", 0);
            g.shadowOffsetY = sh.attrInt("offsetY", 0);
            double a = Str.parseDouble(sh.attr("alpha", "0"));
            g.shadowAlpha = (int) (a <= 1.0 && a > 0 ? a * 255 : Math.max(0.0, Math.min(255.0, a)));
        }
        if (el.is("rect")) {
            g.type = ShapeGeometry.RECT;
            g.roundRate = el.attrInt("ratio", 0);
        } else if (el.is("ellipse")) {
            g.type = ShapeGeometry.ELLIPSE;
        } else if (el.is("arc")) {
            g.type = ShapeGeometry.ARC;
            g.arcType = indexOf(el.attr("type", ""), ARC_TYPES, 3, 0);
            addPoint(g, el.child("center"));
            addPoint(g, el.child("ax1"));
            addPoint(g, el.child("ax2"));
        } else if (el.is("line") || el.is("connectLine")) {
            g.type = ShapeGeometry.LINE;
            addPoint(g, el.child("startPt"));
            addPoint(g, el.child("endPt"));
            XmlElement passed = el.is("connectLine") ? el.child("controlPoints") : null;
            if (passed != null) {
                String kind = el.attr("type", "");
                IntList inner = new IntList();
                for (XmlElement pt : passed.childrenNamed("point")) {
                    if (pt.attrInt("type", 0) != 2) continue; // 양 끝 점은 3과 26
                    inner.add(pt.attrInt("x", 0));
                    inner.add(pt.attrInt("y", 0));
                }
                g.setConnector(kind.startsWith("STROKE") ? 1 : (kind.startsWith("ARC") ? 2 : 0), inner);
            }
        } else if (el.is("polygon")) {
            g.type = ShapeGeometry.POLYGON;
            for (XmlElement pt : el.childrenNamed("pt")) {
                addPoint(g, pt);
            }
        } else if (el.is("curve")) {
            g.type = ShapeGeometry.CURVE;
            boolean first = true;
            for (XmlElement seg : el.childrenNamed("seg")) {
                if (first) {
                    g.points.add(seg.attrInt("x1", 0));
                    g.points.add(seg.attrInt("y1", 0));
                    first = false;
                }
                g.points.add(seg.attrInt("x2", 0));
                g.points.add(seg.attrInt("y2", 0));
                g.segmentTypes.add(seg.attr("type", "").equals("CURVE") ? 1 : 0);
            }
        }
    }

    private void parsePlacement(XmlElement el, ObjectPlacement p) {
        // Same numbering as HWP 5.0 (ObjectPlacement.textWrap).
        long attr = 0;
        XmlElement sz = el.child("sz");
        if (sz != null) {
            p.width = sz.attrInt("width", 0);
            p.height = sz.attrInt("height", 0);
            if (sz.attr("protect", "").equals("1")) {
                attr |= 1L << 20; // 크기 고정
            }
            p.widthRelTo = indexOf(sz.attr("widthRelTo", ""), WIDTH_REL, 5, 4);
            p.heightRelTo = indexOf(sz.attr("heightRelTo", ""), HEIGHT_REL, 3, 2);
        }
        XmlElement pos = el.child("pos");
        if (pos != null) {
            if (pos.attr("treatAsChar", "").equals("1")) {
                attr |= 0x1;
            }
            if (pos.attr("affectLSpacing", "").equals("1")) {
                attr |= 0x4;
            }
            if (pos.attr("flowWithText", "").equals("1")) {
                attr |= 1L << 13;
            }
            if (pos.attr("allowOverlap", "").equals("1")) {
                attr |= 1L << 14;
            }
            attr |= (long) indexOf(pos.attr("vertRelTo", ""), VERT_REL, 3, 2) << 3;
            attr |= (long) indexOf(pos.attr("vertAlign", ""), V_ALIGN, 5, 0) << 5;
            attr |= (long) indexOf(pos.attr("horzRelTo", ""), HORZ_REL, 4, 2) << 8;
            attr |= (long) indexOf(pos.attr("horzAlign", ""), H_ALIGN, 5, 0) << 10;
            p.vertOffset = pos.attrInt("vertOffset", 0);
            p.horzOffset = pos.attrInt("horzOffset", 0);
        }
        attr |= (long) indexOf(el.attr("textWrap", ""), WRAPS, 4, 0) << 21;
        p.attr = attr;
        p.zOrder = el.attrInt("zOrder", 0);
        XmlElement m = el.child("outMargin");
        if (m != null) {
            p.outerMargin[0] = m.attrInt("left", 0);
            p.outerMargin[1] = m.attrInt("right", 0);
            p.outerMargin[2] = m.attrInt("top", 0);
            p.outerMargin[3] = m.attrInt("bottom", 0);
        }
    }

    /** Caption attributes; the caption list is the next list collected into the control. */
    private void readCaption(XmlElement cap, Control control) {
        control.caption.list = control.lists.size();
        control.caption.side = indexOf(cap.attr("side", ""), SIDES, 4, 3);
        control.caption.width = cap.attrInt("width", 0);
        control.caption.gap = cap.attrInt("gap", 850);
        XmlElement list = cap.child("subList");
        if (list != null) {
            final String va = list.attr("vertAlign", "");
            control.caption.vertAlign = va.equals("CENTER") ? 1 : va.equals("BOTTOM") ? 2 : 0;
        }
    }

    private void collectSubLists(XmlElement el, Control control, int depth) {
        if (depth > 8) return;
        for (XmlElement c : el.children) {
            if (c.isText()) continue;
            if (c.is("subList")) {
                // [한글] 머리말·꼬리말은 영역 안 세로 정렬(vertAlign)을 쓴다.
                if ((control.kind() == ControlKind.HEADER || control.kind() == ControlKind.FOOTER) && control.lists.isEmpty()) {
                    ((GenericControl) control).textVertAlign = indexOf(c.attr("vertAlign", ""), V_ALIGNS, 3, 0);
                }
                control.lists.add(parseParagraphs(c));
            } else if (!c.is("p")) {
                // [한글] 그림, 도형, 수식의 캡션. 글상자의 글 다음 목록이 캡션이다.
                // The caption of a picture, shape or equation: the list after the text box's own.
                if (depth == 0 && c.is("caption") && c.child("subList") != null) readCaption(c, control);
                collectSubLists(c, control, depth + 1); // drawText, caption, nested containers
            }
        }
    }

    private Control parseObject(XmlElement el) {
        if (el.is("tbl")) {
            TableControl t = new TableControl();
            parsePlacement(el, t.placement);
            parseTable(el, t);
            return t;
        }
        if (el.is("pic")) {
            PictureControl p = new PictureControl();
            parsePlacement(el, p.placement);
            XmlElement img = el.find("img");
            if (img != null) {
                Integer it = binDataIds.get(img.attr("binaryItemIDRef", ""));
                if (it != null) {
                    p.binDataId = it;
                }
                p.brightness = img.attrInt("bright", 0);
                p.contrast = img.attrInt("contrast", 0);
                p.effect = indexOf(img.attr("effect", ""), PARSE_OBJECT_EFFECTS, 3, 0);
            }
            XmlElement clip = el.child("imgClip");
            if (clip != null) {
                p.cropLeft = clip.attrInt("left", 0);
                p.cropTop = clip.attrInt("top", 0);
                p.cropRight = clip.attrInt("right", 0);
                p.cropBottom = clip.attrInt("bottom", 0);
            }
            XmlElement dim = el.child("imgDim");
            if (dim != null) {
                p.originalWidth = dim.attrInt("dimwidth", 0);
                p.originalHeight = dim.attrInt("dimheight", 0);
            }
            parseShape(el, p.geometry);
            Document.useCurrentSize(p.placement, p.geometry);
            collectSubLists(el, p, 0); // caption
            return p;
        }
        // [한글] 동영상: 미리보기 그림(imageIDRef)을 그림처럼 그리고 그 위에 재생 표시를 얹는다 (한컴 2024).
        if (el.is("video")) {
            PictureControl p = new PictureControl();
            parsePlacement(el, p.placement);
            Integer it = binDataIds.get(el.attr("imageIDRef", ""));
            if (it != null) p.binDataId = it;
            p.video = true;
            parseShape(el, p.geometry);
            Document.useCurrentSize(p.placement, p.geometry);
            return p;
        }
        if (el.is("container")) {
            GenericControl g = new GenericControl(ControlKind.SHAPE, 0);
            parsePlacement(el, g.placement);
            g.hasPlacement = true;
            parseShape(el, g.geometry);
            Document.useCurrentSize(g.placement, g.geometry);
            for (XmlElement c : el.children) {
                if (c.isText()) continue;
                Control member = parseObject(c);
                if (member != null) {
                    g.children.add(member);
                }
            }
            XmlElement cap = el.child("caption");
            XmlElement list = cap != null ? cap.child("subList") : null;
            if (list != null) {
                readCaption(cap, g);
                g.lists.add(parseParagraphs(list));
            }
            return g;
        }
        if (el.is("equation")) {
            EquationControl eq = new EquationControl();
            parsePlacement(el, eq.placement);
            XmlElement sc = el.child("script");
            if (sc != null) {
                eq.script = toU16(sc.allText());
            }
            eq.fontSize = el.attrInt("baseUnit", 1000);
            eq.color = parseColor(el.attr("textColor", ""), 0);
            eq.baseline = el.attrInt("baseLine", 0);
            eq.fontName = toU16(el.attr("font", ""));
            collectSubLists(el, eq, 0);
            return eq;
        }
        if (el.is("ole")) {
            // Embedded object: drawn from the preview kept in its BinData.
            PictureControl p = new PictureControl();
            p.ole = true;
            parsePlacement(el, p.placement);
            Integer it = binDataIds.get(el.attr("binaryItemIDRef", ""));
            if (it != null) {
                p.binDataId = it;
            }
            parseShape(el, p.geometry);
            Document.useCurrentSize(p.placement, p.geometry);
            collectSubLists(el, p, 0);
            return p;
        }
        if (el.is("chart")) {
            // OOXML 차트 (미리보기 OLE 없이 hp:chart 만 있는 문서): 차트 부분을 읽어 두고 그릴 때 차트로 만든다.
            PictureControl p = new PictureControl();
            parsePlacement(el, p.placement);
            parseShape(el, p.geometry);
            Document.useCurrentSize(p.placement, p.geometry);
            String ref = el.attr("chartIDRef", "");
            if (!ref.isEmpty() && zip.has(ref)) {
                boolean[] complete = {true};
                ByteList bytes = zip.readSalvage(ref, complete);
                if (!bytes.isEmpty()) {
                    p.chartXml = bytes;
                }
            }
            collectSubLists(el, p, 0);
            return p;
        }
        // [한글] 양식 개체: 크기·위치, 이름(caption), 선택 여부, 글자 모양, 틀·배경 색 (Document.makeFormBox).
        // Form objects are read as sized objects and drawn as a box with their caption.
        for (int f = 0; f < FORMS.length; f++) {
            if (el.is(FORMS[f])) {
                GenericControl g = new GenericControl(ControlKind.SHAPE, 0);
                parsePlacement(el, g.placement);
                int fore = parseColor(el.attr("foreColor", ""), 0);
                if (fore == -1) fore = 0;
                int back = parseColor(el.attr("backColor", ""), 0xFFFFFF);
                int charShape = 0;
                XmlElement cp = el.child("formCharPr");
                if (cp != null) charShape = cp.attrInt("charPrIDRef", 0);
                String caption = toU16(el.attr("caption", ""));
                if (el.is("edit")) {
                    XmlElement t = el.child("text");
                    if (t != null) caption = toU16(t.allText());
                }
                ArrayList<CharShape> shapes = doc.docInfo.charShapes;
                int size = charShape >= 0 && charShape < shapes.size() ? shapes.get(charShape).baseSize : 1000;
                Document.makeFormBox(g, f + 1, caption, el.attr("value", "").equals("CHECKED"), charShape, size,
                        !el.attr("drawFrame", "1").equals("0"), fore, back == -1 ? 0xFFFFFF : back,
                        el.attr("backStyle", "").equals("OPAQUE"));
                return g;
            }
        }
        for (String s : SHAPES) {
            if (el.is(s)) {
                GenericControl g = new GenericControl(ControlKind.SHAPE, 0);
                parsePlacement(el, g.placement);
                g.hasPlacement = true;
                parseShape(el, g.geometry);
                Document.useCurrentSize(g.placement, g.geometry);
                XmlElement dt = el.child("drawText");
                if (dt != null) {
                    XmlElement sub = dt.child("subList");
                    if (sub != null) {
                        g.textVertAlign = indexOf(sub.attr("vertAlign", ""), V_ALIGNS, 3, 0);
                        String dir = sub.attr("textDirection", "");
                        g.textDirection = dir.equals("VERTICAL") ? 1 : dir.equals("VERTICALALL") ? 2 : 0;
                    }
                    XmlElement tm = dt.child("textMargin");
                    if (tm != null) {
                        g.textMargin[0] = tm.attrInt("left", 283);
                        g.textMargin[1] = tm.attrInt("right", 283);
                        g.textMargin[2] = tm.attrInt("top", 283);
                        g.textMargin[3] = tm.attrInt("bottom", 283);
                    }
                }
                if (el.is("textart")) {
                    // 글맵시: text 속성의 줄 구분은 ␍␊ (U+240D U+240A) 로 저장된다.
                    String chars = toU16(el.attr("text", ""));
                    for (int k = 0; k < chars.length(); k++) {
                        char ch = chars.charAt(k);
                        if (ch == 0x240A || ch == '\n') {
                            g.textArt += '\n';
                        } else if (ch >= 32 && ch != 0x240D) {
                            g.textArt += ch;
                        }
                    }
                    XmlElement pr = el.child("textartPr");
                    if (pr != null) {
                        g.textArtFont = toU16(pr.attr("fontName", ""));
                        g.textArtBold = pr.attr("fontStyle", "").indexOf("진하게") != -1; // "진하게"
                        g.textArtLineSpacing = pr.attrInt("lineSpacing", 120);
                        g.textArtAlign = indexOf(pr.attr("align", ""), PARSE_OBJECT_ALIGNS, 3, 1);
                    }
                }
                collectSubLists(el, g, 0);
                // [한글] 다른 프로그램이 만든 문서에는 글상자 안 줄 위치를 상자가 아니라 종이에서 잰 값으로 적은 것이 있다.
                // 첫 줄이 상자보다 아래에 있고 상자의 종이 기준 위치와 같으면 상자 기준으로 되돌린다.
                // Some generators store the lines of a text box in paper coordinates: a first line below
                // the box, at the box's own paper position, is moved back into it.
                if (!g.lists.isEmpty() && !g.lists.get(0).isEmpty() && !g.lists.get(0).get(0).lineSegs.isEmpty()
                        && g.placement.vertRelTo() == 0) {
                    final LineSeg first = g.lists.get(0).get(0).lineSegs.get(0).copy();
                    if (first.vertPos >= g.placement.height && first.vertPos == g.placement.vertOffset) {
                        final int left = g.placement.horzRelTo() == 0 && first.columnStart == g.placement.horzOffset ? first.columnStart : 0;
                        for (Paragraph q : g.lists.get(0)) {
                            for (LineSeg seg : q.lineSegs) {
                                seg.vertPos -= first.vertPos;
                                seg.columnStart -= left;
                            }
                        }
                    }
                }
                Document.adoptCurrentSize(g);
                return g;
            }
        }
        return null;
    }

    // [한글] 다른 프로그램이 만든 문서에는 칸 속 줄 위치가 칸이 아니라 쪽에서 잰 값으로 든 것이 있다. 모든 칸의 첫 줄이 칸
    // 높이보다 아래이고 왼쪽에서도 떨어져 있으면 그런 표이므로, 저장된 줄을 버리고 다시 나눈다 (한컴도 다시 잡는다).
    // Some converters store the lines of cells in page coordinates: when the first line of every cell lies
    // below its cell's height and off its left edge, the stored lines are dropped and laid out again.
    private static void dropPageLines(TableControl table) {
        for (TableCell cell : table.cells) {
            ArrayList<Paragraph> list = table.lists.get(cell.listIndex);
            if (list.isEmpty() || list.get(0).lineSegs.isEmpty() || cell.height <= 0) return;
            LineSeg first = list.get(0).lineSegs.get(0);
            if (first.vertPos <= cell.height || first.columnStart <= 0) return;
        }
        for (TableCell cell : table.cells) {
            for (Paragraph para : table.lists.get(cell.listIndex)) para.lineSegs.clear();
        }
    }

    private void parseTable(XmlElement tbl, TableControl table) {
        table.rows = tbl.attrInt("rowCnt", 0);
        table.cols = tbl.attrInt("colCnt", 0);
        table.cellSpacing = tbl.attrInt("cellSpacing", 0);
        {
            String pb = tbl.attr("pageBreak", "");
            table.pageBreak = pb.equals("CELL") || pb.equals("CELL_BREAK") || pb.equals("ROW")
                    || pb.equals("ROW_BREAK") ? 2 : pb.equals("NONE") ? 0 : 1;
        }
        table.borderFillId = tbl.attrInt("borderFillIDRef", 0);
        table.noAdjust = tbl.attr("noAdjust", "").equals("1") || tbl.attr("noAdjust", "").equals("true");
        table.repeatHeader = tbl.attr("repeatHeader", "").equals("1") || tbl.attr("repeatHeader", "").equals("true");
        XmlElement m = tbl.child("inMargin");
        if (m != null) {
            table.padding[0] = m.attrInt("left", 0);
            table.padding[1] = m.attrInt("right", 0);
            table.padding[2] = m.attrInt("top", 0);
            table.padding[3] = m.attrInt("bottom", 0);
        }
        XmlElement cap = tbl.child("caption");
        if (cap != null) {
            readCaption(cap, table);
            collectSubLists(cap, table, 0);
        }
        XmlElement list = tbl.child("cellzoneList");
        if (list != null) {
            for (XmlElement zone : list.childrenNamed("cellzone")) {
                TableControl.Zone z = new TableControl.Zone();
                z.row0 = zone.attrInt("startRowAddr", 0);
                z.col0 = zone.attrInt("startColAddr", 0);
                z.row1 = zone.attrInt("endRowAddr", 0);
                z.col1 = zone.attrInt("endColAddr", 0);
                z.borderFillId = zone.attrInt("borderFillIDRef", 0);
                table.zones.add(z);
            }
        }
        for (XmlElement tr : tbl.childrenNamed("tr")) {
            for (XmlElement tc : tr.childrenNamed("tc")) {
                TableCell cell = new TableCell();
                cell.borderFillId = tc.attrInt("borderFillIDRef", 0);
                cell.header = tc.attr("header", "").equals("1") || tc.attr("header", "").equals("true");
                XmlElement a = tc.child("cellAddr");
                if (a != null) {
                    cell.col = a.attrInt("colAddr", 0);
                    cell.row = a.attrInt("rowAddr", 0);
                }
                XmlElement s = tc.child("cellSpan");
                if (s != null) {
                    cell.colSpan = s.attrInt("colSpan", 1);
                    cell.rowSpan = s.attrInt("rowSpan", 1);
                    if (cell.colSpan < 1) {
                        cell.colSpan = 1;
                    }
                    if (cell.rowSpan < 1) {
                        cell.rowSpan = 1;
                    }
                }
                XmlElement s2 = tc.child("cellSz");
                if (s2 != null) {
                    cell.width = s2.attrInt("width", 0);
                    cell.height = s2.attrInt("height", 0);
                }
                XmlElement m2 = tc.child("cellMargin");
                if (m2 != null) {
                    cell.padding[0] = m2.attrInt("left", 0);
                    cell.padding[1] = m2.attrInt("right", 0);
                    cell.padding[2] = m2.attrInt("top", 0);
                    cell.padding[3] = m2.attrInt("bottom", 0);
                }
                // Without hasMargin="1" the table's inner margins (inMargin) apply.
                if (tc.attr("hasMargin", "").equals("0")) {
                    Document.applyTableMargins(cell, table);
                } else if (tc.attr("hasMargin", "").equals("1")) {
                    cell.ownMargins = true;
                }
                cell.listIndex = table.lists.size();
                XmlElement sub = tc.child("subList");
                if (sub != null) {
                    cell.vertAlign = indexOf(sub.attr("vertAlign", ""), PARSE_TABLE_V_ALIGNS, 3, 0);
                    String dir = sub.attr("textDirection", "");
                    cell.textDirection = dir.equals("VERTICAL") ? 1 : dir.equals("VERTICALALL") ? 2 : 0;
                    table.lists.add(parseParagraphs(sub));
                    if (sub.attr("lineWrap", "").equals("SQUEEZE")) {
                        for (Paragraph p : Lists.back(table.lists)) {
                            p.oneLine = true;
                        }
                    }
                } else {
                    table.lists.add(new ArrayList<>());
                }
                table.cells.add(cell);
            }
        }
        dropPageLines(table);
    }
}
