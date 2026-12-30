// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.hwp3;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.crypto.Des;
import hwpimg.io.ByteReader;
import hwpimg.io.Checksum;
import hwpimg.io.Inflate;
import hwpimg.model.BinDataItem;
import hwpimg.model.BinDataType;
import hwpimg.model.BorderFill;
import hwpimg.model.BorderLine;
import hwpimg.model.Caption;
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
import hwpimg.model.ObjectPlacement;
import hwpimg.model.PageDef;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.PictureControl;
import hwpimg.model.Section;
import hwpimg.model.ShapeGeometry;
import hwpimg.model.SourceFormat;
import hwpimg.model.Style;
import hwpimg.model.TabDef;
import hwpimg.model.TabStop;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;
import hwpimg.util.BoolList;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.MathUtil;
import hwpimg.util.Pair;
import hwpimg.util.Str;

import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] HWP 3.x 문서를 읽어 문서 모델로 만든다.
 *
 * Reads an HWP 3.x document ("HWP Document File V3.00", Hangul 96/97) into the same
 * document model as HWP 5.0 and HWPX. Lengths in the file are hunit (1/1800 inch) and
 * become HWPUNIT (1/7200 inch) by multiplying by four. Text is 16-bit johab (see Johab).
 *
 * Layout: 30-byte signature, 128-byte document info, 1008-byte summary, info blocks, then
 * the body (raw DEFLATE when compressed): font names, styles, the paragraph list and the
 * additional info blocks that carry embedded pictures.
 */
public final class Hwp3Parser {
    private static final String SIGNATURE = "HWP Document File V3.00";
    private static final int SIGNATURE_SIZE = 30;
    private static final int DOC_INFO_SIZE = 128;
    private static final int SUMMARY_SIZE = 1008;
    private static final int MAX_DEPTH = 16;
    private static final double PI = 3.14159265358979323846;

    private static final int[] COLORS = {0x000000, 0xFF0000, 0x00FF00, 0xFFFF00, 0x0000FF, 0xFF00FF, 0x00FFFF,
            0xFFFFFF};
    private static final String[][] FACES = {{"신명조", "한양신명조"}, {"견명조", "한양견명조"}, {"중고딕", "한양중고딕"}, {"견고딕", "한양견고딕"},
            {"그래픽", "한양그래픽"}, {"궁서", "한양궁서"}};
    private static final int[] SIDES = {2, 2, 2, 1, 3, 3, 3, 0};
    private static final int[] ALIGN = {0, 1, 2, 3, 4, 5, 0, 5};
    private static final int[] FORMAT = {0, 2, 3, 0, 2, 3};
    private static final int[] ENDS = {0, 1, 4, 6, 5};

    private Document doc;
    private Map<String, Integer> charShapeIds = new TreeMap<>();
    private Map<String, Integer> paraShapeIds = new TreeMap<>();
    private Map<String, Integer> borderFillIds = new TreeMap<>();
    private Map<String, Integer> tabDefIds = new TreeMap<>();
    private Map<String, Integer> pictureIds = new TreeMap<>();
    private Map<Integer, Columns> columnDefs = new TreeMap<>(); // by para shape id
    private int columnWidth = 0;

    private interface NeedFn {
        boolean call(int n);
    }

    private interface EdgeIndexFn {
        int call(IntList v, int pos, int from);
    }

    private interface AtFn {
        int call(int rr, int cc);
    }

    /** Box of a table cell. */
    private static class Geo {
        public int x0;
        public int y0;
        public int x1;
        public int y1;

        /** Deep copy (C++ value semantics). */
        public Geo copy() {
            Geo c = new Geo();
            c.x0 = x0;
            c.y0 = y0;
            c.x1 = x1;
            c.y1 = y1;
            return c;
        }
    }

    public static class RawCharShape {
        public int size = 0;
        public int[] fonts = {0, 0, 0, 0, 0, 0, 0};
        public int[] ratios = {100, 100, 100, 100, 100, 100, 100};
        public int[] spacings = {0, 0, 0, 0, 0, 0, 0};
        public int shadeColor = 0;
        public int textColor = 0;
        public int shadeRatio = 0;
        public int attr = 0;
    }

    public static class Columns {
        public int count;
        public int gap;
        public int line;

        public Columns() {}

        public Columns(int count, int gap, int line) {
            this.count = count;
            this.gap = gap;
            this.line = line;
        }
    }

    private Hwp3Parser(Document doc) { this.doc = doc; }

    private static int u16At(ByteList b, int at) {
        if (at + 1 >= b.size()) return 0;
        return b.get(at) | (b.get(at + 1) << 8);
    }

    private static int i16At(ByteList b, int at) {
        int v = u16At(b, at);
        return v >= 0x8000 ? v - 0x10000 : v;
    }

    private static long u32At(ByteList b, int at) {
        if (at + 3 >= b.size()) return 0;
        return (long) b.get(at) | ((long) b.get(at + 1) << 8) | ((long) b.get(at + 2) << 16)
                | ((long) b.get(at + 3) << 24);
    }

    // [한글] 부호 있는 1바이트 퍼센트 값 (-100..100, 범위 밖은 0).
    private static int percentAt(ByteList b, int at) {
        if (at >= b.size()) return 0;
        int v = (byte) b.get(at);
        return v >= -100 && v <= 100 ? v : 0;
    }

    private static int i32At(ByteList b, int at) { return (int) u32At(b, at); }

    /** An elliptic arc as a polygon: centre c, half axes u and v (any parallelogram),
            clockwise from angle a over `sweep`. */
    // [한글] 기울어진 타원의 호를 점 목록으로. 중심 c, 두 반축 벡터 u, v, 시작 각 a, 도는 각 sweep (라디안).
    private static IntList arcPoints(double cx, double cy, double ux, double uy, double vx, double vy, double a,
            double sweep) {
        int steps = 72;
        IntList out = new IntList();
        for (int k = 0; k <= steps; k++) {
            double t = a + sweep * k / steps;
            out.add((int) MathUtil.lround(cx + ux * Math.cos(t) + vx * Math.sin(t)));
            out.add((int) MathUtil.lround(cy + uy * Math.cos(t) + vy * Math.sin(t)));
        }
        return out;
    }

    /** HWP 3.x eight-colour palette (black, blue, green, cyan, red, magenta, yellow, white) as COLORREF. */
    private static int paletteColor(int index) { return index >= 0 && index < 8 ? COLORS[index] : 0; }

    /** Palette colour mixed with white: `ratio` percent of the colour. */
    private static int tint(int color, int ratio) {
        ratio = Math.max(0, Math.min(100, ratio));
        int out = 0;
        for (int shift = 0; shift <= 16; shift += 8) {
            int c = (color >> shift) & 0xFF;
            out |= ((c * ratio + 255 * (100 - ratio)) / 100) << shift;
        }
        return out;
    }

    /** Hancom maps the old HWP 3.x font names to its HFT faces of the same design. */
    private static String mapFontName(String name) {
        int b = Str.firstNotOf(name, ' ');
        int e = Str.lastNotOf(name, ' ');
        String trimmed = b == -1 ? "" : Str.substr(name, b, e - b + 1);
        for (String[] m : FACES) {
            if (trimmed.equals(m[0])) return m[1];
        }
        return trimmed;
    }

    private static String imageExtension(ByteList d) {
        if (d.size() >= 8 && d.get(0) == 0x89 && d.get(1) == 'P' && d.get(2) == 'N' && d.get(3) == 'G') {
            return "png";
        }
        if (d.size() >= 3 && d.get(0) == 0xFF && d.get(1) == 0xD8) return "jpg";
        if (d.size() >= 6 && d.get(0) == 'G' && d.get(1) == 'I' && d.get(2) == 'F') return "gif";
        if (d.size() >= 2 && d.get(0) == 'B' && d.get(1) == 'M') return "bmp";
        if (d.size() >= 4 && ((d.get(0) == 'I' && d.get(1) == 'I') || (d.get(0) == 'M' && d.get(1) == 'M'))) {
            return "tif";
        }
        if (d.size() >= 4 && d.get(0) == 0xD7 && d.get(1) == 0xCD && d.get(2) == 0xC6 && d.get(3) == 0x9A) {
            return "wmf";
        }
        if (d.size() >= 44 && d.get(0) == 1 && d.get(1) == 0 && d.get(2) == 0 && d.get(3) == 0 && d.get(40) == ' '
                && d.get(41) == 'E') {
            return "emf";
        }
        return "bmp";
    }

    /** Table cell border line: 1 thin, 2 thick, 3 dotted, 4 double. */
    private static BorderLine cellLine(int v) {
        BorderLine line = new BorderLine();
        switch (v) {
            case 1:
                line.type = 1;
                line.width = 1;
                break;
            case 2:
                line.type = 1;
                line.width = 6;
                break;
            case 3:
                line.type = 3;
                line.width = 1;
                break;
            case 4:
                line.type = 8;
                line.width = 7;
                break;
            default:
                line.type = 0;
                line.width = 0;
                break;
        }
        return line;
    }

