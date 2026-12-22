// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.ByteReader;
import hwpimg.raster.Path;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;

import java.util.ArrayList;

/**
 * [한글] TrueType/OpenType 글꼴 읽기.
 *
 * Reader for TrueType outline fonts (.ttf) and collections (.ttc), written
 * from the OpenType specification. Reads the tables needed for rendering:
 * head, maxp, hhea, hmtx, OS/2, name, cmap (formats 4 and 12), loca and glyf
 * (simple and composite glyphs). Hinting instructions are ignored. Fonts with
 * CFF outlines (.otf) are rejected with ErrorCode.Unsupported.
 */
public final class TrueTypeFont {
    private static final long TAG_TTCF = 0x74746366L; // 'ttcf'
    private static final long TAG_TRUE = 0x74727565L; // 'true'
    private static final long TAG_OTTO = 0x4F54544FL; // 'OTTO'
    private static final long SFNT_V1 = 0x00010000L;
    private static final int MAX_COMPOSITE_DEPTH = 8;

    private ByteList data;
    private long base = 0;
    private int fsType = 0;
    private ArrayList<String> familyNames = new ArrayList<>();
    private ArrayList<String> fullNames = new ArrayList<>();
    private boolean bold = false;
    private boolean italic = false;
    private int weightClass = 400;
    private int unitsPerEm = 1000;
    private int ascender = 0;
    private int descender = 0;
    private int lineGap = 0;
    private int numGlyphs = 0;
    private int numHMetrics = 0;
    private int locaFormat = 0;
    private long hmtx = 0;
    private long loca = 0;
    private long locaLength = 0;
    private long glyf = 0;
    private long glyfLength = 0;
    private long cmap = -1; // offset of the chosen cmap subtable
    private int cmapFormat = 0;
    private boolean symbolCmap = false;

    /** Family names in every language the font lists (name IDs 1 and 16), e.g. "Batang" and "바탕". */
    public ArrayList<String> familyNames() { return familyNames; }

    /** Full face names (name ID 4). */
    public ArrayList<String> fullNames() { return fullNames; }

    public boolean isBold() { return bold; }
    public boolean isItalic() { return italic; }
    public int weightClass() { return weightClass; }
    public int unitsPerEm() { return unitsPerEm; }

    /** Typographic metrics in font units (descender is negative). */
    public int ascender() { return ascender; }

    public int descender() { return descender; }
    public int lineGap() { return lineGap; }
    public int numGlyphs() { return numGlyphs; }
    public boolean hasGlyph(int codePoint) { return glyphIndex(codePoint) != 0; }

    // --- Raw access for embedding the font in PDF output ---
    /** The whole font file (all faces of a collection). */
    public ByteList data() { return data; }

    /** Offset of a table of this face in data(), -1 when absent. */
    public long table(String tag, long[] length) { return findTable(base, tag, length); }

    /** Byte range of a glyph's outline in data(); false for an empty glyph. */
    public boolean glyphBytes(int glyph, long[] start, long[] end) {
        return glyphRange(glyph, start, end);
    }

    /** OS/2 fsType embedding permissions (0 = installable). */
    public int embeddingFlags() { return fsType; }

    private static long tagValue(String tag) {
        return ((long) tag.charAt(0) << 24) | (tag.charAt(1) << 16) | (tag.charAt(2) << 8) | tag.charAt(3);
    }

