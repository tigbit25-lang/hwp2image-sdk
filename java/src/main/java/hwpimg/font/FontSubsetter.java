// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.codec.ByteWriter;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;

import java.util.ArrayList;
import java.util.Set;
import java.util.TreeSet;

/**
 * [한글] 벡터 PDF 에 넣을 글꼴에서 쓴 글자만 남긴다.
 *
 * Builds a stand-alone TrueType font holding only the outlines of the glyphs a
 * document uses, for embedding in PDF output. Glyph numbers are kept (unused
 * glyphs become empty), so a PDF can address glyphs by their original index.
 * Written from the OpenType specification.
 */
public final class FontSubsetter {
    private interface LocaPutFn {
        void call(int v);
    }

    private static class Table {
        public String tag = "";
        public ByteList data = new ByteList();

        public Table() {}

        public Table(String tag, ByteList data) {
            this.tag = tag;
            this.data = data;
        }
    }

    private static long checksum(ByteList d) {
        int sum = 0;
        for (int i = 0; i < d.size(); i += 4) {
            int v = 0;
            for (int k = 0; k < 4; k++) {
                v = (v << 8) | (i + k < d.size() ? d.get(i + k) : 0);
            }
            sum += v;
        }
        return sum & 0xFFFFFFFFL;
    }

    private static ByteList copyTable(TrueTypeFont font, String tag) {
        long[] len = {0};
        long at = font.table(tag, len);
        if (at < 0 || len[0] <= 0 || at + len[0] > (long) font.data().size()) return new ByteList();
        return font.data().sub((int) at, (int) at + (int) len[0]);
    }

    private static void put16(ByteList d, int at, int v) {
        if (at + 2 > d.size()) return;
        d.set(at, (v >> 8) & 0xFF);
        d.set(at + 1, v & 0xFF);
    }

    private static void put32(ByteList d, int at, long v) {
        if (at + 4 > d.size()) return;
        for (int k = 0; k < 4; k++) {
            d.set(at + k, (int) ((v >> (24 - 8 * k)) & 0xFF) & 0xFF);
        }
    }

    /** Font file with the outlines of `glyphs` (and the glyphs composites use) plus glyph 0. */
    // namespace
    public static ByteList subset(TrueTypeFont font, Set<Integer> glyphs) {
        // Close the set over composite glyph components.
        Set<Integer> keep = new TreeSet<>(glyphs);
        keep.add(0);
        IntList todo = IntList.of(keep);
        while (!todo.isEmpty()) {
            int g = todo.back();
            todo.removeLast();
            IntList parts = new IntList();
            font.components(g, parts);
            for (int k2 = 0; k2 < parts.size(); k2++) {
                int c = parts.get(k2);
                if (c >= 0 && c < font.numGlyphs() && keep.add(c)) {
                    todo.add(c);
                }
            }
        }
        // glyf with only the kept outlines; loca in the long format.
        ByteList glyf = new ByteList();
        ByteList loca = new ByteList();
        ByteList src = font.data();
        LocaPutFn locaPut = (v) -> {
            for (int k = 0; k < 4; k++) {
                loca.add((v >> (24 - 8 * k)) & 0xFF);
            }
        };
        for (int g = 0; g < font.numGlyphs(); g++) {
            locaPut.call(glyf.size());
            long[] start = {0};
            long[] end = {0};
            if ((keep.contains(g) ? 1 : 0) == 0 || !font.glyphBytes(g, start, end)) continue;
            glyf.addRange(src, (int) start[0], (int) end[0]);
            while (glyf.size() % 4 != 0) {
                glyf.add(0);
            }
        }
        locaPut.call(glyf.size());
        ArrayList<Table> tables = new ArrayList<>();
        ByteList head = copyTable(font, "head");
        put32(head, 8, 0); // checkSumAdjustment, set below
        put16(head, 50, 1); // indexToLocFormat: long
        String[] copied = {"OS/2", "cvt ", "fpgm", "hhea", "hmtx", "maxp", "name", "prep"};
        for (String tag : copied) {
            ByteList d = copyTable(font, tag);
            if (!d.isEmpty()) {
                tables.add(new Table(tag, d));
            }
        }
        // An empty Windows Unicode cmap: PDF addresses glyphs by index, but readers expect the table.
        ByteWriter cmap = new ByteWriter();
        cmap.u16be(0); // version
        cmap.u16be(1); // one subtable
        cmap.u16be(3); // platform: Windows
        cmap.u16be(1); // encoding: Unicode BMP
        cmap.u32be(12); // offset
        cmap.u16be(4); // format 4
        cmap.u16be(24); // length
        cmap.u16be(0); // language
        cmap.u16be(2); // segCountX2
        cmap.u16be(2); // searchRange
        cmap.u16be(0); // entrySelector
        cmap.u16be(0); // rangeShift
        cmap.u16be(0xFFFF); // endCode
        cmap.u16be(0); // reservedPad
        cmap.u16be(0xFFFF); // startCode
        cmap.u16be(1); // idDelta
        cmap.u16be(0); // idRangeOffset
        tables.add(new Table("cmap", cmap.take()));
        tables.add(new Table("glyf", glyf));
        tables.add(new Table("head", head));
        tables.add(new Table("loca", loca));
        // post format 3: no glyph names.
        ByteList post = copyTable(font, "post");
        if (post.size() >= 32) {
            post.resize(32);
            put32(post, 0, 0x00030000);
            tables.add(new Table("post", post));
        }
        Lists.sort(tables, (a, b) -> a.tag.compareTo(b.tag) < 0);
        int n = tables.size();
        int entrySelector = 0;
        while (2 << entrySelector <= n) {
            entrySelector++;
        }
        int searchRange = 16 << entrySelector;
        ByteWriter out = new ByteWriter();
        out.u32be(0x00010000);
        out.u16be(n);
        out.u16be(searchRange);
        out.u16be(entrySelector);
        out.u16be(n * 16 - searchRange);
        long offset = 12 + 16L * n;
        int headOffset = 0;
        for (Table t : tables) {
            for (int k2 = 0; k2 < t.tag.length(); k2++) {
                char c = t.tag.charAt(k2);
                out.u8(c);
            }
            out.u32be(checksum(t.data));
            out.u32be(offset);
            out.u32be((long) t.data.size());
            if (t.tag.equals("head")) {
                headOffset = (int) offset;
            }
            offset += ((long) t.data.size() + 3) / 4 * 4;
        }
        for (Table t : tables) {
            out.bytes(t.data);
            for (int pad = t.data.size(); pad % 4 != 0; pad++) {
                out.u8(0);
            }
        }
        ByteList file = out.take();
        put32(file, headOffset + 8, (0xB1B0AFBAL - checksum(file)) & 0xFFFFFFFFL);
        return file;
    }

    private FontSubsetter() {}
}
