// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.hwp;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.crypto.HwpCrypto;
import hwpimg.io.ByteReader;
import hwpimg.io.CfbReader;
import hwpimg.io.Inflate;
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

import java.util.ArrayList;

/**
 * [한글] HWP 5.0 (CFB) 문서를 읽어 문서 모델로 만든다.
 *
 * Reads an HWP 5.0 file (CFB container) into the shared document model.
 * 본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다.
 */
public final class HwpParser {
    private static final int MAX_NESTING = 32;
    private static final String SIGNATURE = "HWP Document File";

    private CfbReader cfb;
    private Document doc;
    private ByteList buf = new ByteList(); // stream currently being parsed (records point into it)
    private boolean compressed = true;
    private int nesting = 0; // depth of paragraph lists inside objects, bounded against stack overflow
    private boolean distribution = false;
    private ByteList passwordKey = new ByteList(); // AES-128 key of a password document, else empty

    private interface ToIndexFn {
        int call(long raw);
    }

    private interface ReadStrFn {
        void call(StringBuilder s);
    }

    private HwpParser(CfbReader cfb, Document doc) {
        this.cfb = cfb;
        this.doc = doc;
    }

    private static String toLowerAscii(String s) {
        StringBuilder out = new StringBuilder(s);
        for (int k = 0; k < out.length(); k++) {
            if (out.charAt(k) >= 'A' && out.charAt(k) <= 'Z') {
                out.setCharAt(k, (char) (out.charAt(k) - 'A' + 'a' & 0xFF));
            }
        }
        return out.toString();
    }

    private static String u16ToAscii(String s) {
        StringBuilder out = new StringBuilder();
        for (int k = 0; k < s.length(); k++) {
            char c = s.charAt(k);
            out.append(c < 0x80 ? c : '_');
        }
        return out.toString();
    }

    /** Character controls take one code unit; inline and extended controls take eight. */
    private static boolean isCharControl(int ch) {
        return ch == 0 || ch == 10 || ch == 13 || (ch >= 24 && ch <= 31);
    }

    private static boolean isExtendedControl(int ch) {
        return ch == 1 || ch == 2 || ch == 3 || ch == 11 || ch == 12 || (ch >= 14 && ch <= 18)
                || (ch >= 21 && ch <= 23);
    }

    private static boolean isObjectControl(Control c) { return Document.isObjectKind(c.kind()); }

    public static boolean isHwp5(ByteList data) {
        if (!CfbReader.isCfb(data)) return false;
        try {
            CfbReader cfb = new CfbReader(data.copy());
            return cfb.hasStream("FileHeader");
        } catch (RuntimeException e) {
            return false;
        }
    }