    private static void appendKey(StringBuilder key, long v) {
        key.append(String.valueOf(v));
        key.append(',');
    }

    /**
     * Attaches a box or picture caption. HWP 3.x keeps a caption list even when it is empty, and
     * a position word in menu order: taken clockwise from the top left (top left, top, top right,
     * right, bottom right, bottom, bottom left, left). Only "top" is confirmed against Hancom output.
     */
    private static void attachCaption(Control control, ByteList info, ArrayList<Paragraph> list) {
        boolean any = false;
        for (Paragraph p : list) {
            if (!p.controls.isEmpty()) {
                any = true;
            }
            for (int k = 0; k < p.text.length(); k++) {
                char ch = p.text.charAt(k);
                if (ch != ' ' && ch != '\r' && ch != '\n') {
                    any = true;
                }
            }
        }
        if (!any) return;
        int pos = u16At(info, 70);
        Caption cap = new Caption();
        cap.side = SIDES[pos & 7];
        int capW = u16At(info, 46) * 4;
        int capH = u16At(info, 48) * 4;
        if (cap.side == 0 || cap.side == 1) {
            cap.width = capW;
        }
        // The whole size holds the box, the caption and the gap between them.
        int spare = cap.side >= 2 ? (u16At(info, 54) - u16At(info, 44)) * 4 - capH
                : (u16At(info, 52) - u16At(info, 42)) * 4 - capW;
        cap.gap = Math.max(0, Math.min(spare, 2000));
        cap.list = control.lists.size();
        control.lists.add(list);
        control.caption = cap;
    }

    public static boolean isHwp3(ByteList data) { return data.startsWith(SIGNATURE); }