    private static long faceOffset(ByteList data, int faceIndex) {
        if (data.size() < 12) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a font file");
        }
        long tag = ByteReader.u32beAt(data, 0);
        if (tag == TAG_TTCF) {
            long count = ByteReader.u32beAt(data, 8);
            if (faceIndex < 0 || faceIndex >= count) {
                throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Font face index out of range");
            }
            return ByteReader.u32beAt(data, 12 + 4L * faceIndex);
        }
        if (faceIndex != 0) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Font face index out of range");
        }
        return 0;
    }

    private static double f2dot14(int v) { return v / 16384.0; }
    private static boolean containsName(ArrayList<String> list, String s) { return list.contains(s); }

    /** Number of faces in the file: 1 for .ttf, N for .ttc, 0 when not a TrueType font. */
    // namespace
    public static int faceCount(ByteList data) {
        if (data.size() < 12) return 0;
        long tag = ByteReader.u32beAt(data, 0);
        if (tag == TAG_TTCF) {
            long count = ByteReader.u32beAt(data, 8);
            if (count <= 0 || count > 256 || 12 + 4 * count > (long) data.size()) return 0;
            return (int) count;
        }
        if (tag == SFNT_V1 || tag == TAG_TRUE) return 1;
        return 0;
    }

    private long findTable(long fontOffset, String tag, long[] length) {
        ByteList d = data;
        int numTables = ByteReader.u16beAt(d, fontOffset + 4);
        long want = tagValue(tag);
        for (int i = 0; i < numTables; i++) {
            long rec = fontOffset + 12 + 16L * i;
            if (ByteReader.u32beAt(d, rec) == want) {
                long offset = ByteReader.u32beAt(d, rec + 8);
                length[0] = ByteReader.u32beAt(d, rec + 12);
                if (offset + length[0] > (long) d.size()) {
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "Font table out of bounds: " + tag);
                }
                return offset;
            }
        }
        length[0] = 0;
        return -1;
    }

    /** Parses face `faceIndex`. The buffer is shared, not copied. */
    public static TrueTypeFont load(ByteList data, int faceIndex) {
        if (data == null) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Font data is null");
        }
        ByteList d = data;
        long base = faceOffset(d, faceIndex);
        long version = ByteReader.u32beAt(d, base);
        if (version == TAG_OTTO) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "Fonts with CFF outlines (.otf) are not supported");
        }
        if (version != SFNT_V1 && version != TAG_TRUE) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a TrueType font");
        }
        TrueTypeFont font = new TrueTypeFont();
        font.data = data;
        font.base = base;
        long[] len = {0};
        long head = font.findTable(base, "head", len);
        if (head < 0 || len[0] < 54) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Font has no head table");
        }
        font.unitsPerEm = ByteReader.u16beAt(d, head + 18);
        if (font.unitsPerEm < 16 || font.unitsPerEm > 16384) {
            font.unitsPerEm = 1000;
        }
        int macStyle = ByteReader.u16beAt(d, head + 44);
        font.bold = (macStyle & 1) != 0;
        font.italic = (macStyle & 2) != 0;
        font.locaFormat = ByteReader.i16beAt(d, head + 50);
        long maxp = font.findTable(base, "maxp", len);
        if (maxp < 0 || len[0] < 6) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Font has no maxp table");
        }
        font.numGlyphs = ByteReader.u16beAt(d, maxp + 4);
        long hhea = font.findTable(base, "hhea", len);
        if (hhea < 0 || len[0] < 36) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Font has no hhea table");
        }
        font.ascender = ByteReader.i16beAt(d, hhea + 4);
        font.descender = ByteReader.i16beAt(d, hhea + 6);
        font.lineGap = ByteReader.i16beAt(d, hhea + 8);
        font.numHMetrics = ByteReader.u16beAt(d, hhea + 34);
        font.hmtx = font.findTable(base, "hmtx", len);
        if (font.hmtx < 0 || font.numHMetrics <= 0 || len[0] < 4L * font.numHMetrics) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Font has no valid hmtx table");
        }
        long os2 = font.findTable(base, "OS/2", len);
        if (os2 >= 0 && len[0] >= 78) {
            font.weightClass = ByteReader.u16beAt(d, os2 + 4);
            font.fsType = ByteReader.u16beAt(d, os2 + 8);
            int fsSelection = ByteReader.u16beAt(d, os2 + 62);
            if ((fsSelection & 1) != 0) {
                font.italic = true;
            }
            if ((fsSelection & 0x20) != 0) {
                font.bold = true;
            }
            if ((fsSelection & 0x80) != 0) { // USE_TYPO_METRICS
                font.ascender = ByteReader.i16beAt(d, os2 + 68);
                font.descender = ByteReader.i16beAt(d, os2 + 70);
                font.lineGap = ByteReader.i16beAt(d, os2 + 72);
            }
        }
        if (font.weightClass >= 600) {
            font.bold = true;
        }
        long[] ref = {font.locaLength};
        font.loca = font.findTable(base, "loca", ref);
        font.locaLength = ref[0];
        long[] ref2 = {font.glyfLength};
        font.glyf = font.findTable(base, "glyf", ref2);
        font.glyfLength = ref2[0];
        if (font.loca < 0 || font.glyf < 0) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "Font has no TrueType outlines");
        }
        long name = font.findTable(base, "name", len);
        if (name >= 0) {
            parseNames(d, name, len[0], font.familyNames, font.fullNames);
        }
        long cmap = font.findTable(base, "cmap", len);
        if (cmap < 0) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Font has no cmap table");
        }
        font.selectCmap(cmap, len[0]);
        return font;
    }

    /**
     * Reads family (IDs 1, 16) and full (ID 4) names from a 'name' table at
     * data[offset, offset + length). Shared with FontInfoReader.
     */
    public static void parseNames(ByteList d, long offset, long length, ArrayList<String> familyNames,
            ArrayList<String> fullNames) {
        int count = ByteReader.u16beAt(d, offset + 2);
        long strings = offset + ByteReader.u16beAt(d, offset + 4);
        for (int i = 0; i < count; i++) {
            long rec = offset + 6 + 12L * i;
            if (rec + 12 > offset + length) break;
            int platform = ByteReader.u16beAt(d, rec);
            int encoding = ByteReader.u16beAt(d, rec + 2);
            int nameId = ByteReader.u16beAt(d, rec + 6);
            int len = ByteReader.u16beAt(d, rec + 8);
            long start = strings + ByteReader.u16beAt(d, rec + 10);
            if (nameId != 1 && nameId != 4 && nameId != 16) continue;
            if (start + len > (long) d.size()) continue;
            StringBuilder s = new StringBuilder();
            if (platform == 0 || platform == 3) {
                for (int k = 0; k + 1 < len; k += 2) {
                    s.append((char) ByteReader.u16beAt(d, start + k));
                }
            } else if (platform == 1 && encoding == 0) {
                for (int k = 0; k < len; k++) {
                    int ch = ByteReader.u8At(d, start + k);
                    s.append((char) (ch < 0x80 ? ch : '?'));
                }
            } else {
                continue;
            }
            if (s.length() == 0) continue;
            ArrayList<String> list = nameId == 4 ? fullNames : familyNames;
            if (!containsName(list, s.toString())) {
                list.add(s.toString());
            }
        }
    }

    private void selectCmap(long offset, long length) {
        ByteList d = data;
        int count = ByteReader.u16beAt(d, offset + 2);
        int bestScore = 0;
        for (int i = 0; i < count; i++) {
            long rec = offset + 4 + 8L * i;
            if (rec + 8 > offset + length) break;
            int platform = ByteReader.u16beAt(d, rec);
            int encoding = ByteReader.u16beAt(d, rec + 2);
            long sub = offset + ByteReader.u32beAt(d, rec + 4);
            if (sub + 2 > offset + length) continue;
            int format = ByteReader.u16beAt(d, sub);
            int score = 0;
            if (format == 12 && platform == 3 && encoding == 10) {
                score = 6;
            } else if (format == 12 && platform == 0) {
                score = 5;
            } else if (format == 4 && platform == 3 && encoding == 1) {
                score = 4;
            } else if (format == 4 && platform == 0) {
                score = 3;
            } else if (format == 4 && platform == 3 && encoding == 0) {
                score = 2;
            }
            if (score > bestScore) {
                bestScore = score;
                cmap = sub;
                cmapFormat = format;
                symbolCmap = platform == 3 && encoding == 0;
            }
        }
        if (cmap < 0) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "Font has no Unicode cmap");
        }
    }

    /** Glyph for a Unicode code point, 0 (.notdef) when the font has none. */
    public int glyphIndex(int codePoint) {
        if (cmap < 0 || codePoint < 0) return 0;
        ByteList d = data;
        try {
            if (cmapFormat == 12) {
                long groups = ByteReader.u32beAt(d, cmap + 12);
                long lo = 0;
                long hi = groups - 1;
                while (lo <= hi) {
                    long mid = (lo + hi) / 2;
                    long g = cmap + 16 + 12 * mid;
                    long start = ByteReader.u32beAt(d, g);
                    long end = ByteReader.u32beAt(d, g + 4);
                    if (codePoint < start) {
                        hi = mid - 1;
                    } else if (codePoint > end) {
                        lo = mid + 1;
                    } else {
                        return (int) (ByteReader.u32beAt(d, g + 8) + (codePoint - start));
                    }
                }
                return 0;
            }
            // Format 4: segment mapping to delta values (BMP only).
            int cp = codePoint;
            if (symbolCmap && cp < 0x100) {
                cp += 0xF000;
            }
            if (cp > 0xFFFF) return 0;
            int segCount = ByteReader.u16beAt(d, cmap + 6) / 2;
            long ends = cmap + 14;
            long starts = ends + 2L * segCount + 2;
            long deltas = starts + 2L * segCount;
            long ranges = deltas + 2L * segCount;
            int lo = 0;
            int hi = segCount - 1;
            while (lo < hi) {
                int mid = (lo + hi) / 2;
                if (ByteReader.u16beAt(d, ends + 2L * mid) < cp) {
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            int seg = lo;
            int end = ByteReader.u16beAt(d, ends + 2L * seg);
            int start = ByteReader.u16beAt(d, starts + 2L * seg);
            if (cp > end || cp < start) return 0;
            int delta = ByteReader.u16beAt(d, deltas + 2L * seg);
            int rangeOffset = ByteReader.u16beAt(d, ranges + 2L * seg);
            if (rangeOffset == 0) return (cp + delta) & 0xFFFF;
            long addr = ranges + 2L * seg + rangeOffset + 2L * (cp - start);
            int g = ByteReader.u16beAt(d, addr);
            return g == 0 ? 0 : (g + delta) & 0xFFFF;
        } catch (RuntimeException e) {
            return 0;
        }
    }

    /** Horizontal advance in font units. */
    public int advanceWidth(int glyph) {
        if (glyph < 0) {
            glyph = 0;
        }
        int index = glyph < numHMetrics ? glyph : numHMetrics - 1;
        return ByteReader.u16beAt(data, hmtx + 4L * index);
    }

    private boolean glyphRange(int glyph, long[] start, long[] end) {
        if (glyph < 0 || glyph >= numGlyphs) return false;
        ByteList d = data;
        if (locaFormat == 0) {
            if (2L * glyph + 4 > locaLength) return false;
            start[0] = 2L * ByteReader.u16beAt(d, loca + 2L * glyph);
            end[0] = 2L * ByteReader.u16beAt(d, loca + 2L * glyph + 2);
        } else {
            if (4L * glyph + 8 > locaLength) return false;
            start[0] = ByteReader.u32beAt(d, loca + 4L * glyph);
            end[0] = ByteReader.u32beAt(d, loca + 4L * glyph + 4);
        }
        if (end[0] <= start[0] || end[0] > glyfLength) return false;
        start[0] += glyf;
        end[0] += glyf;
        return true;
    }

    /** Glyphs a composite glyph is built from (none for a simple glyph). */
    public void components(int glyph, IntList out) {
        long[] p = {0};
        long[] end = {0};
        if (!glyphRange(glyph, p, end)) return;
        ByteList data = this.data;
        if (ByteReader.i16beAt(data, p[0]) >= 0) return;
        p[0] += 10;
        int flags = 0;
        do {
            if (p[0] + 4 > end[0]) return;
            flags = ByteReader.u16beAt(data, p[0]);
            out.add(ByteReader.u16beAt(data, p[0] + 2));
            p[0] += 4 + ((flags & 0x0001) != 0 ? 4 : 2);
            if ((flags & 0x0008) != 0) {
                p[0] += 2;
            } else if ((flags & 0x0040) != 0) {
                p[0] += 4;
            } else if ((flags & 0x0080) != 0) {
                p[0] += 8;
            }
        } while ((flags & 0x0020) != 0);
    }

    /** Appends the glyph outline in font units (y axis up) to `out`. */
    public void appendOutline(int glyph, Path out) {
        try {
            appendGlyph(glyph, 1, 0, 0, 1, 0, 0, 0, out);
        } catch (RuntimeException e) {
            // A damaged glyph renders as whatever was read before the damage.
        }
    }

    // Appends `glyph` mapped by x' = a*x + c*y + e, y' = b*x + d*y + f.
    private void appendGlyph(int glyph, double a, double b, double c, double d, double e, double f, int depth,
            Path out) {
        long[] p = {0};
        long[] end = {0};
        if (!glyphRange(glyph, p, end)) return;
        ByteList data = this.data;
        int numContours = ByteReader.i16beAt(data, p[0]);
        p[0] += 10;
        if (numContours < 0) {
            if (depth >= MAX_COMPOSITE_DEPTH) return;
            int flags = 0;
            do {
                flags = ByteReader.u16beAt(data, p[0]);
                int component = ByteReader.u16beAt(data, p[0] + 2);
                p[0] += 4;
                double dx = 0;
                double dy = 0;
                if ((flags & 0x0001) != 0) { // ARG_1_AND_2_ARE_WORDS
                    dx = ByteReader.i16beAt(data, p[0]);
                    dy = ByteReader.i16beAt(data, p[0] + 2);
                    p[0] += 4;
                } else {
                    int b1 = ByteReader.u8At(data, p[0]);
                    int b2 = ByteReader.u8At(data, p[0] + 1);
                    dx = b1 >= 0x80 ? b1 - 0x100 : b1;
                    dy = b2 >= 0x80 ? b2 - 0x100 : b2;
                    p[0] += 2;
                }
                if ((flags & 0x0002) == 0) { // point matching is not supported: no offset
                    dx = 0;
                    dy = 0;
                }
                double ma = 1;
                double mb = 0;
                double mc = 0;
                double md = 1;
                if ((flags & 0x0008) != 0) { // WE_HAVE_A_SCALE
                    ma = md = f2dot14(ByteReader.i16beAt(data, p[0]));
                    p[0] += 2;
                } else if ((flags & 0x0040) != 0) { // WE_HAVE_AN_X_AND_Y_SCALE
                    ma = f2dot14(ByteReader.i16beAt(data, p[0]));
                    md = f2dot14(ByteReader.i16beAt(data, p[0] + 2));
                    p[0] += 4;
                } else if ((flags & 0x0080) != 0) { // WE_HAVE_A_TWO_BY_TWO
                    ma = f2dot14(ByteReader.i16beAt(data, p[0]));
                    mb = f2dot14(ByteReader.i16beAt(data, p[0] + 2));
                    mc = f2dot14(ByteReader.i16beAt(data, p[0] + 4));
                    md = f2dot14(ByteReader.i16beAt(data, p[0] + 6));
                    p[0] += 8;
                }
                // Compose: child point -> (ma,mb,mc,md,dx,dy) -> parent transform.
                double na = a * ma + c * mb;
                double nb = b * ma + d * mb;
                double nc = a * mc + c * md;
                double nd = b * mc + d * md;
                double ne = a * dx + c * dy + e;
                double nf = b * dx + d * dy + f;
                appendGlyph(component, na, nb, nc, nd, ne, nf, depth + 1, out);
            } while ((flags & 0x0020) != 0); // MORE_COMPONENTS
            return;
        }
        if (numContours == 0) return;
        IntList endPts = new IntList(numContours);
        for (int i = 0; i < numContours; i++) {
            endPts.set(i, ByteReader.u16beAt(data, p[0] + 2L * i));
        }
        p[0] += 2L * numContours;
        int numPoints = endPts.get(numContours - 1) + 1;
        int instructionLength = ByteReader.u16beAt(data, p[0]);
        p[0] += 2 + instructionLength;
        IntList flags = new IntList(numPoints);
        for (int i = 0; i < numPoints; ) {
            int fl = ByteReader.u8At(data, p[0]++);
            flags.set(i++, fl);
            if ((fl & 0x08) != 0) { // REPEAT_FLAG
                int repeat = ByteReader.u8At(data, p[0]++);
                for (int r = 0; r < repeat && i < numPoints; r++) {
                    flags.set(i++, fl);
                }
            }
        }
        DoubleList xs = new DoubleList(numPoints);
        DoubleList ys = new DoubleList(numPoints);
        int v = 0;
        for (int i = 0; i < numPoints; i++) {
            int fl = flags.get(i);
            if ((fl & 0x02) != 0) {
                int dv = ByteReader.u8At(data, p[0]++);
                v += (fl & 0x10) != 0 ? dv : -dv;
            } else if ((fl & 0x10) == 0) {
                v += ByteReader.i16beAt(data, p[0]);
                p[0] += 2;
            }
            xs.set(i, v);
        }
        v = 0;
        for (int i = 0; i < numPoints; i++) {
            int fl = flags.get(i);
            if ((fl & 0x04) != 0) {
                int dv = ByteReader.u8At(data, p[0]++);
                v += (fl & 0x20) != 0 ? dv : -dv;
            } else if ((fl & 0x20) == 0) {
                v += ByteReader.i16beAt(data, p[0]);
                p[0] += 2;
            }
            ys.set(i, v);
        }
        // Transform once.
        for (int i = 0; i < numPoints; i++) {
            double x = xs.get(i);
            double y = ys.get(i);
            xs.set(i, a * x + c * y + e);
            ys.set(i, b * x + d * y + f);
        }
        int first = 0;
        for (int ci = 0; ci < numContours; ci++) {
            int last = endPts.get(ci);
            if (last < first || last >= numPoints) break;
            int n = last - first + 1;
            if (n < 2) {
                first = last + 1;
                continue;
            }
            // Find a starting on-curve point (or synthesize one).
            double sx = 0;
            double sy = 0;
            int startIdx = 0; // index (relative) of the first point after the start
            boolean firstOn = (flags.get(first) & 1) != 0;
            boolean lastOn = (flags.get(last) & 1) != 0;
            if (firstOn) {
                sx = xs.get(first);
                sy = ys.get(first);
                startIdx = 1;
            } else if (lastOn) {
                sx = xs.get(last);
                sy = ys.get(last);
                startIdx = 0;
                n -= 1; // the last point is consumed as the start
            } else {
                sx = (xs.get(first) + xs.get(last)) / 2;
                sy = (ys.get(first) + ys.get(last)) / 2;
                startIdx = 0;
            }
            out.moveTo(sx, sy);
            boolean havePending = false;
            double cx = 0;
            double cy = 0;
            int count = firstOn ? n - 1 : n;
            for (int k = 0; k < count; k++) {
                int idx = first + (startIdx + k) % (last - first + 1);
                double x = xs.get(idx);
                double y = ys.get(idx);
                boolean on = (flags.get(idx) & 1) != 0;
                if (on) {
                    if (havePending) {
                        out.quadTo(cx, cy, x, y);
                    } else {
                        out.lineTo(x, y);
                    }
                    havePending = false;
                } else {
                    if (havePending) {
                        double mx = (cx + x) / 2;
                        double my = (cy + y) / 2;
                        out.quadTo(cx, cy, mx, my);
                    }
                    cx = x;
                    cy = y;
                    havePending = true;
                }
            }
            if (havePending) {
                out.quadTo(cx, cy, sx, sy);
            }
            out.close();
            first = last + 1;
        }
    }
}