    /**
     * Parses the whole file. `password` (UTF-8) opens password-protected documents and
     * is ignored otherwise. Throws HwpException on failure: Encrypted when a password is
     * needed and none was given, WrongPassword when it does not match.
     */
    public static Document parse(ByteList data, String password) {
        CfbReader cfb = new CfbReader(data.copy());
        Document doc = new Document();
        doc.format = SourceFormat.HWP5;
        HwpParser p = new HwpParser(cfb, doc);
        p.readFileHeader(password);
        p.parseDocInfo();
        p.parseBinDataStreams();
        for (int i = 0; ; i++) {
            // Distribution documents keep the visible text in ViewText; BodyText holds a stub.
            String name = (p.distribution ? "ViewText" : "BodyText") + "/Section" + String.valueOf(i);
            if (!cfb.hasStream(name)) break;
            Section section = new Section();
            try {
                p.parseSection(p.readStreamSalvage(name), section);
            } catch (RuntimeException error) {
                HwpException e = HwpException.of(error);
                if (e.code() == ErrorCode.WRONG_PASSWORD || e.code() == ErrorCode.ENCRYPTED) {
                    throw error;
                }
                doc.damaged = true; // keep the paragraphs read before the damage
            }
            if (section.paragraphs.isEmpty() && doc.damaged) continue;
            doc.sections.add(section);
        }
        if (cfb.damaged()) {
            doc.damaged = true;
        }
        if (doc.sections.isEmpty()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "No BodyText sections");
        }
        Document.finishSections(doc);
        return doc;
    }

    // [한글] 한컴 사용자 영역 글자를 U+A000~ 로 적은 옛 문서(5.0.1.5 까지)인지.
    private boolean oldPrivateUse = false;
    /** [한글] 변경 추적 번호(1부터)마다: 지운 것이고 감추는가. / For each tracked change: a deletion kept out of view. */
    private final ArrayList<Boolean> hiddenChanges = new ArrayList<>(java.util.Collections.singletonList(false));
    private boolean deletedParagraph = false; // 방금 읽은 문단이 끝까지 지워져 감춰졌다

    // [한글] FileHeader 스트림은 있는데 서명이 깨져 있으면 형식 오류가 아니라 손상(CORRUPT_FILE)이다
    // (FileHeader 가 없을 때와 같다). 한글 문서의 CFB 구조 안에서 스트림 내용만 덮어써진 경우다.
    private void readFileHeader(String password) {
        ByteList h = cfb.readStream("FileHeader");
        if (h.size() < 40 || !h.startsWith(SIGNATURE)) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Damaged HWP 5.0 file header");
        }
        ByteReader r = new ByteReader(h);
        r.seek(32);
        long version = r.readU32();
        long flags = r.readU32();
        doc.version = String.valueOf((version >> 24) & 0xFF) + "." + String.valueOf((version >> 16) & 0xFF) + "."
                + String.valueOf((version >> 8) & 0xFF) + "." + String.valueOf(version & 0xFF);
        oldPrivateUse = version < 0x05000106L;
        compressed = (flags & 0x1) != 0;
        distribution = (flags & 0x4) != 0;
        if ((flags & 0x2) != 0) {
            r.readU32(); // license flags
            long encryptVersion = r.readU32();
            if (encryptVersion != 4) {
                throw new HwpException(ErrorCode.UNSUPPORTED,
                        "This HWP password scheme is not supported (EncryptVersion " + String.valueOf(encryptVersion)
                        + "; documents saved by Hangul 7.0 or later use 4)");
            }
            if (password.isEmpty()) {
                throw new HwpException(ErrorCode.ENCRYPTED, "This HWP document needs a password");
            }
            passwordKey = HwpCrypto.hwp5PasswordKey(password);
        }
    }

    private ByteList readStream(String path) {
        ByteList raw = cfb.readStream(path);
        if (!passwordKey.isEmpty()) {
            raw = HwpCrypto.decryptHwp5Stream(raw, passwordKey);
            if (path.equals("DocInfo")) {
                // A wrong key yields noise: DEFLATE fails or the first record is not DOCUMENT_PROPERTIES.
                ByteList plain = new ByteList();
                try {
                    plain = compressed ? Inflate.inflateRaw(raw) : raw.copy();
                } catch (RuntimeException e) {
                    throw new HwpException(ErrorCode.WRONG_PASSWORD, "The password is not correct");
                }
                if (plain.size() < 4 || (plain.get(0) | ((plain.get(1) & 0x3) << 8)) != HwpTag.DOCUMENT_PROPERTIES) {
                    throw new HwpException(ErrorCode.WRONG_PASSWORD, "The password is not correct");
                }
                return plain;
            }
        } else if (distribution && Str.compare(path, 0, 9, "ViewText/") == 0) {
            raw = HwpCrypto.decryptDistributionStream(raw);
        }
        if (!compressed) return raw;
        return Inflate.inflateRaw(raw);
    }

    /** readStream for a damaged file: keeps the bytes before the damage and marks the document. */
    private ByteList readStreamSalvage(String path) {
        if (!passwordKey.isEmpty()) return readStream(path);
        if (!cfb.hasStream(path)) {
            doc.damaged = true;
            return new ByteList();
        }
        try {
            return readStream(path);
        } catch (RuntimeException e) {
            doc.damaged = true;
        }
        boolean[] complete = {true};
        ByteList raw = cfb.readStreamSalvage(path, complete);
        if (distribution && Str.compare(path, 0, 9, "ViewText/") == 0) {
            try {
                raw = HwpCrypto.decryptDistributionStream(raw);
            } catch (RuntimeException e) {
                return new ByteList();
            }
        }
        if (!compressed) return raw;
        return Inflate.inflateRawSalvage(raw, complete);
    }

    // ---------------------------------------------------------------- DocInfo
    // Paragraph head of a numbering level or bullet: attribute, width adjustment, gap, char shape.
    private static void readParaHead(ByteReader r, ParaHead h) {
        long attr = r.readU32();
        h.align = (int) (attr & 0x3);
        h.useInstWidth = (attr & 0x4) != 0;
        h.autoIndent = (attr & 0x8) != 0;
        h.textOffsetPercent = (attr & 0x10) == 0;
        h.numberFormat = (int) ((attr >> 5) & 0xF);
        h.widthAdjust = r.readI16();
        h.textOffset = r.readU16();
        long cs = r.readU32();
        h.charShapeId = cs == 0xFFFFFFFFL ? -1 : (int) cs;
    }

    private void parseDocInfo() {
        buf = readStreamSalvage("DocInfo");
        // DocInfo nests most tables under ID_MAPPINGS; walk the tree depth-first in file order.
        ArrayList<Record> records = new ArrayList<>();
        ArrayList<Record> pending = Record.readTree(buf);
        ArrayList<Record> stack = new ArrayList<>();
        Lists.appendReversed(stack, pending);
        while (!stack.isEmpty()) {
            Record rec = Lists.back(stack);
            stack.remove(stack.size() - 1);
            records.add(rec);
            Lists.appendReversed(stack, rec.children);
        }
        int[] faceCounts = {0, 0, 0, 0, 0, 0, 0};
        boolean haveMappings = false;
        int faceIndex = 0;
        DocInfo info = doc.docInfo;
        for (Record rec : records) {
            ByteReader r = new ByteReader(buf, rec.offset, rec.size);
            switch (rec.tag) {
                case HwpTag.TRACK_CHANGE: {
                    // [한글] 종류(16 넣음, 17 지움, 18·19 모양 바꿈) 2바이트, 날짜 등 20바이트, 그다음 감춤 여부.
                    // Type (17 is a deletion), 20 bytes of date and author, then whether it is hidden.
                    final int change = r.readU16();
                    boolean hidden = false;
                    if (change == 17 && r.remaining() >= 24) {
                        r.skip(20);
                        hidden = r.readU32() == 1;
                    }
                    hiddenChanges.add(hidden);
                    break;
                }
                case HwpTag.DOCUMENT_PROPERTIES:
                    {
                        // [한글] 구역 수 다음에 문서의 시작 번호 여섯 개 (규격 표 14): 쪽, 각주, 미주, 그림, 표, 수식.
                        if (r.remaining() >= 14) {
                            r.readU16();
                            for (int k2 = 0; k2 < info.beginNumbers.length; k2++) {
                                info.beginNumbers[k2] = r.readU16();
                            }
                        }
                        break;
                    }
                case HwpTag.ID_MAPPINGS:
                    {
                        r.readI32(); // bin data count
                        for (int i = 0; i < Lang.LANG_COUNT; i++) {
                            faceCounts[i] = r.readI32();
                        }
                        haveMappings = true;
                        break;
                    }
                case HwpTag.BIN_DATA:
                    {
                        BinDataItem b = new BinDataItem();
                        // Pictures refer to the record order; the stored number names the stream.
                        b.id = info.binData.size() + 1;
                        try {
                            int attr = r.readU16();
                            b.type = BinDataType.fromValue(attr & 0xF);
                            b.compression = (attr >> 4) & 0x3;
                            if (b.type == BinDataType.LINK) {
                                b.linkPath = r.readHwpString();
                                r.readHwpString();
                            } else {
                                b.storageId = r.readU16();
                                b.extension = r.readHwpString();
                            }
                        } catch (RuntimeException e) {
                            // Truncated record: keep defaults so later ids stay aligned.
                        }
                        info.binData.add(b);
                        break;
                    }
                case HwpTag.FACE_NAME:
                    {
                        FaceName f = new FaceName();
                        try {
                            int attr = r.readU8();
                            f.name = r.readHwpString();
                            f.type = attr & 0x03;
                            if ((attr & 0x80) != 0 && r.hasRemaining()) {
                                f.substituteType = r.readU8();
                                f.substituteName = r.readHwpString();
                            }
                        } catch (RuntimeException e) {
                            // Truncated record: keep defaults so later ids stay aligned.
                        }
                        // Distribute faces over the 7 language tables using the ID_MAPPINGS counts.
                        int lang = 0;
                        int acc = 0;
                        if (haveMappings) {
                            while (lang < Lang.LANG_COUNT - 1 && faceIndex >= acc + faceCounts[lang]) {
                                acc += faceCounts[lang];
                                lang++;
                            }
                        }
                        info.faceNames[lang].add(f);
                        faceIndex++;
                        break;
                    }
                case HwpTag.BORDER_FILL:
                    {
                        BorderFill bf = new BorderFill();
                        try {
                            bf.attr = r.readU16();
                            BorderLine[] lines = {bf.left, bf.right, bf.top, bf.bottom};
                            for (int i = 0; i < 4; i++) {
                                lines[i].type = r.readU8();
                                lines[i].width = r.readU8();
                                lines[i].color = (int) r.readU32();
                            }
                            bf.diagonal.type = r.readU8();
                            bf.diagonal.width = r.readU8();
                            bf.diagonal.color = (int) r.readU32();
                            if (r.remaining() >= 4) {
                                int[] alpha = {0};
                                readFill(r, bf, alpha);
                                bf.alpha = alpha[0];
                            }
                        } catch (RuntimeException e) {
                            // Truncated record: keep defaults so later ids stay aligned.
                        }
                        info.borderFills.add(bf);
                        break;
                    }
                case HwpTag.TAB_DEF:
                    {
                        TabDef td = new TabDef();
                        try {
                            int attr = (int) r.readU32();
                            td.autoTabLeft = (attr & 1) != 0;
                            td.autoTabRight = (attr & 2) != 0;
                            long count = r.readU32();
                            for (long i = 0; i < count && r.remaining() >= 8; i++) {
                                TabStop t = new TabStop();
                                t.position = (int) r.readU32() / 2; // stored doubled like ParaShape margins
                                t.type = r.readU8();
                                t.leader = r.readU8();
                                r.readU16();
                                td.stops.add(t);
                            }
                        } catch (RuntimeException e) {
                            // keep what was read
                        }
                        info.tabDefs.add(td);
                        break;
                    }
                case HwpTag.CHAR_SHAPE:
                    {
                        CharShape cs = new CharShape();
                        try {
                            for (int i = 0; i < Lang.LANG_COUNT; i++) {
                                cs.faceIds[i] = r.readU16();
                            }
                            for (int i = 0; i < Lang.LANG_COUNT; i++) {
                                cs.ratios[i] = r.readU8();
                            }
                            for (int i = 0; i < Lang.LANG_COUNT; i++) {
                                cs.spacings[i] = r.readI8();
                            }
                            for (int i = 0; i < Lang.LANG_COUNT; i++) {
                                cs.relSizes[i] = r.readU8();
                            }
                            for (int i = 0; i < Lang.LANG_COUNT; i++) {
                                cs.offsets[i] = r.readI8();
                            }
                            cs.baseSize = r.readI32();
                            if (cs.baseSize > 409600) cs.baseSize = 1000; // 4096pt 를 넘는 깨진 값. A damaged value.
                            cs.attr = r.readU32();
                            cs.shadowX = r.readI8();
                            cs.shadowY = r.readI8();
                            cs.textColor = (int) r.readU32();
                            cs.underlineColor = (int) r.readU32();
                            cs.shadeColor = (int) r.readU32();
                            cs.shadowColor = (int) r.readU32();
                            if (r.remaining() >= 2) {
                                cs.borderFillId = r.readU16();
                            }
                            if (r.remaining() >= 4) {
                                cs.strikeColor = (int) r.readU32();
                            }
                        } catch (RuntimeException e) {
                            // Truncated record: keep defaults so later ids stay aligned.
                        }
                        info.charShapes.add(cs);
                        break;
                    }
                case HwpTag.PARA_SHAPE:
                    {
                        ParaShape ps = new ParaShape();
                        try {
                            ps.attr1 = r.readU32();
                            ps.leftMargin = r.readI32();
                            ps.rightMargin = r.readI32();
                            ps.indent = r.readI32();
                            ps.spacingBefore = r.readI32();
                            ps.spacingAfter = r.readI32();
                            ps.lineSpacing = r.readI32();
                            ps.lineSpacingType = LineSpacingType.fromValue((int) (ps.attr1 & 0x3));
                            ps.tabDefId = r.readU16();
                            ps.numberingId = r.readU16();
                            ps.borderFillId = r.readU16();
                            for (int i = 0; i < 4; i++) {
                                ps.borderSpacing[i] = r.readI16();
                            }
                            if (r.remaining() >= 4) {
                                ps.attr2 = r.readU32();
                            }
                            if (r.remaining() >= 8) {
                                ps.attr3 = r.readU32();
                                ps.lineSpacing = (int) r.readU32();
                                ps.lineSpacingType = LineSpacingType.fromValue((int) (ps.attr3 & 0x1F));
                            }
                        } catch (RuntimeException e) {
                            // Truncated record: keep defaults so later ids stay aligned.
                        }
                        // HWP 5.0 stores paragraph margins, indent and spacing at twice their HWPUNIT
                        // value (HWPX keeps both: the HwpUnitChar <hp:case> branch holds the real values).
                        ps.leftMargin /= 2;
                        ps.rightMargin /= 2;
                        ps.indent /= 2;
                        ps.spacingBefore /= 2;
                        ps.spacingAfter /= 2;
                        if (ps.lineSpacingType != LineSpacingType.PERCENT) {
                            ps.lineSpacing /= 2;
                        }
                        info.paraShapes.add(ps);
                        break;
                    }
                case HwpTag.NUMBERING:
                    {
                        Numbering nb = new Numbering();
                        try {
                            for (int i = 0; i < 7; i++) {
                                readParaHead(r, nb.levels[i]);
                                int len = r.readU16();
                                for (int k = 0; k < len; k++) {
                                    nb.levels[i].format += (char) r.readU16();
                                }
                            }
                            r.readU16(); // start number of the whole numbering
                            for (int i = 0; i < 7 && r.remaining() >= 4; i++) {
                                nb.levels[i].start = (int) r.readU32();
                            }
                            // HWP 2018+: levels 8-10 follow with their start numbers.
                            for (int i = 7; i < Numbering.LEVELS && r.remaining() >= 14; i++) {
                                readParaHead(r, nb.levels[i]);
                                int len = r.readU16();
                                for (int k = 0; k < len && r.remaining() >= 2; k++) {
                                    nb.levels[i].format += (char) r.readU16();
                                }
                            }
                            for (int i = 7; i < Numbering.LEVELS && r.remaining() >= 4; i++) {
                                nb.levels[i].start = (int) r.readU32();
                            }
                        } catch (RuntimeException e) {
                            // keep what was read
                        }
                        info.numberings.add(nb);
                        break;
                    }
                case HwpTag.BULLET:
                    {
                        Bullet b = new Bullet();
                        try {
                            readParaHead(r, b.head);
                            b.bulletChar = (char) r.readU16();
                        } catch (RuntimeException e) {
                            // keep what was read
                        }
                        info.bullets.add(b);
                        break;
                    }
                case HwpTag.STYLE:
                    {
                        Style st = new Style();
                        try {
                            st.name = r.readHwpString();
                            st.englishName = r.readHwpString();
                            st.type = r.readU8();
                            r.readU8(); // next style
                            r.readI16(); // language
                            st.paraShapeId = r.readU16();
                            st.charShapeId = r.readU16();
                        } catch (RuntimeException e) {
                            // Truncated record: keep defaults so later ids stay aligned.
                        }
                        info.styles.add(st);
                        break;
                    }
                default:
                    break;
            }
        }
    }

    private void parseBinDataStreams() {
        ArrayList<String> paths = cfb.streamPaths();
        for (BinDataItem b : doc.docInfo.binData) {
            if (b.type == BinDataType.LINK) continue;
            String wanted = toLowerAscii("BinData/BIN" + Str.hex4(b.storageId) + "." + u16ToAscii(b.extension));
            String found = "";
            for (String p : paths) {
                if (toLowerAscii(p).equals(wanted)) {
                    found = p;
                    break;
                }
            }
            if (found.isEmpty()) {
                // 확장자가 없거나 다른 이름: 같은 번호의 스트림 (BIN0001, BIN0001.xxx).
                String stem = toLowerAscii("BinData/BIN" + Str.hex4(b.storageId));
                for (String p : paths) {
                    String lp = toLowerAscii(p);
                    if (lp.equals(stem) || (lp.length() > stem.length() && Str.compare(lp, 0, stem.length(),
                            stem) == 0 && lp.charAt(stem.length()) == '.')) {
                        found = p;
                        break;
                    }
                }
            }
            if (found.isEmpty()) continue;
            ByteList raw = cfb.readStream(found);
            if (!passwordKey.isEmpty()) {
                raw = HwpCrypto.decryptHwp5Stream(raw, passwordKey);
            }
            boolean comp = b.compression == 1 || (b.compression == 0 && compressed);
            if (comp) {
                try {
                    b.data = Inflate.inflateRaw(raw);
                } catch (RuntimeException e) {
                    b.data = raw.copy(); // some writers store uncompressed data despite the flag
                }
            } else {
                b.data = raw;
            }
        }
    }

    // ---------------------------------------------------------------- BodyText
    private void parseSection(ByteList stream, Section section) {
        buf = stream.copy();
        ArrayList<Record> records = Record.readTree(buf);
        int[] index = {0};
        section.paragraphs = parseParagraphRun(records, index, -1);
        // [한글] 마지막 쪽·임의 쪽 바탕쪽(한글 2010 이후)은 구역 정의 아래가 아니라 구역 문단의 머리 아래에
        // LIST_HEADER + 문단들로 저장된다. LIST_HEADER 의 바탕쪽 정보(쪽 크기 뒤 18번째 바이트의 u16)는
        // 3 이면 마지막 쪽, 4 이상이면 임의 쪽(그 값 - 3 번째 쪽)이고, 22번째 바이트의 0번 비트가 '겹치게 하기'다.
        // Last-page and optional master pages are stored as a LIST_HEADER and paragraphs under a
        // paragraph header of the section: the u16 at byte 18 is 3 for the last page and 3 + n for
        // the optional page n; bit 0 of byte 22 draws it over the usual master page.
        SectionDefControl secDef = null;
        for (Paragraph p : section.paragraphs) {
            for (Control c : p.controls) {
                if (secDef == null && c.kind() == ControlKind.SECTION_DEF) secDef = (SectionDefControl) c;
            }
        }
        for (int r = 0; r < records.size() && secDef != null; r++) {
            if (records.get(r).tag != HwpTag.PARA_HEADER) continue;
            ArrayList<Record> ch = records.get(r).children;
            int[] i = {0};
            while (i[0] < ch.size()) {
                Record lh = ch.get(i[0]);
                i[0]++;
                if (lh.tag != HwpTag.LIST_HEADER || lh.size < 24) continue;
                ByteReader br = new ByteReader(buf, lh.offset, lh.size);
                int count = br.readU16();
                br.skip(16); // attr, (u16), text width, text height, text/number references
                int kind = br.readU16();
                br.skip(2);
                int flags = br.readU8();
                int type = kind >= 4 ? 4 : kind;
                secDef.lists.add(parseParagraphRun(ch, i, count > 0 ? count : -1));
                // 이름 없이 덧붙은 목록이 있으면 종류 표를 목록 수에 맞춘 뒤 이 바탕쪽을 넣는다.
                while (secDef.masterPageTypes.size() + 1 < secDef.lists.size()) secDef.masterPageTypes.add(4);
                while (secDef.masterPageNumbers.size() + 1 < secDef.lists.size()) secDef.masterPageNumbers.add(0);
                while (secDef.masterPageDuplicate.size() + 1 < secDef.lists.size()) secDef.masterPageDuplicate.add(0);
                secDef.masterPageTypes.add(type);
                secDef.masterPageNumbers.add(kind >= 4 ? kind - 3 : 0);
                secDef.masterPageDuplicate.add((flags & 1) != 0 ? 1 : 0);
            }
        }
        // The first section definition sets the page size of this section.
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

    private ArrayList<Paragraph> parseParagraphRun(ArrayList<Record> siblings, int[] index, int maxCount) {
        ArrayList<Paragraph> out = new ArrayList<>();
        int taken = 0;
        ArrayList<LineSeg> handed = new ArrayList<>(); // 지운 문단이 남긴 줄
        nesting++;
        while (index[0] < siblings.size() && siblings.get(index[0]).tag == HwpTag.PARA_HEADER) {
            if (maxCount >= 0 && taken >= maxCount) break;
            taken++;
            // Objects nested deeper than any real document are left out: this bounds the stack.
            if (nesting > MAX_NESTING) {
                doc.damaged = true;
                index[0]++;
                continue;
            }
            try {
                Paragraph para = parseParagraph(siblings.get(index[0]));
                // [한글] 끝까지 지워져 감춰진 문단은 줄도 차지하지 않는다. 다음 문단과 한 줄로 이어졌으면 저장된 줄은 지운 문단에
                // 있으므로 넘겨준다 (한컴 PDF로 확인).
                // A paragraph deleted whole takes no line. Joined to the next one, it may hold the stored line of both.
                final boolean gone = deletedParagraph && index[0] + 1 < siblings.size()
                        && siblings.get(index[0] + 1).tag == HwpTag.PARA_HEADER && (maxCount < 0 || taken < maxCount);
                if (!handed.isEmpty() && para.lineSegs.isEmpty()) para.lineSegs = handed;
                handed = new ArrayList<>();
                if (gone) {
                    if (para.lineSegs.size() == 1) handed = para.lineSegs;
                } else {
                    out.add(para);
                }
            } catch (RuntimeException e) {
                doc.damaged = true; // a damaged paragraph is left out, the rest is kept
            }
            index[0]++;
        }
        nesting--;
        return out;
    }

    private static boolean inRanges(ArrayList<long[]> ranges, int at) {
        for (long[] x : ranges) {
            if (at >= x[0] && at < x[1]) return true;
        }
        return false;
    }

    private Paragraph parseParagraph(Record header) {
        Paragraph para = new Paragraph();
        if (header.size >= 12) {
            ByteReader r = new ByteReader(buf, header.offset, header.size);
            r.readU32(); // char count
            r.readU32(); // control mask
            para.paraShapeId = r.readU16();
            para.styleId = r.readU8();
            para.breakType = r.readU8();
        }
        // Controls first: the k-th extended control character in the text maps to the k-th CTRL_HEADER.
        ArrayList<Control> ctrls = new ArrayList<>();
        for (Record child : header.children) {
            if (child.tag == HwpTag.CTRL_HEADER) {
                try {
                    ctrls.add(parseControl(child));
                } catch (RuntimeException e) {
                    // Damaged control: keep a placeholder so text/control pairing stays in step.
                    ctrls.add(new GenericControl(ControlKind.OTHER, 0));
                }
            }
        }
        // [한글] 변경 추적에서 지운 글자 가운데 감추기로 저장된 것은 인쇄되지 않으므로 넣지 않는다 (HWPX의 hide="1"과 같음).
        // 저장된 줄 정보는 이미 감춘 모습의 것이다.
        // Deleted text recorded as hidden is not printed; the stored lines already leave it out.
        ArrayList<long[]> deleted = new ArrayList<>(); // 시작, 끝
        for (Record child : header.children) {
            if (child.tag != HwpTag.PARA_RANGE_TAG) continue;
            ByteReader r = new ByteReader(buf, child.offset, child.size);
            while (r.remaining() >= 12) {
                final long a = r.readU32();
                final long b = r.readU32();
                final long tag = r.readU32();
                final int id = (int) (tag & 0xFFFFFF);
                if (((tag >> 24) & 0xFF) != 17 || id >= hiddenChanges.size() || !hiddenChanges.get(id)) continue;
                deleted.add(new long[] {a, b});
            }
        }
        boolean endDeleted = false;
        StringBuilder chars = new StringBuilder();
        IntList rawPos = new IntList(); // raw code-unit position of each text character
        int nextCtrl = 0;
        // 안내문뿐인 누름틀 안 (필드 시작 3 ~ 필드 끝 4): 글자를 넣지 않는다 (인쇄되지 않음).
        // 위치(pos)는 그대로 세어 글자 모양/줄 정보의 위치 대응은 유지된다.
        int guideDepth = 0;
        for (Record child : header.children) {
            if (child.tag != HwpTag.PARA_TEXT) continue;
            ByteReader r = new ByteReader(buf, child.offset, child.size);
            int units = child.size / 2;
            int pos = 0;
            while (pos < units) {
                int ch = r.readU16();
                if (guideDepth > 0 && ch >= 32) {
                    para.reflow = true;
                    pos++;
                    continue;
                }
                if (!deleted.isEmpty() && inRanges(deleted, pos)) {
                    if (ch == 13) endDeleted = true;
                    if (ch >= 32 || isCharControl(ch)) {
                        pos++;
                        if (ch == 13) break;
                        continue;
                    }
                    // 지운 개체는 그리지 않는다. 필드와 구역 정의 등은 그대로 읽는다. / A deleted object is not drawn.
                    if (ch == 9 || (isExtendedControl(ch) && nextCtrl < ctrls.size() && isObjectControl(ctrls.get(nextCtrl)))) {
                        if (ch != 9) ctrls.remove(nextCtrl);
                        final int skip = units - pos < 8 ? units - pos : 8;
                        r.skip((skip - 1) * 2);
                        pos += skip;
                        continue;
                    }
                }
                if (ch >= 32) {
                    if (oldPrivateUse && ch >= 0xA000 && ch <= 0xA8FF) {
                        // [한글] 5.0.1.5 까지의 문서는 한컴 사용자 영역 글자(U+F0000~)를 U+A000~ 로 적었다.
                        // Documents up to 5.0.1.5 stored Hancom's private-use characters (U+F0000..) at U+A000..
                        chars.append(Character.toChars(0xF0000 + (ch - 0xA000)));
                        rawPos.add(pos);
                        rawPos.add(pos);
                        pos++;
                        continue;
                    }
                    chars.append((char) ch);
                    rawPos.add(pos);
                    pos++;
                    continue;
                }
                if (isCharControl(ch)) {
                    char mapped = (char) 0;
                    if (ch == 10) {
                        mapped = '\n';
                    } else if (ch == 24) {
                        mapped = '-'; // [한글] 하이픈: 줄 가운데서도 보인다 (목차 점선 "-----" 등)
                    } else if (ch == 30) {
                        mapped = (char) 0x00A0;
                    } else if (ch == 31) {
                        mapped = (char) 0x2007;
                    }
                    if (mapped != 0 && guideDepth == 0) {
                        chars.append(mapped);
                        rawPos.add(pos);
                    }
                    pos++;
                    if (ch == 13) break; // paragraph end
                    continue;
                }
                // Inline or extended control: 8 code units.
                if (ch == 9) {
                    if (guideDepth == 0) {
                        chars.append('\t');
                        rawPos.add(pos);
                    }
                } else if (ch == 4) {
                    if (guideDepth > 0) {
                        guideDepth--; // 필드 끝
                    }
                } else if (isExtendedControl(ch) && nextCtrl < ctrls.size()) {
                    Control c = ctrls.get(nextCtrl++);
                    if (ch == 3) {
                        // 필드 시작: 안내문 누름틀이면 끝까지 글자를 뺀다. 다른 필드도 깊이를 맞춰 센다.
                        GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
                        if (guideDepth > 0 || (g != null && g.guideField)) {
                            guideDepth++;
                        }
                    }
                    GenericControl dut = c instanceof GenericControl ? (GenericControl) c : null;
                    if (dut != null && guideDepth == 0 && !dut.dutMain.isEmpty()) {
                        // 덧말: 본문 글자는 문단 글자로 넣고 (같은 위치), 덧말은 그 범위에 붙여 둔다.
                        Paragraph.Ruby ruby = dut.dutRuby.copy();
                        ruby.start = chars.length();
                        for (int k = 0; k < dut.dutMain.length(); k++) {
                            char m = dut.dutMain.charAt(k);
                            chars.append(m);
                            rawPos.add(pos);
                        }
                        ruby.end = chars.length();
                        if (!ruby.text.isEmpty()) {
                            para.rubies.add(ruby);
                        }
                    } else if (isObjectControl(c)) {
                        chars.append(Document.OBJECT_CHAR);
                        rawPos.add(pos);
                    } else if (Document.isFieldControl(c.kind())) {
                        chars.append(Document.FIELD_CHAR);
                        rawPos.add(pos);
                    }
                }
                int skip = units - pos < 8 ? units - pos : 8;
                r.skip((skip - 1) * 2);
                pos += skip;
            }
        }
        para.text = chars.toString();
        para.controls = ctrls;
        deletedParagraph = endDeleted && para.text.isEmpty() && para.controls.isEmpty();
        ToIndexFn toIndex = (raw) -> {
            int i = 0;
            while (i < rawPos.size() && rawPos.get(i) < raw) {
                i++;
            }
            return i;
        };
        for (Record child : header.children) {
            ByteReader r = new ByteReader(buf, child.offset, child.size);
            if (child.tag == HwpTag.PARA_CHAR_SHAPE) {
                while (r.remaining() >= 8) {
                    CharShapeRun run = new CharShapeRun();
                    run.start = toIndex.call(r.readU32());
                    run.charShapeId = (int) r.readU32();
                    para.charShapeRuns.add(run);
                }
            } else if (child.tag == HwpTag.PARA_RANGE_TAG) {
                // Range tags: start, end, then a type (high byte; 2 is the highlighter pen) and its colour.
                while (r.remaining() >= 12) {
                    long a = r.readU32();
                    long b = r.readU32();
                    long tag = r.readU32();
                    if (((tag >> 24) & 0xFF) != 2) continue;
                    Paragraph.Highlight h = new Paragraph.Highlight();
                    h.start = toIndex.call(a);
                    h.end = toIndex.call(b);
                    h.color = (int) (tag & 0xFFFFFF);
                    if (h.end > h.start) {
                        para.highlights.add(h);
                    }
                }
            } else if (child.tag == HwpTag.PARA_LINE_SEG) {
                while (r.remaining() >= 36) {
                    LineSeg ls = new LineSeg();
                    ls.textStart = toIndex.call(r.readU32());
                    ls.vertPos = r.readI32();
                    ls.lineHeight = r.readI32();
                    ls.textHeight = r.readI32();
                    ls.baselineGap = r.readI32();
                    ls.lineSpacing = r.readI32();
                    ls.columnStart = r.readI32();
                    ls.segmentWidth = r.readI32();
                    ls.flags = r.readU32();
                    para.lineSegs.add(ls);
                }
            }
        }
        return para;
    }

    private void parsePlacement(Record ctrl, ObjectPlacement p) {
        ByteReader r = new ByteReader(buf, ctrl.offset, ctrl.size);
        if (r.remaining() < 4 + 24) return;
        r.readU32(); // ctrl id
        p.attr = r.readU32();
        p.vertOffset = r.readI32();
        p.horzOffset = r.readI32();
        p.width = (int) r.readU32();
        p.height = (int) r.readU32();
        p.zOrder = r.readI32();
        if (r.remaining() >= 8) {
            for (int i = 0; i < 4; i++) {
                p.outerMargin[i] = r.readI16();
            }
        }
        p.widthRelTo = Math.min(4, (int) ((p.attr >> 15) & 0x7));
        p.heightRelTo = Math.min(2, (int) ((p.attr >> 18) & 0x3));
    }

    // [한글] 양식 개체 속성 값: "이름:형식:값" (wstring 은 "이름:wstring:글자수:글자"). 없으면 빈 글.
    // A form object property value ("Key:type:value"; wstring "Key:wstring:len:text").
    private static String formValue(String props, String key) {
        int at = props.indexOf(key + ":");
        if (at < 0) return "";
        int typeEnd = props.indexOf(':', at + key.length() + 1);
        if (typeEnd < 0) return "";
        String kind = props.substring(at + key.length() + 1, typeEnd);
        int from = typeEnd + 1;
        if (kind.equals("wstring")) {
            int lenEnd = props.indexOf(':', from);
            if (lenEnd < 0) return "";
            int len = 0;
            for (int i = from; i < lenEnd; i++) {
                char c = props.charAt(i);
                if (c < '0' || c > '9') return "";
                len = len * 10 + (c - '0');
            }
            int start = lenEnd + 1;
            return props.substring(Math.min(start, props.length()), Math.min(props.length(), start + len));
        }
        int end = props.indexOf(' ', from);
        return props.substring(from, end < 0 ? props.length() : end);
    }

    // [한글] 양식 개체의 숫자 속성 (숫자가 아니면 fallback).
    private static long formNumber(String props, String key, long fallback) {
        String v = formValue(props, key);
        if (v.isEmpty()) return fallback;
        long n = 0;
        for (int i = 0; i < v.length(); i++) {
            char c = v.charAt(i);
            if (c < '0' || c > '9') return fallback;
            n = n * 10 + (c - '0');
        }
        return n;
    }

    private Control parseControl(Record ctrl) {
        long[] id = {0};
        {
            ByteReader r = new ByteReader(buf, ctrl.offset, ctrl.size);
            if (r.remaining() >= 4) {
                id[0] = r.readU32();
            }
        }
        if (id[0] == Document.ctrlId('s', 'e', 'c', 'd')) {
            SectionDefControl sec = new SectionDefControl();
            {
                ByteReader r = new ByteReader(buf, ctrl.offset, ctrl.size);
                r.skip(4);
                if (r.remaining() >= 6) {
                    long attr = r.readU32();
                    sec.hideFirstEmptyLine = (attr & (1L << 19)) != 0;
                    // [한글] 16-18번 비트: 본문 글자 방향 (0 가로, 1·2 세로).
                    sec.textDirection = (int) ((attr >> 16) & 0x7);
                    sec.firstPageHide = (int) (attr & 0x3F);
                    // [한글] 8번 비트: 첫 쪽에만 테두리, 9번 비트: 첫 쪽에만 배경.
                    if ((attr & (1L << 8)) != 0) sec.firstPageOnly |= 8;
                    if ((attr & (1L << 9)) != 0) sec.firstPageOnly |= 16;
                    // Master pages present, stored in this order: every page, even, odd.
                    for (int t = 0; t < 3; t++) {
                        if ((attr & (1L << (29 + t))) != 0) {
                            sec.masterPageTypes.add(t);
                        }
                    }
                    sec.columnGap = r.readI16();
                    if (r.remaining() >= 10) {
                        // [한글] 세로 줄맞춤(줄 격자) 간격, 가로 줄맞춤 간격, 기본 탭 간격.
                        sec.lineGrid = r.readU16();
                        r.skip(6); // character grid, default tab
                        sec.outlineNumberingId = r.readU16();
                        // [한글] 구역의 시작 번호 (규격 표 129): 쪽, 그림, 표, 수식. 0 이면 앞 구역에 이어서 센다.
                        if (r.remaining() >= 8) {
                            for (int k2 = 0; k2 < sec.startNumbers.length; k2++) {
                                sec.startNumbers[k2] = r.readU16();
                            }
                        }
                    }
                }
            }
            int noteShapes = 0;
            boolean pageBorderRead = false;
            for (Record c : ctrl.children) {
                if (c.tag == HwpTag.FOOTNOTE_SHAPE && c.size >= 26 && noteShapes < 2) {
                    // attr, user symbol, prefix, suffix, start number, separator length (i32),
                    // above, below, between (u16), line type, line width (u8), colour.
                    NoteShape ns = noteShapes == 0 ? sec.footnoteShape : sec.endnoteShape;
                    noteShapes++;
                    ByteReader r = new ByteReader(buf, c.offset, c.size);
                    long attr = r.readU32();
                    ns.placement = (int) ((attr >> 8) & 0x3);
                    ns.numberFormat = (int) (attr & 0xFF);
                    ns.userChar = (char) r.readU16();
                    ns.prefix = (char) r.readU16();
                    ns.suffix = (char) r.readU16();
                    ns.startNumber = r.readU16();
                    ns.numbering = (int) ((attr >> 10) & 0x3);
                    ns.lineLength = r.readI32();
                    ns.aboveLine = r.readU16();
                    ns.belowLine = r.readU16();
                    ns.betweenNotes = r.readU16();
                    ns.lineType = r.readU8();
                    ns.lineWidth = r.readU8();
                    ns.lineColor = (int) (r.readU32() & 0xFFFFFF);
                }
                if (c.tag == HwpTag.PAGE_BORDER_FILL && c.size >= 14 && !pageBorderRead) {
                    // The first record holds both pages: attr (bit 0 reference, 1/2 header/footer
                    // inside), offsets left, right, top, bottom, border fill id. Hancom measures the
                    // offsets from the body when bit 0 is set (HWPX textBorder="PAPER") and from the
                    // paper edge when it is clear, as its own output shows.
                    pageBorderRead = true;
                    ByteReader r = new ByteReader(buf, c.offset, c.size);
                    long attr = r.readU32();
                    PageBorder pb = sec.pageBorder;
                    pb.paper = (attr & 1) == 0;
                    pb.headerInside = (attr & 2) != 0;
                    pb.footerInside = (attr & 4) != 0;
                    // [한글] 3~4번 비트: 배경을 채울 영역 (0 종이, 1 쪽, 2 테두리).
                    pb.fillArea = (int) ((attr >> 3) & 0x3);
                    for (int k = 0; k < 4; k++) {
                        pb.offset[k] = r.readI16();
                    }
                    pb.borderFillId = r.readU16();
                }
                if (c.tag == HwpTag.PAGE_DEF && c.size >= 40) {
                    ByteReader r = new ByteReader(buf, c.offset, c.size);
                    PageDef pd = sec.pageDef;
                    pd.width = (int) r.readU32();
                    pd.height = (int) r.readU32();
                    pd.marginLeft = (int) r.readU32();
                    pd.marginRight = (int) r.readU32();
                    pd.marginTop = (int) r.readU32();
                    pd.marginBottom = (int) r.readU32();
                    pd.marginHeader = (int) r.readU32();
                    pd.marginFooter = (int) r.readU32();
                    pd.marginGutter = (int) r.readU32();
                    pd.attr = r.readU32();
                }
            }
            collectLists(ctrl.children, sec); // master pages
            // Lists the attribute does not name (later Hancom versions: last page, optional page).
            while (sec.masterPageTypes.size() < sec.lists.size()) {
                sec.masterPageTypes.add(4);
            }
            return sec;
        }
        if (id[0] == Document.ctrlId('t', 'b', 'l', ' ')) {
            TableControl table = new TableControl();
            parsePlacement(ctrl, table.placement);
            parseTable(ctrl, table);
            return table;
        }
        if (id[0] == Document.ctrlId('g', 's', 'o', ' ')) {
            Control shape = null;
            for (Record c : ctrl.children) {
                if (c.tag == HwpTag.SHAPE_COMPONENT) {
                    shape = parseShapeComponent(c, 0);
                    break;
                }
            }
            if (shape == null) {
                shape = new GenericControl(ControlKind.SHAPE, id[0]);
            }
            // Caption: LIST_HEADER + paragraphs directly under the CTRL_HEADER.
            ArrayList<Record> ch = ctrl.children;
            {
                int[] i = {0};
                for (; i[0] < ch.size(); ) {
                    if (ch.get(i[0]).tag == HwpTag.LIST_HEADER) {
                        readCaption(ch.get(i[0]), shape, shape.lists.size());
                        i[0]++;
                        shape.lists.add(parseParagraphRun(ch, i, -1));
                    } else {
                        i[0]++;
                    }
                }
            }
            // The object placement (position on the page) lives in the CTRL_HEADER.
            if (shape.kind() == ControlKind.PICTURE) {
                PictureControl pic = (PictureControl) shape;
                parsePlacement(ctrl, pic.placement);
                Document.useCurrentSize(pic.placement, pic.geometry);
            } else {
                GenericControl g = (GenericControl) shape;
                parsePlacement(ctrl, g.placement);
                g.hasPlacement = true;
                Document.useCurrentSize(g.placement, g.geometry);
                Document.adoptCurrentSize(g);
            }
            return shape;
        }
        if (id[0] == Document.ctrlId('f', 'o', 'r', 'm')) {
            // [한글] 양식 개체: 위치·크기는 CTRL_HEADER, 속성은 FORM_OBJECT 레코드의 글자열
            // ("CommonSet:set:..:Name:wstring:9:CheckBox1 ForeColor:int:0 ... Caption:wstring:5:..."). 앞 4바이트가
            // 종류 ("tbc+" 선택 상자, "tbr+" 라디오 단추, "tde+" 입력 상자, "bmc+" 콤보 상자 등).
            // A form object: placement in the CTRL_HEADER, properties as text in the FORM_OBJECT record.
            GenericControl g = new GenericControl(ControlKind.SHAPE, id[0]);
            parsePlacement(ctrl, g.placement);
            StringBuilder type = new StringBuilder();
            StringBuilder props = new StringBuilder();
            for (Record c : ctrl.children) {
                if (c.tag != HwpTag.FORM_OBJECT || c.size < 14) continue;
                for (int k = 0; k < 4; k++) {
                    type.append((char) buf.get(c.offset + k));
                }
                ByteReader r = new ByteReader(buf, c.offset + 8, c.size - 8);
                r.readU32(); // property text length
                while (r.remaining() >= 2) {
                    char ch = (char) r.readU16();
                    if (ch != 0) props.append(ch);
                }
                break;
            }
            String t = type.toString();
            int kind = Document.FORM_BUTTON;
            if (t.equals("tbc+")) {
                kind = Document.FORM_CHECK;
            } else if (t.equals("tbr+")) {
                kind = Document.FORM_RADIO;
            } else if (t.equals("tde+")) {
                kind = Document.FORM_EDIT;
            } else if (t.equals("bmc+")) {
                kind = Document.FORM_COMBO;
            } else if (t.equals("tsl+")) {
                kind = Document.FORM_LIST;
            } else if (t.equals("rbs+")) {
                kind = Document.FORM_SCROLL;
            }
            String p = props.toString();
            String caption = formValue(p, kind == Document.FORM_EDIT ? "Text" : "Caption");
            int charShape = (int) formNumber(p, "CharShapeID", 0);
            ArrayList<CharShape> shapes = doc.docInfo.charShapes;
            int size = charShape >= 0 && charShape < shapes.size() ? shapes.get(charShape).baseSize : 1000;
            // 색은 모델과 같은 COLORREF(0x00BBGGRR) 정수.
            Document.makeFormBox(g, kind, caption, formNumber(p, "Value", 0) == 1, charShape, size,
                    !formValue(p, "DrawFrame").equals("0"), (int) formNumber(p, "ForeColor", 0),
                    (int) formNumber(p, "BackColor", 0xFFFFFF), formNumber(p, "BackStyle", 1) == 1);
            return g;
        }
        if (id[0] == Document.ctrlId('e', 'q', 'e', 'd')) {
            EquationControl eq = new EquationControl();
            parsePlacement(ctrl, eq.placement);
            for (Record c : ctrl.children) {
                if (c.tag != HwpTag.EQEDIT) continue;
                try {
                    ByteReader r = new ByteReader(buf, c.offset, c.size);
                    r.readU32(); // attributes
                    eq.script = r.readHwpString();
                    eq.fontSize = (int) r.readU32();
                    eq.color = (int) r.readU32();
                    eq.baseline = r.readI16();
                    if (r.remaining() >= 4) {
                        r.readU16();
                        r.readHwpString(); // version
                        if (r.remaining() >= 2) {
                            eq.fontName = r.readHwpString();
                        }
                    }
                } catch (RuntimeException e) {
                    // keep what was read
                }
            }
            collectLists(ctrl.children, eq); // caption
            return eq;
        }
        ControlKind kind = ControlKind.OTHER;
        if (id[0] == Document.ctrlId('c', 'o', 'l', 'd')) {
            kind = ControlKind.COLUMN_DEF;
        } else if (id[0] == Document.ctrlId('h', 'e', 'a', 'd')) {
            kind = ControlKind.HEADER;
        } else if (id[0] == Document.ctrlId('f', 'o', 'o', 't')) {
            kind = ControlKind.FOOTER;
        } else if (id[0] == Document.ctrlId('f', 'n', ' ', ' ')) {
            kind = ControlKind.FOOTNOTE;
        } else if (id[0] == Document.ctrlId('e', 'n', ' ', ' ')) {
            kind = ControlKind.ENDNOTE;
        } else if (id[0] == Document.ctrlId('a', 't', 'n', 'o')) {
            kind = ControlKind.AUTO_NUMBER;
        } else if (id[0] == Document.ctrlId('p', 'g', 'n', 'p')) {
            kind = ControlKind.PAGE_NUMBER_POS;
        } else if (id[0] == Document.ctrlId('p', 'g', 'h', 'd')) {
            kind = ControlKind.PAGE_HIDE;
        } else if (id[0] == Document.ctrlId('n', 'w', 'n', 'o')) {
            kind = ControlKind.NEW_NUMBER;
        } else if (id[0] == Document.ctrlId('t', 'c', 'p', 's')) {
            kind = ControlKind.COMPOSE;
        }
        GenericControl generic = new GenericControl(kind, id[0]);
        try {
            ByteReader r = new ByteReader(buf, ctrl.offset, ctrl.size);
            r.skip(4);
            if (id[0] == Document.ctrlId('t', 'd', 'u', 't')) {
                // 덧말: 본문 [u16 길이][글자], 덧말 [u16 길이][글자], 위치, 크기 비율, 선택 사항, 스타일, 정렬 (각 u32).
                ReadStrFn readStr = (s) -> {
                    int len = r.remaining() >= 2 ? r.readU16() : 0;
                    for (int i = 0; i < len && r.remaining() >= 2; i++) {
                        char ch = (char) r.readU16();
                        if (ch >= 32) {
                            s.append(ch);
                        }
                    }
                };
                StringBuilder text = new StringBuilder(generic.dutMain);
                readStr.call(text);
                generic.dutMain = text.toString();
                StringBuilder text2 = new StringBuilder(generic.dutRuby.text);
                readStr.call(text2);
                generic.dutRuby.text = text2.toString();
                if (r.remaining() >= 4) {
                    generic.dutRuby.position = (int) r.readU32();
                }
                if (r.remaining() >= 4) {
                    generic.dutRuby.sizeRatio = (int) r.readU32();
                }
                if (r.remaining() >= 8) {
                    r.skip(8);
                }
                if (r.remaining() >= 4) {
                    generic.dutRuby.align = (int) r.readU32();
                }
            } else if (id[0] == Document.ctrlId('%', 'c', 'l', 'k')) {
                // 누름틀: 속성 bit 15 는 "필드 내용이 수정됨". 0 이면 안의 글자는 안내문이다.
                if (r.remaining() >= 4) {
                    generic.guideField = (r.readU32() & 0x8000) == 0;
                }
            } else if (kind == ControlKind.COMPOSE) {
                // Length, the characters, then the frame type.
                int len = r.remaining() >= 2 ? r.readU16() : 0;
                for (int i = 0; i < len && r.remaining() >= 2; i++) {
                    char ch = (char) r.readU16();
                    if (ch >= 32) {
                        generic.composeText += ch;
                    }
                }
                if (r.remaining() >= 1) {
                    generic.composeFrame = r.readU8();
                }
                // Inner character size, then how the characters stand: 0 side by side, 1 overlapping.
                if (r.remaining() >= 2) {
                    r.skip(1);
                    generic.composeSpread = r.readU8() == 0;
                }
            } else if (kind == ControlKind.HEADER || kind == ControlKind.FOOTER) {
                if (r.remaining() >= 4) {
                    generic.applyPage = (int) (r.readU32() & 0x3);
                }
            } else if (kind == ControlKind.AUTO_NUMBER) {
                if (r.remaining() >= 4) {
                    long attr = r.readU32();
                    generic.numberType = (int) (attr & 0xF);
                    generic.numberFormat = (int) ((attr >> 4) & 0xFF);
                }
            } else if (kind == ControlKind.COLUMN_DEF) {
                if (r.remaining() >= 4) {
                    int attr = r.readU16();
                    generic.columnType = attr & 0x3;
                    generic.columnCount = (attr >> 2) & 0xFF;
                    if (generic.columnCount < 1) {
                        generic.columnCount = 1;
                    }
                    boolean sameWidth = (attr & 0x1000) != 0;
                    generic.columnGap = r.readI16();
                    if (!sameWidth && generic.columnCount > 1 && r.remaining() >= 4 * generic.columnCount) {
                        // Columns of different widths: each column's width and the gap after it, as
                        // shares of 32768 (the body width).
                        for (int k = 0; k < generic.columnCount; k++) {
                            generic.columnWidths.add(r.readU16());
                            generic.columnGaps.add(r.readU16());
                        }
                    }
                    // [한글] 이어서 속성 2(u16), 단 구분선 종류(u8)·굵기(u8)·색(u32).
                    if (r.remaining() >= 8) {
                        r.readU16();
                        generic.columnLineType = r.readU8();
                        generic.columnLineWidth = r.readU8();
                        generic.columnLineColor = (int) (r.readU32() & 0xFFFFFF);
                    }
                }
            } else if (kind == ControlKind.PAGE_HIDE) {
                if (r.remaining() >= 4) {
                    generic.hideFlags = (int) (r.readU32() & 0x3F);
                }
            } else if (kind == ControlKind.NEW_NUMBER) {
                if (r.remaining() >= 6) {
                    generic.numberType = (int) (r.readU32() & 0xF);
                    generic.newNumber = r.readU16();
                }
            } else if (kind == ControlKind.PAGE_NUMBER_POS) {
                if (r.remaining() >= 12) {
                    long attr = r.readU32();
                    generic.numberFormat = (int) (attr & 0xFF);
                    generic.pageNumberPosition = (int) ((attr >> 8) & 0xF);
                    r.readU16(); // user symbol
                    r.readU16(); // prefix
                    r.readU16(); // suffix
                    if (r.remaining() >= 2) {
                        generic.sideChar = (char) r.readU16();
                    }
                }
            }
        } catch (RuntimeException e) {
            // Short record: keep defaults.
        }
        collectLists(ctrl.children, generic);
        return generic;
    }

    private Control parseShapeComponent(Record component, int depth) {
        for (Record c : component.children) {
            if (c.tag == HwpTag.SHAPE_COMPONENT_PICTURE) {
                PictureControl p = new PictureControl();
                parseShapeHeader(component, p.geometry, depth);
                ByteReader r = new ByteReader(buf, c.offset, c.size);
                if (r.remaining() >= 12) {
                    p.geometry.lineColor = (int) r.readU32();
                    p.geometry.lineWidth = r.readI32();
                    p.geometry.lineType = (int) (r.readU32() & 0x3F);
                    r.seek(0);
                }
                if (r.remaining() >= 73) {
                    r.seek(44);
                    p.cropLeft = r.readI32();
                    p.cropTop = r.readI32();
                    p.cropRight = r.readI32();
                    p.cropBottom = r.readI32();
                    // Image adjustments, contrast first as Hancom writes them (see the fill reader).
                    r.seek(68);
                    p.contrast = (byte) r.readU8();
                    p.brightness = (byte) r.readU8();
                    p.effect = r.readU8();
                    p.binDataId = r.readU16();
                    // [한글] 이어서 테두리 투명도(u8), 개체 번호(u32), 그림 효과 플래그(u32), 효과가 없으면 바로
                    // 그림 원본 크기(너비·높이, HWPUNIT). 자르기 값은 이 원본 크기 기준이다 (96dpi 가 아닌 그림).
                    if (r.remaining() >= 17) {
                        r.seek(78);
                        long effects = r.readU32();
                        int ow = r.readI32();
                        int oh = r.readI32();
                        if (effects == 0 && ow >= p.cropRight && oh >= p.cropBottom && ow > 0 && oh > 0) {
                            p.originalWidth = ow;
                            p.originalHeight = oh;
                        }
                    }
                }
                return p;
            }
            // [한글] 동영상: 종류(u32, 0 로컬·1 웹), 로컬이면 동영상 BinData 번호(u16), 웹이면 태그 글(길이 u16 + 글자),
            // 그다음 미리보기 그림 BinData 번호(u16). 미리보기 그림에 재생 표시를 얹어 그린다.
            if (c.tag == HwpTag.VIDEO_DATA) {
                PictureControl p = new PictureControl();
                p.video = true;
                parseShapeHeader(component, p.geometry, depth);
                ByteReader r = new ByteReader(buf, c.offset, c.size);
                if (r.remaining() >= 6) {
                    long type = r.readU32();
                    if (type == 0) {
                        r.readU16();
                    } else {
                        int len = r.readU16();
                        if (r.remaining() >= len * 2) r.skip(len * 2);
                    }
                    if (r.remaining() >= 2) p.binDataId = r.readU16();
                }
                return p;
            }
            if (c.tag == HwpTag.SHAPE_COMPONENT_OLE) {
                // Embedded object (chart, spreadsheet ...): drawn from the preview kept in its BinData.
                PictureControl p = new PictureControl();
                p.ole = true;
                parseShapeHeader(component, p.geometry, depth);
                ByteReader r = new ByteReader(buf, c.offset, c.size);
                if (c.size == 24) {
                    // 속성을 2바이트로 쓴 변형 (일부 편집기가 만든 파일): 속성, 크기 x/y, BinData 번호, 테두리.
                    r.readU16();
                    r.readI32();
                    r.readI32();
                    p.binDataId = r.readU16();
                    p.geometry.lineColor = (int) r.readU32();
                    p.geometry.lineWidth = r.readI32();
                    p.geometry.lineType = (int) (r.readU32() & 0x3F);
                } else if (r.remaining() >= 14) {
                    r.readU32(); // property
                    r.readI32(); // extent x
                    r.readI32(); // extent y
                    if (c.size == 26) {
                        p.binDataId = r.readU16();
                        p.geometry.lineColor = (int) r.readU32();
                        p.geometry.lineWidth = r.readI32();
                        p.geometry.lineType = (int) (r.readU32() & 0x3F);
                    } else if (r.remaining() >= 4) {
                        p.binDataId = (int) (r.readU32() & 0xFFFF);
                    } else {
                        p.binDataId = r.readU16();
                    }
                }
                return p;
            }
        }
        GenericControl shape = new GenericControl(ControlKind.SHAPE, 0);
        parseShapeHeader(component, shape.geometry, depth);
        int[] i = {0};
        ArrayList<Record> ch = component.children;
        while (i[0] < ch.size()) {
            Record rec = ch.get(i[0]);
            if (rec.tag == HwpTag.SHAPE_COMPONENT) {
                if (depth < 32) {
                    shape.children.add(parseShapeComponent(rec, depth + 1)); // grouped member
                }
                i[0]++;
            } else if (rec.tag == HwpTag.LIST_HEADER) {
                ByteReader r = new ByteReader(buf, rec.offset, rec.size);
                int count = r.remaining() >= 2 ? r.readU16() : -1;
                if (r.remaining() >= 14) {
                    r.seek(4);
                    long listAttr = r.readU32();
                    shape.textVertAlign = (int) ((listAttr >> 5) & 0x3);
                    // [한글] 0~2번 비트: 글자 방향 (0 가로, 1 세로, 2 세로(모든 글자)).
                    shape.textDirection = (int) (listAttr & 0x7);
                    for (int k = 0; k < 4; k++) {
                        shape.textMargin[k] = r.readI16();
                    }
                }
                i[0]++;
                shape.lists.add(parseParagraphRun(ch, i, count > 0 ? count : -1)); // text box
            } else {
                if (rec.tag >= HwpTag.SHAPE_COMPONENT_LINE && rec.tag <= HwpTag.SHAPE_COMPONENT_CURVE) {
                    parseShapeData(rec, shape.geometry);
                }
                i[0]++;
            }
        }
        return shape;
    }

    private void parseShapeHeader(Record component, ShapeGeometry g, int depth) {
        g.inGroup = depth > 0;
        try {
            ByteReader r = new ByteReader(buf, component.offset, component.size);
            if (r.remaining() < 8) return;
            long id1 = r.readU32();
            long id2 = r.readU32();
            if (id1 != id2) {
                r.seek(4); // group members carry the id once
            }
            r.readI32(); // offset x within the group
            r.readI32(); // offset y
            r.readU16(); // group level
            r.readU16(); // local version
            g.originalWidth = (int) r.readU32();
            g.originalHeight = (int) r.readU32();
            g.currentWidth = (int) r.readU32();
            g.currentHeight = (int) r.readU32();
            r.readU32(); // flip
            r.readI16(); // rotation angle
            r.readI32(); // rotation centre
            r.readI32();
            // Rendering matrices: a translation, then (scale, rotation) pairs; composed in order.
            int count = r.readU16();
            double[] m = new double[6];
            for (int k = 0; k < 6; k++) {
                m[k] = r.readF64();
            }
            for (int n = 0; n < count && n < 64; n++) {
                double[] scale = new double[6];
                double[] rot = new double[6];
                for (int k = 0; k < 6; k++) {
                    scale[k] = r.readF64();
                }
                for (int k = 0; k < 6; k++) {
                    rot[k] = r.readF64();
                }
                ShapeMath.compose(m, rot);
                ShapeMath.compose(m, scale);
            }
            for (int k = 0; k < 6; k++) {
                g.matrix[k] = m[k];
            }
            if (id1 == Document.ctrlId('$', 'c', 'o', 'n')) return; // groups have no outline or fill
            if (r.remaining() >= 13) {
                g.lineColor = (int) r.readU32();
                g.lineWidth = r.readI32();
                long lineAttr = r.readU32();
                g.lineType = (int) (lineAttr & 0x3F);
                g.setLineEnds(lineAttr);
                r.readU8(); // outline style
            }
            if (r.remaining() >= 4) {
                int[] ref = {g.fillAlpha};
                readFill(r, g.fill, ref);
                g.fillAlpha = ref[0];
            }
            if (r.remaining() >= 16) {
                g.shadowType = (int) (r.readU32() & 0xFF);
                g.shadowColor = (int) (r.readU32() & 0xFFFFFF);
                g.shadowOffsetX = r.readI32();
                g.shadowOffsetY = r.readI32();
                if (r.remaining() >= 6) {
                    r.readU32(); // instance id
                    r.readU8(); // outline alpha
                    g.shadowAlpha = r.readU8();
                }
            }
        } catch (RuntimeException e) {
            // Short record: keep what was read.
        }
    }

    private void parseShapeData(Record data, ShapeGeometry g) {
        try {
            ByteReader r = new ByteReader(buf, data.offset, data.size);
            switch (data.tag) {
                case HwpTag.SHAPE_COMPONENT_LINE:
                    g.type = ShapeGeometry.LINE;
                    for (int k = 0; k < 4; k++) {
                        g.points.add(r.readI32());
                    }
                    // [한글] 연결선은 뒤에 종류(0~2 직선, 3~5 꺾임, 6~8 곡선), 이어진 개체와 자리 네 값, 점 목록(x, y, 점 종류)이 온다.
                    // A connector goes on with its kind, the two objects it joins and the points it passes.
                    // (직선은 끝에 2바이트 속성만 있다. / A plain line ends with two bytes of flags.)
                    if (r.remaining() >= 24) {
                        long kind = r.readU32();
                        for (int k = 0; k < 4; k++) r.readU32();
                        int count = (int) Math.min(r.readU32(), (long) (r.remaining() / 10));
                        IntList inner = new IntList();
                        for (int k = 0; k < count; k++) {
                            int x = r.readI32();
                            int y = r.readI32();
                            r.readU16(); // 점 종류 (첫 점 3, 안쪽 2, 마지막 26)
                            inner.add(x);
                            inner.add(y);
                        }
                        g.setConnector((int) (Math.min(kind, 9L) / 3), inner);
                    }
                    break;
                case HwpTag.SHAPE_COMPONENT_RECTANGLE:
                    g.type = ShapeGeometry.RECT;
                    g.roundRate = r.readU8();
                    break;
                case HwpTag.SHAPE_COMPONENT_ELLIPSE:
                    g.type = ShapeGeometry.ELLIPSE;
                    break;
                case HwpTag.SHAPE_COMPONENT_ARC:
                    g.type = ShapeGeometry.ARC;
                    g.arcType = r.readU8();
                    for (int k = 0; k < 6; k++) {
                        g.points.add(r.readI32());
                    }
                    break;
                case HwpTag.SHAPE_COMPONENT_POLYGON:
                case HwpTag.SHAPE_COMPONENT_CURVE:
                    {
                        g.type = data.tag == HwpTag.SHAPE_COMPONENT_POLYGON ? ShapeGeometry.POLYGON
                                : ShapeGeometry.CURVE;
                        int count = r.readI32();
                        if (count < 0) {
                            count = 0;
                        }
                        count = Math.min(count, r.remaining() / 8);
                        for (int k = 0; k < count; k++) {
                            g.points.add(r.readI32());
                            g.points.add(r.readI32());
                        }
                        if (g.type == ShapeGeometry.CURVE) {
                            for (int k = 0; k + 1 < count && r.remaining() > 0; k++) {
                                g.segmentTypes.add(r.readU8());
                            }
                        }
                        break;
                    }
                default:
                    break;
            }
        } catch (RuntimeException e) {
            // keep what was read
        }
    }

    /**
     * Reads a fill block (BORDER_FILL and shape components share it). `alpha` gets the
     * transparency byte when present.
     */
    private static void readFill(ByteReader r, BorderFill fill, int[] alpha) {
        fill.fillType = r.readU32();
        if (fill.fillType == 0) return;
        if ((fill.fillType & 0x1) != 0 && r.remaining() >= 12) {
            // A colour whose top byte is 0xFF is no colour (Hancom leaves such a fill transparent).
            ToIndexFn colour = c -> c >> 24 == 0xFF ? -1 : (int) c;
            fill.backgroundColor = colour.call(r.readU32());
            fill.patternColor = colour.call(r.readU32());
            fill.patternType = r.readI32();
        }
        if ((fill.fillType & 0x4) != 0 && r.remaining() >= 21) {
            // The specification lists INT16 fields; files use a byte and UINT32s.
            fill.gradientType = r.readU8();
            fill.gradientAngle = (int) (r.readU32() & 0xFFFF);
            fill.gradientCenterX = (int) (r.readU32() & 0xFFFF);
            fill.gradientCenterY = (int) (r.readU32() & 0xFFFF);
            r.readU32(); // blur
            long count = Math.min(r.readU32(), 64);
            if (count > 2) {
                for (long i = 0; i < count && r.remaining() >= 4; i++) {
                    r.readI32(); // stop positions
                }
            }
            for (long i = 0; i < count && r.remaining() >= 4; i++) {
                fill.gradientColors.add((int) r.readU32());
            }
        }
        if ((fill.fillType & 0x2) != 0 && r.remaining() >= 6) {
            fill.imageMode = r.readU8();
            // The specification lists brightness before contrast; Hancom writes contrast first
            // (its watermark preset, brightness 70 and contrast -50, is stored as CE 46).
            fill.imageContrast = (byte) r.readU8();
            fill.imageBrightness = (byte) r.readU8();
            fill.imageEffect = r.readU8();
            fill.imageBinDataId = r.readU16();
        }
        if (r.remaining() < 4) return;
        long extra = r.readU32(); // additional properties (gradient blur centre)
        if (extra > 0) {
            r.skip((int) Math.min(extra, r.remaining()));
        }
        if (r.remaining() >= 1) {
            alpha[0] = r.readU8();
        }
    }

    /** Reads the caption attributes from a caption list header (list `listIndex` of the control). */
    private void readCaption(Record header, Control control, int listIndex) {
        // Caption list header: paragraph count, list attributes, then (from byte 8) the caption
        // attributes (bits 0-1 side), width, gap and the longest line width.
        if (header.size < 18) return;
        ByteReader r = new ByteReader(buf, header.offset, header.size);
        r.seek(4);
        control.caption.vertAlign = (int) ((r.readU32() >> 5) & 0x3);
        long attr = r.readU32();
        control.caption.list = listIndex;
        control.caption.side = (int) (attr & 0x3);
        control.caption.width = (int) r.readU32();
        control.caption.gap = r.readI16();
    }

    private void collectLists(ArrayList<Record> children, Control control) {
        int[] i = {0};
        while (i[0] < children.size()) {
            Record rec = children.get(i[0]);
            if (rec.tag == HwpTag.LIST_HEADER) {
                ByteReader r = new ByteReader(buf, rec.offset, rec.size);
                int count = r.remaining() >= 2 ? r.readU16() : -1;
                // [한글] 머리말·꼬리말 목록 속성의 5~6번 비트는 영역 안 세로 정렬 (0 위, 1 가운데, 2 아래).
                // Header/footer list: bits 5-6 of the attribute place the text in the area.
                if ((control.kind() == ControlKind.HEADER || control.kind() == ControlKind.FOOTER)
                        && control.lists.isEmpty() && rec.size >= 8) {
                    r.seek(4);
                    ((GenericControl) control).textVertAlign = (int) ((r.readU32() >> 5) & 0x3);
                }
                i[0]++;
                control.lists.add(parseParagraphRun(children, i, count > 0 ? count : -1));
                continue;
            }
            i[0]++;
        }
    }

    private void parseTable(Record ctrl, TableControl table) {
        ArrayList<Record> ch = ctrl.children;
        int[] i = {0};
        // Caption (LIST_HEADER before TABLE) and the table record.
        while (i[0] < ch.size() && ch.get(i[0]).tag != HwpTag.TABLE) {
            if (ch.get(i[0]).tag == HwpTag.LIST_HEADER) {
                readCaption(ch.get(i[0]), table, table.lists.size());
                i[0]++;
                table.lists.add(parseParagraphRun(ch, i, -1));
                continue;
            }
            i[0]++;
        }
        if (i[0] >= ch.size()) return;
        {
            ByteReader r = new ByteReader(buf, ch.get(i[0]).offset, ch.get(i[0]).size);
            long attr = r.readU32();
            table.pageBreak = (int) (attr & 0x3) == 2 ? 2 : (int) (attr & 0x3) == 0 ? 0 : 1;
            table.repeatHeader = (attr & 0x4) != 0;
            table.noAdjust = (attr & 0x8) != 0;
            table.rows = r.readU16();
            table.cols = r.readU16();
            table.cellSpacing = r.readI16();
            for (int k = 0; k < 4; k++) {
                table.padding[k] = r.readI16();
            }
            for (int k = 0; k < table.rows && r.remaining() >= 2; k++) {
                r.readI16();
            }
            if (r.remaining() >= 2) {
                table.borderFillId = r.readU16();
            }
            // Cell zones (5.0.1 and later): count, then start row/column, end row/column, border
            // fill (row first, as the same tables saved as HWPX show).
            int zones = r.remaining() >= 2 ? r.readU16() : 0;
            for (int k = 0; k < zones && r.remaining() >= 10; k++) {
                TableControl.Zone z = new TableControl.Zone();
                z.row0 = r.readU16();
                z.col0 = r.readU16();
                z.row1 = r.readU16();
                z.col1 = r.readU16();
                z.borderFillId = r.readU16();
                table.zones.add(z);
            }
        }
        i[0]++;
        ArrayList<DoubtfulMargins> doubtful = new ArrayList<>();
        while (i[0] < ch.size()) {
            Record rec = ch.get(i[0]);
            if (rec.tag != HwpTag.LIST_HEADER) {
                i[0]++;
                continue;
            }
            TableCell cell = new TableCell();
            ByteReader r = new ByteReader(buf, rec.offset, rec.size);
            int count = r.readU16();
            long listAttr = r.readU32();
            // Bit 0: the cell has its own margins ("hasMargin" in HWPX); without it the table's
            // inner margins apply (see TableControl.applyTableMargins).
            int cellFlags = r.readU16();
            boolean ownMargins = (cellFlags & 0x1) != 0;
            cell.header = (cellFlags & 0x4) != 0;
            cell.vertAlign = (int) ((listAttr >> 21) & 0x3);
            cell.textDirection = (int) ((listAttr >> 16) & 0x7);
            if (r.remaining() >= 26) {
                cell.col = r.readU16();
                cell.row = r.readU16();
                cell.colSpan = r.readU16();
                cell.rowSpan = r.readU16();
                if (cell.colSpan < 1) {
                    cell.colSpan = 1;
                }
                if (cell.rowSpan < 1) {
                    cell.rowSpan = 1;
                }
                cell.width = (int) r.readU32();
                cell.height = (int) r.readU32();
                for (int k = 0; k < 4; k++) {
                    cell.padding[k] = r.readI16();
                }
                cell.borderFillId = r.readU16();
                // Some files carry garbage cell margins (negative, or larger than the cell). Hancom
                // lays such cells out with the table's own inner margins.
                boolean bad = false;
                for (int k = 0; k < 4; k++) {
                    bad = bad || cell.padding[k] < 0;
                }
                if (cell.width > 0 && cell.padding[0] + cell.padding[1] >= cell.width) {
                    bad = true;
                }
                // [한글] 저장 높이가 위아래 여백의 합과 같은 칸(내용 높이 0으로 저장, 행은 내용에 맞춰 커짐)은
                // 정상이다. 한컴 2024는 칸 자체 여백을 쓴다.
                if (cell.height > 0 && cell.padding[2] + cell.padding[3] > cell.height) {
                    // 저장 높이가 282 처럼 최소값뿐인 칸일 수 있다. 표를 다 읽은 뒤 표 높이로 판단한다 (keepCountedMargins).
                    if (!bad && ownMargins) {
                        doubtful.add(new DoubtfulMargins(table.cells.size(), cell.padding.clone()));
                    }
                    bad = true;
                }
                if (bad) {
                    for (int k = 0; k < 4; k++) {
                        cell.padding[k] = table.padding[k];
                    }
                } else if (ownMargins) {
                    cell.ownMargins = true;
                } else {
                    Document.applyTableMargins(cell, table);
                }
            }
            i[0]++;
            cell.listIndex = table.lists.size();
            table.lists.add(parseParagraphRun(ch, i, count > 0 ? count : -1));
            // [한글] 목록 헤더 속성 19-20번 비트: 문단의 줄바꿈 (1 자간을 조종하여 한 줄을 유지).
            // Bits 19-20 of the list header: 1 keeps each paragraph on one line.
            if (((listAttr >> 19) & 0x3) == 1) {
                for (Paragraph para : Lists.back(table.lists)) {
                    para.oneLine = true;
                }
            }
            table.cells.add(cell);
        }
        keepCountedMargins(table, doubtful);
    }

    /** 저장된 칸 높이보다 큰 여백을 가진 칸과 그 여백 (left, right, top, bottom). A cell whose own margins are taller than its stored height. */
    private static final class DoubtfulMargins {
        final int cell;
        final int[] padding;

        DoubtfulMargins(int cell, int[] padding) {
            this.cell = cell;
            this.padding = padding;
        }
    }

    /**
     * [한글] 칸 높이를 최소값(282)으로만 적은 표가 있다. 칸마다 자기 위아래 여백과 저장된 줄 높이를 더해 행 높이를 잡았을 때
     * 저장된 표 높이와 맞으면 그 여백은 진짜이므로 되살린다 (한컴 2024). 맞지 않으면 표 여백을 쓴 채로 둔다.
     * Some tables store only a token cell height. When rows made of the cells' own margins and stored
     * lines add up to the stored table height, those margins are real and are kept.
     */
    private static void keepCountedMargins(TableControl table, ArrayList<DoubtfulMargins> doubtful) {
        if (doubtful.isEmpty() || table.rows <= 0) return;
        int[] rows = new int[table.rows];
        int next = 0;
        for (int i = 0; i < table.cells.size(); i++) {
            TableCell cell = table.cells.get(i);
            // 여백이 의심스럽지 않은 칸은 저장 높이와 내용 높이 가운데 큰 값을 센다 (m043 답안표의 빈 행 두 개).
            // Cells whose margins are not in doubt count with the larger of their stored and content heights.
            final boolean sure = next >= doubtful.size() || doubtful.get(next).cell != i;
            final int[] pad = sure ? cell.padding : doubtful.get(next).padding;
            if (!sure) next++;
            if (cell.rowSpan != 1 || cell.row < 0 || cell.row >= table.rows) continue;
            int text = 0;
            for (Paragraph p : table.lists.get(cell.listIndex)) {
                if (!p.lineSegs.isEmpty()) text = Math.max(text, Lists.back(p.lineSegs).vertPos + Lists.back(p.lineSegs).lineHeight);
            }
            rows[cell.row] = Math.max(rows[cell.row], Math.max(text + pad[2] + pad[3], sure ? cell.height : 0));
        }
        long total = 0;
        for (int row : rows) total += row;
        if (Math.abs(total - table.placement.height) > table.rows) return;
        for (DoubtfulMargins d : doubtful) {
            TableCell cell = table.cells.get(d.cell);
            for (int k = 0; k < 4; k++) cell.padding[k] = d.padding[k];
            cell.ownMargins = true;
        }
    }
}