    /**
     * Password-protected documents throw HwpException(Encrypted) without a password and
     * HwpException(WrongPassword) when it does not open them.
     */
    public static Document parse(ByteList data, String password) {
        if (!isHwp3(data) || data.size() < SIGNATURE_SIZE + DOC_INFO_SIZE + SUMMARY_SIZE) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Not an HWP 3.x document");
        }
        ByteReader info = new ByteReader(data, SIGNATURE_SIZE, DOC_INFO_SIZE);
        ByteList di = info.readBytes(DOC_INFO_SIZE);
        boolean encrypted = u16At(di, 96) != 0;
        if (encrypted && password.isEmpty()) {
            throw new HwpException(ErrorCode.ENCRYPTED, "The HWP 3.x document is password protected");
        }
        Document doc = new Document();
        doc.format = SourceFormat.HWP3;
        doc.version = "3.0.0." + String.valueOf(di.get(125));
        Section section = new Section();
        PageDef pd = section.pageDef;
        pd.height = u16At(di, 6) * 4;
        pd.width = u16At(di, 8) * 4;
        pd.marginTop = u16At(di, 10) * 4;
        pd.marginBottom = u16At(di, 12) * 4;
        pd.marginLeft = u16At(di, 14) * 4;
        pd.marginRight = u16At(di, 16) * 4;
        pd.marginHeader = u16At(di, 18) * 4;
        pd.marginFooter = u16At(di, 20) * 4;
        pd.marginGutter = u16At(di, 22) * 4;
        pd.attr = di.get(5) != 0 ? 1 : 0;
        // Footnote separator: 0 = 5 cm, 1 = a third of the column, 2 = the column, 3 = none.
        NoteShape fn = section.footnoteShape;
        int columnWidth = pd.width - pd.marginLeft - pd.marginRight - pd.marginGutter;
        switch (di.get(111)) {
            case 0:
                fn.lineLength = 14173;
                break;
            case 1:
                fn.lineLength = columnWidth / 3;
                break;
            case 3:
                fn.lineType = 0;
                break;
            default:
                fn.lineLength = -4;
                break;
        }
        // [한글] 각주 간격 (규격 표 3): 104 본문과 구분선, 106 구분선과 각주, 108 각주와 각주. 100 은 각주 시작 번호,
        // 110 은 번호 뒤 ')' (0 이면 붙이지 않음).
        // Gaps: body to separator (104), separator to note (106), note to note (108). 100 = first number, 110 = suffix.
        if (u16At(di, 104) != 0) {
            fn.aboveLine = u16At(di, 104) * 4;
        }
        if (u16At(di, 106) != 0) {
            fn.belowLine = u16At(di, 106) * 4;
        }
        if (u16At(di, 108) != 0) {
            fn.betweenNotes = u16At(di, 108) * 4;
        }
        fn.suffix = di.get(110) >= 0x20 && di.get(110) < 0x7F ? (char) di.get(110) : (char) 0;
        boolean compressed = di.get(124) != 0;
        int infoBlockLength = u16At(di, 126);
        int bodyStart = SIGNATURE_SIZE + DOC_INFO_SIZE + SUMMARY_SIZE + infoBlockLength;
        if (bodyStart > data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "HWP 3.x info blocks run past the file");
        }
        ByteList body = new ByteList();
        if (encrypted) {
            body = decryptBody(data, bodyStart, password);
        } else if (compressed) {
            body = Inflate.inflateRaw(data, bodyStart, data.size() - bodyStart, 0);
        } else {
            body.assign(data, bodyStart, data.size());
        }
        Hwp3Parser p = new Hwp3Parser(doc);
        p.columnWidth = columnWidth;
        section.hideFirstEmptyLine = di.get(122) != 0;
        // Page border: line kind (0 none) with gaps to the body, left, right, top, bottom.
        if (u16At(di, 120) != 0) {
            BorderFill bf = new BorderFill();
            BorderLine[] lines = {bf.left, bf.right, bf.top, bf.bottom};
            for (BorderLine l : lines) {
                l.type = 1;
                l.width = 1;
                l.color = 0;
            }
            section.pageBorder.borderFillId = p.internBorderFill(bf);
            for (int k = 0; k < 4; k++) {
                section.pageBorder.offset[k] = u16At(di, 112 + 2 * k) * 4;
            }
        }
        p.parseBody(body, section);
        // Page numbering starts where the document says.
        int startPage = u16At(di, 98);
        if (startPage > 1 && !section.paragraphs.isEmpty()) {
            GenericControl nn = new GenericControl(ControlKind.NEW_NUMBER, 0);
            nn.numberType = 0;
            nn.newNumber = startPage;
            section.paragraphs.get(0).controls.add(0, nn);
        }
        int startNote = u16At(di, 100);
        if (startNote > 1 && !section.paragraphs.isEmpty()) {
            GenericControl nn = new GenericControl(ControlKind.NEW_NUMBER, 0);
            nn.numberType = 1;
            nn.newNumber = startNote;
            section.paragraphs.get(0).controls.add(0, nn);
        }
        doc.sections.add(section);
        return doc;
    }

    private static ByteList decryptBody(ByteList data, int bodyStart, String password) {
        // Key: the UTF-16LE password bytes folded into 7 bytes (xor, rotate left), spread over
        // the 7 high bits of 8 DES key bytes.
        String pw = password;
        byte[] rolling = {(byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0};
        int index = 0;
        for (int k = 0; k < pw.length(); k++) {
            char c = pw.charAt(k);
            for (int half = 0; half < 2; half++) {
                int b = (half == 0 ? c & 0xFF : c >> 8) & 0xFF;
                int x = ((rolling[index % 7] & 0xFF) ^ b) & 0xFF;
                rolling[index % 7] = (byte) (((x << 1) | (x >> 7)));
                index++;
            }
        }
        byte[] key = {(byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0, (byte) 0};
        for (int bit = 0; bit < 56; bit++) {
            int v = ((rolling[bit / 8] & 0xFF) >> (7 - bit % 8)) & 1;
            key[bit / 7] = (byte) (((key[bit / 7] & 0xFF) | (v << (7 - bit % 7))));
        }
        ByteList payload = data.sub(bodyStart, data.size());
        new Des(key).decryptEcb(payload, 0);
        // Raw DEFLATE, then CRC-32 and size of the result; the first 256 bytes check the password.
        ByteList plain = new ByteList();
        try {
            plain = Inflate.inflateRaw(payload);
        } catch (RuntimeException e) {
            throw new HwpException(ErrorCode.WRONG_PASSWORD, "Wrong password for the HWP 3.x document");
        }
        long crc = Checksum.crc32(plain, 0, plain.size(), 0);
        boolean verified = false;
        int from = payload.size() > 24 ? payload.size() - 24 : 0;
        for (int at = from; at + 8 <= payload.size() && !verified; at++) {
            verified = u32At(payload, at) == crc && u32At(payload, at + 4) == (long) plain.size();
        }
        if (!verified || plain.size() <= 256) {
            throw new HwpException(ErrorCode.WRONG_PASSWORD, "Wrong password for the HWP 3.x document");
        }
        return plain.sub(256, plain.size());
    }

    private void parseBody(ByteList body, Section section) {
        ByteReader r = new ByteReader(body);
        DocInfo info = doc.docInfo;
        // Font names per language: u16 count, then 40-byte kchar names.
        for (int lang = 0; lang < Lang.LANG_COUNT; lang++) {
            int n = r.readU16();
            for (int i = 0; i < n; i++) {
                ByteList name = r.readBytes(40);
                FaceName face = new FaceName();
                face.name = mapFontName(Johab.decodeKchar(name, 0, name.size()));
                info.faceNames[lang].add(face);
            }
        }
        // Shape 0 of each table is the default the format falls back to.
        info.charShapes.add(new CharShape());
        {
            ParaShape ps = new ParaShape();
            ps.attr1 = 1 << 7;
            info.paraShapes.add(ps);
            paraShapeIds.put("", 0);
        }
        info.tabDefs.add(new TabDef());
        // Styles: 20-byte name, character shape, paragraph shape.
        int styles = r.readU16();
        for (int i = 0; i < styles; i++) {
            ByteList name = r.readBytes(20);
            Style st = new Style();
            st.name = Johab.decodeKchar(name, 0, name.size());
            st.charShapeId = internCharShape(readCharShape(r));
            st.paraShapeId = readParaShape(r);
            info.styles.add(st);
        }
        section.paragraphs = readParagraphList(r, 0);
        // Additional info blocks: u32 id, u32 length, data. Block 1 holds an embedded picture.
        while (r.remaining() >= 8) {
            long id = r.readU32();
            long length = r.readU32();
            if (id == 0 && length == 0) break;
            if (length < 0 || length > r.remaining()) break;
            ByteList data = r.readBytes((int) length);
            if (id != 1 || data.size() < 32) continue;
            String name = Johab.decodeKchar(data, 0, 16);
            BinDataItem item = new BinDataItem();
            item.id = pictureId(name);
            item.storageId = item.id;
            item.type = BinDataType.EMBEDDING;
            item.data.assign(data, 32, data.size());
            item.extension = imageExtension(item.data);
            boolean known = false;
            for (BinDataItem b : info.binData) {
                if (b.id == item.id) {
                    b.assign(item.copy());
                    known = true;
                }
            }
            if (!known) {
                info.binData.add(item);
            }
        }
        Lists.sort(info.binData, (a, b) -> a.id < b.id);
    }

    private static RawCharShape readCharShape(ByteReader r) {
        RawCharShape cs = new RawCharShape();
        cs.size = r.readU16();
        for (int k = 0; k < cs.fonts.length; k++) {
            cs.fonts[k] = r.readU8();
        }
        for (int k = 0; k < cs.ratios.length; k++) {
            cs.ratios[k] = r.readU8();
        }
        for (int k = 0; k < cs.spacings.length; k++) {
            cs.spacings[k] = r.readI8();
        }
        cs.shadeColor = r.readU8();
        cs.textColor = r.readU8();
        cs.shadeRatio = r.readU8();
        cs.attr = r.readU8();
        r.skip(4);
        return cs;
    }

    private int internCharShape(RawCharShape raw) {
        StringBuilder key = new StringBuilder();
        appendKey(key, raw.size);
        for (int i = 0; i < 7; i++) {
            appendKey(key, raw.fonts[i]);
            appendKey(key, raw.ratios[i]);
            appendKey(key, raw.spacings[i]);
        }
        appendKey(key, raw.shadeColor);
        appendKey(key, raw.textColor);
        appendKey(key, raw.shadeRatio);
        appendKey(key, raw.attr);
        Integer it = charShapeIds.get(key.toString());
        if (it != null) return it;
        CharShape cs = new CharShape();
        cs.baseSize = raw.size * 4;
        for (int i = 0; i < 7; i++) {
            int faces = doc.docInfo.faceNames[i].size();
            cs.faceIds[i] = raw.fonts[i] < faces ? raw.fonts[i] : 0;
            cs.ratios[i] = raw.ratios[i] > 0 ? raw.ratios[i] : 100;
            cs.spacings[i] = raw.spacings[i];
        }
        cs.textColor = paletteColor(raw.textColor);
        cs.shadeColor = raw.shadeRatio > 0 ? tint(paletteColor(raw.shadeColor), raw.shadeRatio) : -1;
        long attr = 0;
        if ((raw.attr & 0x01) != 0) {
            attr |= 0x1; // italic
        }
        if ((raw.attr & 0x02) != 0) {
            attr |= 0x2; // bold
        }
        if ((raw.attr & 0x04) != 0) {
            attr |= 1 << 2; // underline below
        }
        if ((raw.attr & 0x08) != 0) {
            attr |= 1L << 8; // outline
        }
        if ((raw.attr & 0x10) != 0) {
            attr |= 1L << 11; // shadow
        }
        if ((raw.attr & 0x20) != 0) {
            attr |= 1L << 15; // superscript
        }
        if ((raw.attr & 0x40) != 0) {
            attr |= 1L << 16; // subscript
        }
        if ((raw.attr & 0x80) != 0) {
            attr |= 1L << 25; // spaces as wide as the font's own
        }
        cs.attr = attr;
        cs.underlineColor = cs.textColor;
        int id = doc.docInfo.charShapes.size();
        doc.docInfo.charShapes.add(cs);
        charShapeIds.put(key.toString(), id);
        return id;
    }

    private int readParaShape(ByteReader r) {
        int left = r.readU16();
        int right = r.readU16();
        int indent = r.readI16();
        int lineSpacing = r.readU16();
        int below = r.readU16();
        int wordSpacing = r.readU8();
        int align = r.readU8();
        TabDef td = new TabDef();
        for (int i = 0; i < 40; i++) {
            int type = r.readU8();
            int leader = r.readU8();
            int pos = r.readU16();
            // Unset slots and the default stops every 1000 hunit are not real tab stops.
            if (type == 0 && leader == 0 && (pos == 0 || pos == 1000 * (i + 1))) continue;
            TabStop t = new TabStop();
            t.position = pos * 4;
            t.type = type <= 3 ? type : 0;
            t.leader = leader != 0 ? 3 : 0;
            td.stops.add(t);
        }
        int columns = r.readU8();
        int columnLine = r.readU8(); // 0 none, 1-4 kinds of divider
        int columnGap = r.readU16();
        r.skip(4);
        int shade = r.readU8();
        int border = r.readU8();
        r.readU8(); // border connection: runs of bordered paragraphs are boxed together anyway
        int above = r.readU16();
        r.skip(2);
        ParaShape ps = new ParaShape();
        // HWP 3.x keeps the left margin of the following lines; a negative indent hangs the
        // first line out of it. HWP 5.0 measures the margin at the first line.
        ps.leftMargin = (indent < 0 ? Math.max(0, left + indent) : left) * 4;
        ps.rightMargin = right * 4;
        ps.indent = indent * 4;
        ps.spacingBefore = above * 4;
        ps.spacingAfter = below * 4;
        if ((lineSpacing & 0x8000) != 0) {
            ps.lineSpacingType = LineSpacingType.FIXED;
            ps.lineSpacing = (lineSpacing & 0x7FFF) * 4;
        } else {
            ps.lineSpacingType = LineSpacingType.PERCENT;
            ps.lineSpacing = lineSpacing > 0 ? lineSpacing : 160;
        }
        // Alignment: 0 justify, 1 left, 2 right, 3 centre, 4 distribute, 5 divide (6/7 variants).
        int a = ALIGN[align & 7];
        ps.attr1 = (long) a << 2;
        // Hangul 97 breaks Korean text anywhere in justified paragraphs, at words otherwise.
        if (a == 0 || align == 7) {
            ps.attr1 |= 1 << 7;
        }
        // Word spacing becomes the minimum space a space may shrink to (Hancom's own conversion).
        ps.attr1 |= (long) Math.min(75, wordSpacing) << 9;
        if (!td.stops.isEmpty()) {
            ps.tabDefId = internTabDef(td);
        }
        if (border != 0 || shade != 0) {
            BorderFill bf = new BorderFill();
            if (border != 0) {
                BorderLine[] lines = {bf.left, bf.right, bf.top, bf.bottom};
                for (BorderLine l : lines) {
                    l.type = 1;
                    l.width = 1;
                    l.color = 0;
                }
            }
            if (shade != 0) {
                bf.fillType = 1;
                bf.backgroundColor = tint(0, shade);
            }
            ps.borderFillId = internBorderFill(bf);
        }
        int id = internParaShape(ps);
        if (columns > 1) {
            columnDefs.put(id, new Columns(Math.min(columns, 255), columnGap * 4, columnLine));
        }
        return id;
    }

    private int internParaShape(ParaShape ps) {
        StringBuilder key = new StringBuilder();
        appendKey(key, ps.attr1);
        appendKey(key, ps.leftMargin);
        appendKey(key, ps.rightMargin);
        appendKey(key, ps.indent);
        appendKey(key, ps.spacingBefore);
        appendKey(key, ps.spacingAfter);
        appendKey(key, ps.lineSpacing);
        appendKey(key, ps.lineSpacingType.value());
        appendKey(key, ps.tabDefId);
        appendKey(key, ps.borderFillId);
        Integer it = paraShapeIds.get(key.toString());
        if (it != null) return it;
        int id = doc.docInfo.paraShapes.size();
        doc.docInfo.paraShapes.add(ps.copy());
        paraShapeIds.put(key.toString(), id);
        return id;
    }

    private int internTabDef(TabDef td) {
        StringBuilder key = new StringBuilder();
        for (TabStop t : td.stops) {
            appendKey(key, t.position);
            appendKey(key, t.type);
            appendKey(key, t.leader);
        }
        Integer it = tabDefIds.get(key.toString());
        if (it != null) return it;
        int id = doc.docInfo.tabDefs.size();
        doc.docInfo.tabDefs.add(td.copy());
        tabDefIds.put(key.toString(), id);
        return id;
    }

    private int internBorderFill(BorderFill bf) {
        StringBuilder key = new StringBuilder();
        BorderLine[] lines = {bf.left, bf.right, bf.top, bf.bottom, bf.diagonal};
        for (BorderLine l : lines) {
            appendKey(key, l.type);
            appendKey(key, l.width);
            appendKey(key, l.color);
        }
        appendKey(key, bf.attr);
        appendKey(key, bf.fillType);
        appendKey(key, bf.backgroundColor);
        Integer it = borderFillIds.get(key.toString());
        if (it != null) return it;
        doc.docInfo.borderFills.add(bf.copy());
        int id = doc.docInfo.borderFills.size(); // 1-based
        borderFillIds.put(key.toString(), id);
        return id;
    }

    private int pictureId(String name) {
        Integer it = pictureIds.get(name);
        if (it != null) return it;
        int id = pictureIds.size() + 1;
        pictureIds.put(name, id);
        BinDataItem item = new BinDataItem();
        item.id = id;
        item.storageId = id;
        item.type = BinDataType.LINK;
        item.linkPath = name;
        int dot = name.lastIndexOf('.');
        item.extension = dot == -1 ? "bmp" : name.substring(dot + 1);
        doc.docInfo.binData.add(item);
        return id;
    }

    private ArrayList<Paragraph> readParagraphList(ByteReader r, int depth) {
        ArrayList<Paragraph> out = new ArrayList<>();
        if (depth > MAX_DEPTH) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "HWP 3.x objects nested too deeply");
        }
        int paraShapeId = 0;
        boolean breakNext = false;
        boolean columnBreakNext = false;
        int columns = 1;
        while (true) {
            int followPrev = r.readU8();
            int charCount = r.readU16();
            if (charCount == 0) {
                r.skip(40);
                break;
            }
            int lineCount = r.readU16();
            int withShapes = r.readU8();
            int flags = r.readU8();
            r.readU32(); // special character flags
            int style = r.readU8();
            int repShape = internCharShape(readCharShape(r));
            if (followPrev == 0) {
                paraShapeId = readParaShape(r);
            }
            // Hangul 97's own line layout: start (hchar), space correction, height, y, x, x, flags.
            IntList lines = new IntList();
            boolean layoutStored = false;
            for (int li = 0; li < lineCount; li++) {
                for (int f = 0; f < 7; f++) {
                    int v = f == 1 ? r.readI16() : r.readU16();
                    lines.add(v);
                    if (v != 0 && f != 2) {
                        layoutStored = true; // converters store heights only
                    }
                }
            }
            ArrayList<Pair<Integer, Integer>> shapeAt = new ArrayList<>(); // (hchar slot, char shape id)
            if (withShapes != 0) {
                {
                    int[] i = {0};
                    for (; i[0] < charCount; i[0]++) {
                        if (r.readU8() != 1) {
                            shapeAt.add(new Pair<>(i[0], internCharShape(readCharShape(r))));
                        }
                    }
                }
            }
            Paragraph para = new Paragraph();
            // [한글] 문단 플래그: 비트 3 블록 보호 시작, 4 중간, 5 끝, 6 외톨이줄 보호. 블록 보호는 HWP 5 의 문단 보호로 바꾼다.
            // '다음 문단과 함께'로는 바꾸지 않는다: 한컴은 여러 쪽에 걸친 블록을 쪽마다 새로 시작하지 않는다 (hwp3-sample16).
            // Protected blocks become "keep lines", not "keep with next" (Hancom does not hold such a block together); bit 6 is widow control.
            int shapeId = paraShapeId;
            if ((flags & 0x78) != 0) {
                ParaShape kept = doc.docInfo.paraShapes.get(paraShapeId).copy();
                if ((flags & 0x40) != 0) {
                    kept.attr1 |= 1L << 16;
                }
                if ((flags & 0x38) != 0) {
                    kept.attr1 |= 1L << 18;
                }
                shapeId = internParaShape(kept);
            }
            para.paraShapeId = shapeId;
            para.styleId = style;
            IntList slotText = new IntList(charCount, 0);
            int[] slot = {0};
            while (slot[0] < charCount) {
                int start = slot[0];
                int textAt = para.text.length();
                int ch = r.readU16();
                slot[0]++;
                boolean ok = true;
                if (ch > 0 && ch < 32 && ch != 13) {
                    ok = readControl(r, ch, depth, para, slot);
                } else if (ch != 0 && ch != 13) {
                    StringBuilder text = new StringBuilder(para.text);
                    Johab.decode(ch, text);
                    para.text = text.toString();
                }
                for (int k = start; k < Math.min(slot[0], charCount); k++) {
                    slotText.set(k, textAt);
                }
                if (!ok) break;
            }
            CharShapeRun first = new CharShapeRun();
            first.start = 0;
            first.charShapeId = repShape;
            para.charShapeRuns.add(first);
            for (Pair<Integer, Integer> s : shapeAt) {
                CharShapeRun run = new CharShapeRun();
                run.start = slotText.get(s.first);
                run.charShapeId = s.second;
                CharShapeRun last = Lists.back(para.charShapeRuns);
                if (last.start == run.start) {
                    last.charShapeId = run.charShapeId;
                } else if (last.charShapeId != run.charShapeId) {
                    para.charShapeRuns.add(run);
                }
            }
            // Lines as stored: Hancom converts them to line segments one to one (y and x in hunit).
            if (layoutStored) {
                ParaShape ps = doc.docInfo.paraShapes.get(paraShapeId);
                int width = depth == 0 ? columnWidth : 0;
                for (int li = 0; li < lineCount; li++) {
                    int l = li * 7;
                    LineSeg seg = new LineSeg();
                    seg.textStart = li == 0 ? 0 : lines.get(l + 0) < charCount ? slotText.get(lines.get(l + 0))
                            : para.text.length();
                    seg.lineHeight = lines.get(l + 2) * 4;
                    seg.textHeight = seg.lineHeight;
                    seg.baselineGap = (seg.lineHeight * 85 + 50) / 100;
                    seg.vertPos = lines.get(l + 3) * 4;
                    para.lineSegs.add(seg);
                }
                // Line spacing follows the tallest character of the line (not objects in it),
                // rounded in hunit like Hangul 97.
                for (int li = 0; li < para.lineSegs.size(); li++) {
                    LineSeg seg = para.lineSegs.get(li);
                    int to = li + 1 < para.lineSegs.size() ? para.lineSegs.get(li + 1).textStart : para.text.length();
                    int font = 0;
                    for (int k = 0; k < para.charShapeRuns.size(); k++) {
                        int a = para.charShapeRuns.get(k).start;
                        int e = k + 1 < para.charShapeRuns.size() ? para.charShapeRuns.get(k + 1).start : 2147483647;
                        // The last line also carries the shape of the paragraph end.
                        int end = li + 1 == para.lineSegs.size() ? to + 1 : Math.max(to, seg.textStart + 1);
                        if (a >= end || e <= seg.textStart) continue;
                        font = Math.max(font,
                                doc.docInfo.charShapes.get(para.charShapeRuns.get(k).charShapeId).baseSize);
                    }
                    int base = font > 0 && font < seg.lineHeight ? font : seg.lineHeight;
                    if (ps.lineSpacingType == LineSpacingType.PERCENT) {
                        long num = (long) base * (ps.lineSpacing - 100);
                        seg.lineSpacing = (int) ((num >= 0 ? (num + 200) / 400 : (num - 200) / 400) * 4);
                    } else {
                        seg.lineSpacing = Math.max(0, ps.lineSpacing - seg.lineHeight);
                    }
                    int l = li * 7;
                    seg.columnStart = lines.get(l + 5) > 0 ? lines.get(l + 5) * 4 : ps.leftMargin;
                    seg.segmentWidth = width > 0 ? Math.max(0, width - seg.columnStart - ps.rightMargin) : 0;
                    // [한글] 일곱째 값은 단 왼쪽에서 잰 줄의 오른쪽 끝(hunit)이다. 개체 옆에서 좁아진 줄은 그만큼만 쓴다
                    // (단 전체 폭으로 보면 양쪽 맞춤 글이 옆 그림 위로 퍼짐). 0 이나 0x8000 비트(쪽 첫 줄 표시)는 폭이 아니다.
                    // The seventh value is the line's right edge from the column's left; it is narrower beside an object.
                    final int edge = lines.get(l + 6);
                    if (edge > 0 && edge < 0x8000 && edge * 4 > seg.columnStart && edge * 4 - seg.columnStart < seg.segmentWidth) {
                        seg.segmentWidth = edge * 4 - seg.columnStart;
                    }
                    seg.flags = edge;
                }
            }
            // A page or column break flag ends the page after this paragraph.
            if (breakNext) {
                para.breakType |= 4;
            } else if (columnBreakNext) {
                para.breakType |= 8;
            }
            breakNext = (flags & 0x02) != 0;
            columnBreakNext = (flags & 0x01) != 0;
            // Columns come with the paragraph shape: a change starts a new column layout.
            if (depth == 0) {
                Columns cd = columnDefs.get(paraShapeId);
                int count = cd == null ? 1 : cd.count;
                if (count != columns || (out.isEmpty() && count > 1)) {
                    GenericControl col = new GenericControl(ControlKind.COLUMN_DEF, 0);
                    col.columnCount = count;
                    col.columnGap = cd == null ? 0 : cd.gap;
                    if (cd != null && cd.line > 0) {
                        // Divider kinds in menu order, taken like the cell lines: thin, thick, dotted, double.
                        BorderLine divider = cellLine(Math.min(cd.line, 4));
                        col.columnLineType = divider.type;
                        col.columnLineWidth = divider.width;
                    }
                    para.controls.add(0, col);
                    if (!out.isEmpty()) {
                        para.breakType |= 2;
                    }
                    columns = count;
                }
            }
            out.add(para);
        }
        return out;
    }

    /** Reads one control character's data. Returns false when the data runs out. */
    private boolean readControl(ByteReader r, int ch, int depth, Paragraph para, int[] slot) {
        NeedFn need = n -> r.remaining() >= n;
        switch (ch) {
            case 9:
                {
                    // tab: width, leader
                    if (!need.call(6)) return false;
                    r.skip(6);
                    slot[0] += 3;
                    para.text += '\t';
                    return true;
                }
            case 30:
            case 31:
                {
                    // non-breaking space, fixed-width space
                    if (!need.call(2)) return false;
                    r.skip(2);
                    slot[0] += 1;
                    para.text += ch == 30 ? (char) 0x00A0 : (char) 0x2007;
                    return true;
                }
            case 24:
                {
                    // hyphen
                    if (!need.call(4)) return false;
                    r.skip(4);
                    slot[0] += 2;
                    para.text += '-';
                    return true;
                }
            case 25:
                {
                    // title mark
                    if (!need.call(4)) return false;
                    r.skip(4);
                    slot[0] += 2;
                    return true;
                }
            case 23:
                {
                    // overlapping characters: up to three hchars drawn over each other
                    if (!need.call(8)) return false;
                    ByteList b = r.readBytes(8);
                    slot[0] += 4;
                    for (int k = 0; k < 3; k++) {
                        int c = u16At(b, k * 2);
                        StringBuilder text = new StringBuilder(para.text);
                        boolean ok = c != 0 && Johab.decode(c, text);
                        para.text = text.toString();
                        if (ok) break;
                    }
                    return true;
                }
            case 22:
                {
                    // mail merge field
                    if (!need.call(22)) return false;
                    r.skip(22);
                    slot[0] += 11;
                    return true;
                }
            case 26:
                {
                    // index mark
                    if (!need.call(244)) return false;
                    r.skip(244);
                    slot[0] += 122;
                    return true;
                }
            case 28:
                {
                    // outline number
                    if (!need.call(62)) return false;
                    r.skip(62);
                    slot[0] += 31;
                    return true;
                }
            case 1:
                {
                    if (!need.call(6)) return false;
                    long v = r.readU32();
                    int c2 = r.readU16();
                    slot[0] += 3;
                    int c1 = (int) ((v >> 16) & 0xFFFF);
                    if (c1 >= '0' && c1 <= '9') {
                        para.text += (char) c1;
                    }
                    if (c2 >= '0' && c2 <= '9') {
                        para.text += (char) c2;
                    }
                    return true;
                }
            case 18:
            case 19:
            case 20:
            case 21:
                {
                    if (!need.call(6)) return false;
                    ByteList b = r.readBytes(6);
                    slot[0] += 3;
                    int a = u16At(b, 0);
                    int v = u16At(b, 2);
                    int numberType = a >= 1 && a <= 5 ? a : 0;
                    if (ch == 18) {
                        GenericControl c = new GenericControl(ControlKind.AUTO_NUMBER, 0);
                        c.numberType = numberType;
                        para.controls.add(c);
                        para.text += Document.FIELD_CHAR;
                    } else if (ch == 19) {
                        GenericControl c = new GenericControl(ControlKind.NEW_NUMBER, 0);
                        c.numberType = numberType;
                        c.newNumber = v;
                        para.controls.add(c);
                    } else if (ch == 20) {
                        GenericControl c = new GenericControl(ControlKind.PAGE_NUMBER_POS, 0);
                        c.pageNumberPosition = a <= 10 ? a : 0;
                        c.numberFormat = v < 6 ? FORMAT[v] : 0;
                        if (v >= 3 && v <= 5) {
                            c.sideChar = '-';
                        }
                        para.controls.add(c);
                    } else if (a == 1) {
                        GenericControl c = new GenericControl(ControlKind.PAGE_HIDE, 0);
                        if ((v & 1) != 0) {
                            c.hideFlags |= 1;
                        }
                        if ((v & 2) != 0) {
                            c.hideFlags |= 2;
                        }
                        if ((v & 4) != 0) {
                            c.hideFlags |= 32;
                        }
                        if ((v & 8) != 0) {
                            c.hideFlags |= 8;
                        }
                        para.controls.add(c);
                    }
                    return true;
                }
            default:
                break;
        }
        // Object controls: an 8-byte header (4 hchars), then data that is not counted in hchars.
        if (!need.call(6)) return false;
        long size = r.readU32();
        r.readU16();
        slot[0] += 3;
        if (ch == 8) {
            slot[0] += 44;
        }
        Control obj = null;
        switch (ch) {
            case 10:
                obj = readBox(r, depth);
                break;
            case 11:
                obj = readPicture(r, depth);
                break;
            case 14:
                obj = readLine(r);
                break;
            case 15:
                {
                    // hidden comment
                    r.skip(8);
                    readParagraphList(r, depth + 1);
                    return true;
                }
            case 16:
                {
                    // header or footer
                    ByteList info = r.readBytes(10);
                    GenericControl c = new GenericControl(info.get(8) == 1 ? ControlKind.FOOTER : ControlKind.HEADER,
                            0);
                    c.applyPage = info.get(9) <= 2 ? info.get(9) : 0;
                    c.lists.add(readParagraphList(r, depth + 1));
                    para.controls.add(c);
                    return true;
                }
            case 17:
                {
                    // footnote or endnote
                    ByteList info = r.readBytes(14);
                    boolean endnote = u16At(info, 10) == 1;
                    GenericControl c = new GenericControl(endnote ? ControlKind.ENDNOTE : ControlKind.FOOTNOTE, 0);
                    c.lists.add(readParagraphList(r, depth + 1));
                    para.controls.add(c);
                    para.text += Document.FIELD_CHAR;
                    return true;
                }
            case 5:
                // field
                if (size > 0) {
                    if (size > r.remaining()) return false;
                    r.skip((int) size);
                }
                return true;
            case 6:
                // bookmark
                r.skip(34);
                return true;
            case 7:
                // date format
                r.skip(76);
                return true;
            case 8:
                // date code
                r.skip(88);
                return true;
            case 29:
                // cross reference
                if (size < 1000000) {
                    if (size > r.remaining()) return false;
                    r.skip((int) size);
                }
                return true;
            default:
                return true;
        }
        if (obj != null) {
            para.controls.add(obj);
            para.text += Document.OBJECT_CHAR;
        }
        return true;
    }

    private static void readPlacement(ByteList info, boolean picture, ObjectPlacement p) {
        int refPos = info.get(8);
        int wrap = info.get(9);
        long attr = 0;
        // Reference: 0 like a character, 1 paragraph, 2 page, 3 paper.
        int vertRel = 2;
        int horzRel = 3;
        if (refPos == 0) {
            attr |= 0x1;
        }
        if (refPos == 2) {
            vertRel = 1;
            horzRel = 1;
        } else if (refPos == 3) {
            vertRel = 0;
            horzRel = 0;
        }
        // Wrap: 0 top and bottom, 1 transparent (behind text; pictures in front), 2 square.
        int textWrap = wrap == 0 ? 1 : wrap == 1 ? picture ? 3 : 2 : 0;
        if (refPos == 0 && textWrap == 0) {
            textWrap = 1;
        }
        if (refPos <= 1) {
            attr |= 1L << 13; // kept in the page body with its paragraph
        }
        if (picture && refPos == 1) {
            attr |= 1L << 14;
        }
        int horz = i16At(info, 10);
        int vert = i16At(info, 12);
        int horzAlign = 0;
        int vertAlign = 0;
        if (horz == -2) {
            horzAlign = 2;
        } else if (horz == -3) {
            horzAlign = 1;
        } else if (horz >= 0) {
            p.horzOffset = horz * 4;
        }
        if (vert == -2) {
            vertAlign = 2;
        } else if (vert == -3) {
            vertAlign = 1;
        } else if (vert >= 0) {
            p.vertOffset = vert * 4;
        }
        attr |= (long) vertRel << 3;
        attr |= (long) vertAlign << 5;
        attr |= (long) horzRel << 8;
        attr |= (long) horzAlign << 10;
        attr |= (long) textWrap << 21;
        p.attr = attr;
        p.width = u16At(info, 42) * 4;
        p.height = u16At(info, 44) * 4;
        for (int k = 0; k < 4; k++) {
            p.outerMargin[k] = i16At(info, 18 + 2 * k) * 4;
        }
    }

    private Control readBox(ByteReader r, int depth) {
        ByteList info = r.readBytes(84);
        int objType = u16At(info, 78); // 0 table, 1 text box, 2 equation, 3 button
        int cellCount = u16At(info, 80);
        if (cellCount < 0 || cellCount * 27 > r.remaining()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "HWP 3.x box cells run past the data");
        }
        ByteList cellData = r.readBytes(cellCount * 27);
        TableControl table = new TableControl();
        readPlacement(info, false, table.placement);
        int[] pad = new int[4];
        for (int k = 0; k < 4; k++) {
            pad[k] = i16At(info, 34 + 2 * k) * 4;
        }
        for (int k = 0; k < 4; k++) {
            table.padding[k] = pad[k];
        }
        table.pageBreak = 1;
        // Cells carry their box in hunit; rows and columns come from the distinct edges.
        ArrayList<Geo> geo = new ArrayList<>();
        IntList xs = new IntList();
        IntList ys = new IntList();
        for (int i = 0; i < cellCount; i++) {
            int o = i * 27;
            Geo g = new Geo();
            g.x0 = u16At(cellData, o + 4) * 4;
            g.y0 = u16At(cellData, o + 6) * 4;
            g.x1 = g.x0 + u16At(cellData, o + 8) * 4;
            g.y1 = g.y0 + u16At(cellData, o + 10) * 4;
            geo.add(g.copy());
            xs.add(g.x0);
            ys.add(g.y0);
        }
        int right = 0;
        int bottom = 0;
        for (Geo g : geo) {
            right = Math.max(right, g.x1);
            bottom = Math.max(bottom, g.y1);
        }
        xs.add(right);
        ys.add(bottom);
        xs.sort();
        xs.unique();
        ys.sort();
        ys.unique();
        // An edge within 40 HWPUNIT of a grid line ends on that line.
        EdgeIndexFn edgeIndex = (v, pos, from) -> {
            for (int k = from + 1; k < v.size(); k++) {
                if (v.get(k) >= pos - 40) return k;
            }
            return v.size() - 1;
        };
        int cols = Math.max(1, xs.size() - 1);
        int rows = Math.max(1, ys.size() - 1);
        ArrayList<TableCell> cells = new ArrayList<>();
        ArrayList<ArrayList<Paragraph>> lists = new ArrayList<>();
        for (int i = 0; i < cellCount; i++) {
            int o = i * 27;
            Geo g = geo.get(i);
            TableCell cell = new TableCell();
            cell.col = xs.lowerBound(g.x0);
            cell.row = ys.lowerBound(g.y0);
            cell.colSpan = Math.max(1, edgeIndex.call(xs, g.x1, cell.col) - cell.col);
            cell.rowSpan = Math.max(1, edgeIndex.call(ys, g.y1, cell.row) - cell.row);
            cell.width = g.x1 - g.x0;
            cell.height = g.y1 - g.y0;
            for (int k = 0; k < 4; k++) {
                cell.padding[k] = pad[k];
            }
            int va = cellData.get(o + 19);
            cell.vertAlign = va == 1 ? 1 : va == 2 ? 2 : 0;
            BorderFill bf = new BorderFill();
            bf.left = cellLine(cellData.get(o + 20));
            bf.right = cellLine(cellData.get(o + 21));
            bf.top = cellLine(cellData.get(o + 22));
            bf.bottom = cellLine(cellData.get(o + 23));
            int shade = cellData.get(o + 24);
            if (shade > 0 && shade <= 100) {
                bf.fillType = 1;
                bf.backgroundColor = tint(paletteColor(u16At(cellData, o + 2)), shade);
            }
            int diag = cellData.get(o + 25) & 3;
            if (diag != 0) {
                bf.diagonal.type = 1;
                bf.diagonal.width = 1;
                if ((diag & 1) != 0) {
                    bf.attr |= 0x2 << 5; // top-right to bottom-left
                }
                if ((diag & 2) != 0) {
                    bf.attr |= 0x2 << 2; // top-left to bottom-right
                }
            }
            cell.borderFillId = internBorderFill(bf);
            cells.add(cell);
            lists.add(readParagraphList(r, depth + 1));
        }
        ArrayList<Paragraph> caption = readParagraphList(r, depth + 1);
        if (objType == 2) {
            EquationControl eq = new EquationControl();
            eq.placement = table.placement.copy();
            if (!lists.isEmpty()) {
                for (Paragraph p : lists.get(0)) {
                    if (!eq.script.isEmpty()) {
                        eq.script += '\n';
                    }
                    eq.script += p.text;
                }
            }
            eq.fontSize = 1200;
            int base = u16At(info, 76) * 4;
            if (eq.placement.height > 0 && base <= eq.placement.height) {
                eq.baseline = (base * 100 + eq.placement.height / 2) / eq.placement.height;
            }
            return eq;
        }
        // Drop overlapping cells, clip spans to free grid space and fill the holes.
        IntList order = new IntList(cells.size());
        for (int k = 0; k < order.size(); k++) {
            order.set(k, k);
        }
        order.sort((a, b) -> {
            TableCell ca = cells.get(a);
            TableCell cb = cells.get(b);
            return ca.row != cb.row ? ca.row < cb.row : ca.col < cb.col;
        });
        BoolList used = new BoolList(rows * cols, false);
        AtFn at = (rr, cc) -> rr * cols + cc;
        for (int k2 = 0; k2 < order.size(); k2++) {
            int k = order.get(k2);
            TableCell cell = cells.get(k).copy();
            if (cell.row >= rows || cell.col >= cols || used.get(at.call(cell.row, cell.col))) continue;
            int cs = Math.min(cell.colSpan, cols - cell.col);
            for (int c = 1; c < cs; c++) {
                if (used.get(at.call(cell.row, cell.col + c))) {
                    cs = c;
                    break;
                }
            }
            int rs = Math.min(cell.rowSpan, rows - cell.row);
            for (int rr = 1; rr < rs; rr++) {
                boolean blocked = false;
                for (int c = 0; c < cs; c++) {
                    blocked = blocked || used.get(at.call(cell.row + rr, cell.col + c));
                }
                if (blocked) {
                    rs = rr;
                    break;
                }
            }
            for (int rr = 0; rr < rs; rr++) {
                for (int c = 0; c < cs; c++) {
                    used.set(at.call(cell.row + rr, cell.col + c), true);
                }
            }
            cell.colSpan = cs;
            cell.rowSpan = rs;
            cell.listIndex = table.lists.size();
            table.lists.add(lists.get(k));
            table.cells.add(cell);
        }
        for (int rr = 0; rr < rows; rr++) {
            for (int c = 0; c < cols; c++) {
                if (used.get(at.call(rr, c))) continue;
                TableCell filler = new TableCell();
                filler.row = rr;
                filler.col = c;
                filler.width = xs.get(c + 1) - xs.get(c);
                filler.height = ys.get(rr + 1) - ys.get(rr);
                filler.borderFillId = internBorderFill(new BorderFill());
                filler.listIndex = table.lists.size();
                table.lists.add(Lists.filled(1, Paragraph::new));
                table.cells.add(filler);
            }
        }
        Lists.sort(table.cells, (a, b) -> a.row != b.row ? a.row < b.row : a.col < b.col);
        table.rows = rows;
        table.cols = cols;
        attachCaption(table, info, caption);
        return table;
    }

    private Control readPicture(ByteReader r, int depth) {
        ByteList info = r.readBytes(348);
        long extra = u32At(info, 0);
        if (extra < 0 || extra > r.remaining()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "HWP 3.x picture data runs past the body");
        }
        ByteList extraData = r.readBytes((int) extra); // drawing objects or link info
        ArrayList<Paragraph> caption = readParagraphList(r, depth + 1);
        int type = info.get(74); // 0 linked file, 1/2 embedded, 3 drawing
        if (type <= 2) {
            PictureControl pic = new PictureControl();
            readPlacement(info, true, pic.placement);
            String name = Johab.decodeKchar(info, 83, 256);
            if (!name.isEmpty()) {
                pic.binDataId = pictureId(name);
            }
            // [한글] 밝기, 명암 (-100..100), 효과 (1 회색조, 2 흑백).
            pic.brightness = percentAt(info, 339);
            pic.contrast = percentAt(info, 340);
            pic.effect = info.get(341) <= 2 ? info.get(341) : 0;
            attachCaption(pic, info, caption);
            return pic;
        }
        GenericControl shape = new GenericControl(ControlKind.SHAPE, Document.ctrlId('$', 'c', 'o', 'n'));
        shape.hasPlacement = true;
        readPlacement(info, true, shape.placement);
        shape.geometry.originalWidth = shape.placement.width;
        shape.geometry.originalHeight = shape.placement.height;
        try {
            readDrawing(extraData, depth, shape);
        } catch (RuntimeException e) {
            // Damaged drawing: keep the objects read so far.
        }
        attachCaption(shape, info, caption);
        return shape;
    }

    /** Drawing objects of a picture of type 3, added to `frame` as group members. */
    private void readDrawing(ByteList data, int depth, GenericControl frame) {
        // Frame header: length (24, or 645 with hypertext information), z-order, object count, extent.
        ByteReader r = new ByteReader(data);
        long headLength = r.readU32();
        if (headLength < 24 || headLength > r.remaining()) return;
        r.skip(4);
        long count = r.readU32();
        r.skip((int) headLength - 8); // the rest, with any hypertext information
        // Objects follow in preorder; containers only group, their members carry frame positions.
        // The stored count leaves out some members of nested groups, so objects are read to the end.
        while (r.remaining() >= 48) {
            long length = r.readU32();
            if (length < 44 || length > r.remaining()) return;
            ByteList h = r.readBytes((int) length);
            // Offsets below are those of the specification minus the 4-byte length.
            int kind = u16At(h, 0);
            int w = (int) u32At(h, 12) * 4;
            int hgt = (int) u32At(h, 16) * 4;
            int absX = (int) u32At(h, 20) * 4;
            int absY = (int) u32At(h, 24) * 4;
            long lineStyle = u32At(h, 44);
            long endArrow = u32At(h, 48);
            long startArrow = u32At(h, 52);
            long lineColor = u32At(h, 56);
            int lineWidth = (int) u32At(h, 60) * 4;
            long faceColor = u32At(h, 64);
            long pattern = u32At(h, 68); // bits 0-23 hatch kind, 24 hatched, 25 bitmap
            int marginX = (int) u32At(h, 76) * 4;
            int marginY = (int) u32At(h, 80) * 4;
            long options = u32At(h, 84);
            // A shape made into a text box stores its paragraph list first, laid out like the
            // details of a text box (two lengths, the list in the second).
            ByteList boxText = new ByteList();
            // [한글] 글상자 내용이 개체 머리 안에 들어 있는 문서도 있다: 기본 88바이트 뒤, 그러데이션(비트 16) 28바이트와
            // 그림 무늬(비트 17) 32바이트 다음에 두 길이와 문단 목록이 온다. 머리 길이가 그만큼 될 때만 거기서 읽는다.
            // Some writers keep the text list inside the object header, after the optional gradient and picture parts.
            int gradientAt = 88 + ((options & (1L << 17)) != 0 ? 32 : 0);
            int bitmapAt = gradientAt + ((options & (1L << 16)) != 0 ? 28 : 0);
            int inside = bitmapAt + ((options & (1L << 18)) != 0 ? 278 : 0) + ((options & (1L << 20)) != 0 ? 3 : 0);
            boolean boxed = (options & (1L << 19)) != 0;
            if (boxed && h.size() > inside + 8 && u32At(h, inside) + u32At(h, inside + 4) + inside + 8 <= h.size()) {
                int from = inside + 8 + (int) u32At(h, inside);
                int length2 = (int) u32At(h, inside + 4);
                for (int k = 0; k < length2; k++) boxText.add(h.a[from + k]);
            } else if (boxed) {
                r.skip((int) Math.min(r.readU32(), r.remaining()));
                boxText = r.readBytes((int) Math.min(r.readU32(), r.remaining()));
            }
            ByteList detail1 = r.readBytes((int) Math.min(r.readU32(), r.remaining()));
            ByteList detail2 = r.readBytes((int) Math.min(r.readU32(), r.remaining()));
            if (kind == 0) continue; // container
            // [한글] 확장된 곡선(종류 10)의 점마다 1바이트인 선 속성은 길이(np×8)에 들지 않은 채 뒤에 올 수 있다. 다음 개체 머리가
            // 그만큼 뒤에서 시작할 때만 읽는다.
            if (kind == 10 && detail1.size() >= 4 && detail2.size() == u32At(detail1, 0) * 8) {
                int np = (int) u32At(detail1, 0);
                int here = r.position();
                NeedFn headAt = (at) -> {
                    if (at + 4 > r.length()) return at == r.length();
                    r.seek(at);
                    long next = r.readU32();
                    return next >= 44 && next <= r.remaining();
                };
                boolean follow = np > 0 && np <= r.remaining() && !headAt.call(here) && headAt.call(here + np);
                r.seek(here);
                if (follow) {
                    ByteList kinds = r.readBytes(np);
                    detail2.addAll(kinds);
                }
            }
            GenericControl obj = new GenericControl(ControlKind.SHAPE, Document.ctrlId('$', 'd', 'r', 'w'));
            ShapeGeometry g = obj.geometry;
            g.inGroup = true;
            g.originalWidth = Math.max(1, w);
            g.originalHeight = Math.max(1, hgt);
            g.matrix[2] = absX;
            g.matrix[5] = absY;
            // Colours with bit 28 set are "none". Outline style 0 solid, 1-4 dashed and dotted kinds.
            long NO_COLOR = 1L << 28;
            g.lineType = (lineColor & NO_COLOR) != 0 ? 0 : lineStyle <= 4 ? (int) lineStyle + 1 : 1;
            g.lineColor = (int) (lineColor & 0xFFFFFF);
            g.lineWidth = Math.max(lineWidth, g.lineType != 0 ? 1 : 0);
            // Fill: the face colour, with a hatch (bit 24) over it.
            if ((faceColor & NO_COLOR) == 0 && kind != 1) {
                g.fill.fillType = 1;
                g.fill.backgroundColor = (int) (faceColor & 0xFFFFFF);
            }
            if ((pattern & (1L << 24)) != 0 && (pattern & 0xFFFFFF) <= 5 && kind != 1) {
                g.fill.fillType = 1;
                g.fill.patternType = (int) (pattern & 0xFFFFFF);
                g.fill.patternColor = (int) (u32At(h, 72) & 0xFFFFFF);
            }
            // Line ends: 1 arrow, 3 square (seen in Hancom output); 2 and 4 taken as diamond and circle.
            if (startArrow > 0 && startArrow < 5) {
                g.headStyle = ENDS[(int) startArrow];
                g.headSize = 0;
            }
            if (endArrow > 0 && endArrow < 5) {
                g.tailStyle = ENDS[(int) endArrow];
                g.tailSize = 0;
            }
            // Gradient attribute (bit 16) follows the rotation attribute (bit 17, 32 bytes).
            int gradAt = gradientAt;
            if ((options & (1L << 16)) != 0 && h.size() >= gradAt + 28 && kind != 1) {
                g.fill.fillType = 4;
                g.fill.gradientColors = IntList.values((int) (u32At(h, gradAt) & 0xFFFFFF),
                        (int) (u32At(h, gradAt + 4) & 0xFFFFFF));
                g.fill.gradientType = (int) Math.max(1, Math.min(4, u32At(h, gradAt + 8)));
                g.fill.gradientAngle = (int) (u32At(h, gradAt + 12) % 360);
                g.fill.gradientCenterX = (int) Math.min(100, u32At(h, gradAt + 16));
                g.fill.gradientCenterY = (int) Math.min(100, u32At(h, gradAt + 20));
            }
            // [한글] 비트맵 무늬(비트 18, 278바이트): 16 부터 파일 이름 261바이트. 비트 3 이면 개체 크기에 맞춤, 아니면 바둑판.
            if ((options & (1L << 18)) != 0 && h.size() >= bitmapAt + 278 && kind != 1) {
                String name = Johab.decodeKchar(h, bitmapAt + 16, 261);
                if (!name.isEmpty()) {
                    g.fill.fillType |= 2;
                    g.fill.imageBinDataId = pictureId(name);
                    g.fill.imageMode = (options & 8) != 0 ? 5 : 0;
                    if ((options & (1L << 20)) != 0) {
                        g.fill.imageBrightness = percentAt(h, bitmapAt + 278);
                        g.fill.imageContrast = percentAt(h, bitmapAt + 279);
                        if (h.size() > bitmapAt + 280 && h.get(bitmapAt + 280) <= 2) {
                            g.fill.imageEffect = h.get(bitmapAt + 280);
                        }
                    }
                }
            }
            // Rotation attribute: centre, then three corners of the turned box; ignored when it cannot belong to the object.
            double[] corner = {0, 0, 0, 0, 0, 0};
            boolean turned = (options & (1L << 17)) != 0 && h.size() >= 120;
            for (int k = 0; k < 6 && turned; k++) {
                corner[k] = (double) i32At(h, 96 + 4 * k) * 4;
                double side = k % 2 == 0 ? w : hgt;
                if (corner[k] < -side - 400 || corner[k] > 2 * side + 400) {
                    turned = false;
                }
            }
            if (turned && Math.abs((corner[2] - corner[0]) * (corner[5] - corner[3])
                    - (corner[3] - corner[1]) * (corner[4] - corner[2])) < 1) {
                turned = false;
            }
            long flip = detail1.size() >= 4 ? u32At(detail1, 0) : 0;
            boolean flipH = (flip & 1) != 0;
            boolean flipV = (flip & 2) != 0;
            switch (kind) {
                case 1:
                    // line from corner to corner
                    g.type = ShapeGeometry.LINE;
                    g.points = IntList.values(flipH ? g.originalWidth : 0, flipV ? g.originalHeight : 0, flipH ? 0
                            : g.originalWidth, flipV ? 0 : g.originalHeight);
                    break;
                case 2:
                case 6:
                    g.type = ShapeGeometry.RECT;
                    if ((options & 1) != 0) {
                        g.roundRate = 20;
                    }
                    if ((options & 4) != 0) {
                        g.roundRate = 50;
                    }
                    break;
                case 3:
                case 8:
                    {
                        g.type = ShapeGeometry.ELLIPSE;
                        if (kind != 8) break;
                        // Turned or cut ellipse: the first detail holds the two end points of the arc.
                        double cx = w / 2.0;
                        double cy = hgt / 2.0;
                        double ux = cx;
                        double uy = 0;
                        double vx = 0;
                        double vy = cy;
                        if (turned) {
                            cx = (corner[0] + corner[4]) / 2;
                            cy = (corner[1] + corner[5]) / 2;
                            ux = (corner[2] - corner[0]) / 2;
                            uy = (corner[3] - corner[1]) / 2;
                            vx = (corner[4] - corner[2]) / 2;
                            vy = (corner[5] - corner[3]) / 2;
                        }
                        double det = ux * vy - uy * vx;
                        double from = 0;
                        double sweep = 2 * PI;
                        if (detail1.size() >= 16 && Math.abs(det) > 1) {
                            double[] angle = new double[2];
                            for (int k = 0; k < 2; k++) {
                                double px = i32At(detail1, 8 * k) * 4.0 - cx;
                                double py = i32At(detail1, 8 * k + 4) * 4.0 - cy;
                                angle[k] = Math.atan2((ux * py - uy * px) / det, (px * vy - py * vx) / det);
                            }
                            boolean whole = i32At(detail1, 0) == i32At(detail1, 8)
                                    && i32At(detail1, 4) == i32At(detail1, 12);
                            if (!whole) {
                                from = angle[0];
                                sweep = angle[1] - angle[0];
                                while (sweep <= 0) {
                                    sweep += 2 * PI;
                                }
                            }
                        }
                        boolean cut = sweep < 2 * PI - 1e-6;
                        if (!cut && !turned) break;
                        g.type = ShapeGeometry.POLYGON;
                        g.points = arcPoints(cx, cy, ux, uy, vx, vy, from, sweep);
                        if (cut && (options & 2) != 0) { // pie
                            int x0 = g.points.get(0);
                            int y0 = g.points.get(1);
                            g.points.addAll(IntList.values((int) cx, (int) cy, x0, y0));
                        } else if (cut) {
                            g.fill.fillType = 0;
                        } else {
                            g.points.set(g.points.size() - 2, g.points.get(0));
                            g.points.set(g.points.size() - 1, g.points.get(1));
                        }
                        break;
                    }
                case 4:
                case 9:
                    {
                        // Quarter ellipse from the top-left to the bottom-right corner, centred bottom-left.
                        g.type = ShapeGeometry.ARC;
                        g.arcType = (options & 2) != 0 ? 1 : 0;
                        if (kind == 9 && turned) {
                            // Quarter arc from the first corner to the third, bulging towards the second.
                            double ox = corner[0] + corner[4] - corner[2];
                            double oy = corner[1] + corner[5] - corner[3];
                            g.type = ShapeGeometry.POLYGON;
                            g.points = arcPoints(ox, oy, corner[0] - ox, corner[1] - oy, corner[4] - ox,
                                    corner[5] - oy, 0, PI / 2);
                            if (g.arcType == 1) {
                                int x0 = g.points.get(0);
                                int y0 = g.points.get(1);
                                g.points.addAll(IntList.values((int) ox, (int) oy, x0, y0));
                            } else {
                                g.fill.fillType = 0;
                            }
                            break;
                        }
                        int cx = flipH ? g.originalWidth : 0;
                        int cy = flipV ? 0 : g.originalHeight;
                        int ax = cx;
                        int ay = flipV ? g.originalHeight : 0;
                        int bx = flipH ? 0 : g.originalWidth;
                        int by = cy;
                        // The arc runs clockwise from the first axis point to the second.
                        if ((flipH ? 1 : 0) != (flipV ? 1 : 0)) {
                            g.points = IntList.values(cx, cy, bx, by, ax, ay);
                        } else {
                            g.points = IntList.values(cx, cy, ax, ay, bx, by);
                        }
                        break;
                    }
                case 5:
                case 7:
                case 10:
                    {
                        g.type = kind == 5 ? ShapeGeometry.POLYGON : ShapeGeometry.CURVE;
                        long n = detail1.size() >= 4 ? u32At(detail1, 0) : 0;
                        for (long i = 0; i < n && (int) (i * 8 + 8) <= detail2.size(); i++) {
                            g.points.add((int) u32At(detail2, (int) (i * 8)) * 4);
                            g.points.add((int) u32At(detail2, (int) (i * 8 + 4)) * 4);
                        }
                        int count2 = g.points.size() / 2;
                        // Kind 7 is curved throughout; kind 10 has a byte for each point (0 = straight to the next).
                        for (int k = 0; kind != 5 && k < count2; k++) {
                            int at = (int) n * 8 + k;
                            g.segmentTypes.add(kind == 7 || at >= detail2.size() || detail2.get(at) != 0 ? 1 : 0);
                        }
                        boolean closed = (options & 32) != 0;
                        if (closed && g.points.size() >= 4) {
                            g.points.add(g.points.get(0));
                            g.points.add(g.points.get(1));
                        }
                        if (kind != 5 && !closed) {
                            g.fill.fillType = 0; // open curves are not filled
                        }
                        break;
                    }
                default:
                    continue;
            }
            if ((kind == 6 || !boxText.isEmpty()) && depth < MAX_DEPTH) {
                // Text box: the paragraph list is stored in the second detail.
                ByteReader lr = new ByteReader(kind == 6 ? detail2 : boxText);
                obj.lists.add(readParagraphList(lr, depth + 1));
                obj.textMargin[0] = obj.textMargin[1] = marginX;
                obj.textMargin[2] = obj.textMargin[3] = marginY;
                if ((options & 16) != 0) {
                    obj.textVertAlign = 1;
                }
            }
            frame.children.add(obj);
        }
    }

    private Control readLine(ByteReader r) {
        ByteList info = r.readBytes(84);
        GenericControl line = new GenericControl(ControlKind.SHAPE, Document.ctrlId('$', 'l', 'i', 'n'));
        line.hasPlacement = true;
        readPlacement(info, true, line.placement);
        // Lines do not push text aside.
        if (!line.placement.treatAsChar()) {
            line.placement.attr = (line.placement.attr & ~(7L << 21)) | (3L << 21);
        }
        ShapeGeometry g = line.geometry;
        g.type = ShapeGeometry.LINE;
        g.originalWidth = line.placement.width;
        g.originalHeight = line.placement.height;
        for (int k = 0; k < 4; k++) {
            g.points.add(i16At(info, 70 + 2 * k) * 4);
        }
        int thickness = u16At(info, 78);
        g.lineWidth = thickness * 4;
        g.lineType = 1;
        int color = u16At(info, 82);
        g.lineColor = color < 8 ? paletteColor(color) : 0;
        return line;
    }
}
