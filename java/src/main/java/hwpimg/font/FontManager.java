// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.FileUtil;
import hwpimg.util.ByteList;

import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] 글꼴 이름으로 설치된 글꼴이나 내장 글꼴을 찾는다.
 *
 * Chooses the font for a face name from the document. Fonts added from a
 * folder or from memory win when their family name matches; otherwise the
 * embedded fonts are used: Nanum Myeongjo for serif faces (바탕, 명조, 궁서,
 * Times ...) and Nanum Gothic for sans faces (돋움, 굴림, 고딕, Arial ...).
 * Every set ends with the embedded fallback font for Hanja and symbols.
 */
public final class FontManager {
    public static final int CLASS_SERIF = 0;
    public static final int CLASS_SANS = 1;

    // Keywords (normalized) that mark a sans-serif face. Everything else is drawn
    // with the serif font, which matches the HWP default 함초롬바탕.
    private static final String[] SANS_KEYWORDS = {"고딕", "돋움", "굴림", "헤드라인", "그래픽", "샘물", "엽서", "둥근", "맑은", "제목",
            "울릉도", "휴먼모음", "휴먼엑스포", "휴먼옛체", "튼튼",
            "gothic", "dotum", "gulim", "sans", "arial", "helvetica", "verdana", "tahoma", "segoe", "calibri",
            "malgun", "consolas", "courier"};

    // Faces drawn with heavy strokes: the embedded bold font stands in for them.
    private static final String[] HEAVY_KEYWORDS = {"헤드라인", "견고딕", "견명조", "태고딕", "굵은", "black", "heavy", "extrabold",
            "bold"};

    /**
     * [한글] 글꼴 이름(공백 없는 소문자)에 이 낱말이 있으면 비슷한 내장 글꼴로 그린다. 위에서부터 처음 맞는 것을 쓴다.
     * 한컴 2024 PDF의 글자 모양과 오픈소스 글꼴을 글자마다 견주어 가장 비슷한 것을 골랐다. 역할 -1 은 나눔 글꼴이
     * 더 비슷한 글꼴이다. 둘째 값은 보통, 셋째 값은 굵게 속성일 때의 역할이다.
     * The first keyword found in the normalized name decides; role -1 marks faces for which the Nanum fonts are closest.
     */
    private static final Object[][] LOOK_ALIKE_FACES = {
            {"나눔", -1, -1},
            {"nanum", -1, -1},
            {"맑은", -1, -1},
            {"malgun", -1, -1},
            {"함초롬", -1, -1},
            {"hcr", -1, -1},
            {"엽서", -1, -1},
            {"arialblack", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"arial", EmbeddedFonts.ARIAL_REGULAR, EmbeddedFonts.ARIAL_BOLD},
            {"helvetica", EmbeddedFonts.ARIAL_REGULAR, EmbeddedFonts.ARIAL_BOLD},
            {"timesnewroman", EmbeddedFonts.TIMES_REGULAR, EmbeddedFonts.TIMES_BOLD},
            {"calibri", EmbeddedFonts.CALIBRI_REGULAR, EmbeddedFonts.CALIBRI_BOLD},
            {"couriernew", EmbeddedFonts.COURIER_REGULAR, EmbeddedFonts.COURIER_BOLD},
            {"hy견고딕", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"hygothic-extra", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"헤드라인", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"headline", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"튼튼", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"휴먼옛체", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"휴먼엑스포", EmbeddedFonts.HEADLINE, EmbeddedFonts.HEADLINE},
            {"견고딕", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"태고딕", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"울릉도", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"휴먼모음", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"윤고딕240", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"윤고딕250", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"윤고딕760", EmbeddedFonts.GOTHIC_BOLD, EmbeddedFonts.GOTHIC_BOLD},
            {"고딕", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"돋움", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"굴림", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"그래픽", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"dotum", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"gulim", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"hygothic", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
            {"hygraphic", EmbeddedFonts.GOTHIC_REGULAR, EmbeddedFonts.GOTHIC_BOLD},
    };

    private Object lock = new Object();
    private ArrayList<Entry> entries = new ArrayList<>();
    private Map<String, FontSet> sets = new TreeMap<>();
    private GlyphCache glyphCache = new GlyphCache();
    private int nextId = 64;

    public static class Entry {
        public String path = ""; // empty for memory fonts
        public ByteList data; // memory fonts
        public int faceIndex = 0;
        public ArrayList<String> names = new ArrayList<>(); // normalized family and full names
        public boolean bold = false;
        public boolean italic = false;
        public int id = 0;
        public TrueTypeFont font; // loaded on first use
    }

    public GlyphCache glyphCache() { return glyphCache; }
    private static int embeddedId(int role) { return 1 + role; }

    private static boolean endsWithIgnoreCase(String s, String suffix) {
        String suf = suffix;
        if (s.length() < suf.length()) return false;
        for (int i = 0; i < suf.length(); i++) {
            char a = s.charAt(s.length() - suf.length() + i);
            if (a >= 'A' && a <= 'Z') {
                a = (char) (a - 'A' + 'a' & 0xFF);
            }
            if (a != suf.charAt(i)) return false;
        }
        return true;
    }

    private static boolean contains(String s, String part) { return s.indexOf(part) != -1; }

    public FontManager() {
    }

    /**
     * [한글] 이름에 맞는 비슷한 내장 글꼴의 역할 번호. 나눔 글꼴을 그대로 쓸 이름이면 -1.
     * Embedded look-alike (EmbeddedFonts role) for a face the SDK cannot ship, or -1 when the Nanum fonts are closest.
     */
    public static int lookAlike(String faceName, boolean bold) {
        String n = normalize(faceName);
        for (Object[] l : LOOK_ALIKE_FACES) {
            if (contains(n, (String) l[0])) return (Integer) (bold ? l[2] : l[1]);
        }
        return -1;
    }

    /** True for faces with heavy strokes (headline, black ...) that look bold without the bold attribute. */
    public static boolean isHeavy(String faceName) {
        String n = normalize(faceName);
        for (String k : HEAVY_KEYWORDS) {
            if (contains(n, k)) return true;
        }
        return false;
    }

    /** Lower-case ASCII letters and drop spaces, for name comparison. */
    public static String normalize(String name) {
        StringBuilder out = new StringBuilder();
        for (int k = 0; k < name.length(); k++) {
            char c = name.charAt(k);
            if (c == ' ' || c == '\t' || c == 0x3000) continue;
            if (c >= 'A' && c <= 'Z') {
                c = (char) (c - 'A' + 'a');
            }
            out.append(c);
        }
        return out.toString();
    }

    /** CLASS_SERIF or CLASS_SANS for a face name. */
    public static int classify(String faceName) {
        String n = normalize(faceName);
        for (String k : SANS_KEYWORDS) {
            if (contains(n, k)) return CLASS_SANS;
        }
        return CLASS_SERIF;
    }

    private void addFace(Entry entry, ArrayList<String> familyNames, ArrayList<String> fullNames, boolean bold,
            boolean italic) {
        for (String n : familyNames) {
            entry.names.add(normalize(n));
        }
        for (String n : fullNames) {
            entry.names.add(normalize(n));
        }
        entry.bold = bold;
        entry.italic = italic;
        entry.id = nextId++;
        entries.add(entry);
        sets.clear();
    }

    /**
     * Indexes the .ttf/.ttc files in `dir` (not recursive). Returns the number of faces found.
     * Files that cannot be read are skipped.
     */
    public int addFontDirectory(String dir) {
        int added = 0;
        for (String path : FileUtil.listFiles(dir)) {
            if (!endsWithIgnoreCase(path, ".ttf") && !endsWithIgnoreCase(path, ".ttc")) continue;
            try {
                // Only names and style are read here; the font is loaded when first used.
                for (FontFaceInfo info : FontInfoReader.read(path)) {
                    Entry e = new Entry();
                    e.path = path;
                    e.faceIndex = info.faceIndex;
                    synchronized (lock) {
                        addFace(e, info.familyNames, info.fullNames, info.bold, info.italic);
                        added++;
                    }
                }
            } catch (RuntimeException e2) {
                // Unreadable file: skip.
            }
        }
        return added;
    }

    /** Adds every face of a font file held in memory. Returns the number of faces added. */
    public int addFontData(ByteList data) {
        if (data == null) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Font data is null");
        }
        int faces = TrueTypeFont.faceCount(data);
        if (faces == 0) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a TrueType font");
        }
        int added = 0;
        for (int i = 0; i < faces; i++) {
            TrueTypeFont parsed = TrueTypeFont.load(data, i);
            Entry e = new Entry();
            e.data = data;
            e.faceIndex = i;
            e.font = parsed;
            synchronized (lock) {
                addFace(e, parsed.familyNames(), parsed.fullNames(), parsed.isBold(), parsed.isItalic());
                added++;
            }
        }
        return added;
    }

    private TrueTypeFont loadEntry(Entry entry) {
        if (entry.font != null) return entry.font;
        try {
            ByteList data = entry.data;
            if (data == null) {
                data = FileUtil.readAll(entry.path);
            }
            entry.font = TrueTypeFont.load(data, entry.faceIndex);
        } catch (RuntimeException e) {
            entry.names.clear(); // never match it again
        }
        return entry.font;
    }

    private Entry findAdded(String normalized, boolean bold, boolean italic) {
        Entry best = null;
        int bestScore = -1;
        for (Entry e : entries) {
            boolean match = false;
            for (String n : e.names) {
                if (n.equals(normalized)) {
                    match = true;
                    break;
                }
            }
            if (!match) continue;
            int score = ((e.bold ? 1 : 0) == (bold ? 1 : 0) ? 2 : 0) + ((e.italic ? 1 : 0) == (italic ? 1 : 0) ? 1
                    : 0);
            if (score > bestScore) {
                bestScore = score;
                best = e;
            }
        }
        return best;
    }

    public FontSet resolve(String faceName, boolean bold, boolean italic) {
        String normalized = normalize(faceName);
        String key = normalized + (bold ? "|b" : "|") + (italic ? "i" : "");
        synchronized (lock) {
            boolean itFound = sets.containsKey(key);
            FontSet it = sets.get(key);
            if (itFound) return it;
            ArrayList<FontFace> faces = new ArrayList<>();
            Entry added = normalized.isEmpty() ? null : findAdded(normalized, bold, italic);
            if (added != null) {
                TrueTypeFont f = loadEntry(added);
                if (f != null) {
                    faces.add(new FontFace(f, added.id, bold && !f.isBold(), italic && !f.isItalic()));
                }
            }
            boolean sans = classify(faceName) == CLASS_SANS;
            // [한글] 모양이 비슷한 오픈소스 글꼴(lookAlike)이 있으면 글자와 숫자는 그 글꼴로, 나머지는 아래 글꼴로 그린다.
            // Letters and digits come from the look-alike, everything else from the fonts below.
            int alike = lookAlike(faceName, bold || isHeavy(faceName));
            if (alike >= 0) {
                TrueTypeFont f = EmbeddedFonts.get(alike);
                if (f != null) faces.add(new FontFace(f, embeddedId(alike), bold && !f.isBold(), italic && !f.isItalic()));
            }
            // A heavy face (HY헤드라인M ...) uses the embedded bold font without faking more weight.
            boolean heavy = !bold && isHeavy(faceName);
            if (heavy) {
                bold = true;
            }
            int[] order = new int[4];
            if (sans) {
                order[0] = bold ? EmbeddedFonts.SANS_BOLD : EmbeddedFonts.SANS_REGULAR;
                order[1] = bold ? EmbeddedFonts.SANS_REGULAR : EmbeddedFonts.SANS_BOLD;
                order[2] = bold ? EmbeddedFonts.SERIF_BOLD : EmbeddedFonts.SERIF_REGULAR;
            } else {
                order[0] = bold ? EmbeddedFonts.SERIF_BOLD : EmbeddedFonts.SERIF_REGULAR;
                order[1] = bold ? EmbeddedFonts.SERIF_REGULAR : EmbeddedFonts.SERIF_BOLD;
                order[2] = bold ? EmbeddedFonts.SANS_BOLD : EmbeddedFonts.SANS_REGULAR;
            }
            order[3] = EmbeddedFonts.FALLBACK;
            for (int role : order) {
                TrueTypeFont f = EmbeddedFonts.get(role);
                if (f == null) continue;
                faces.add(new FontFace(f, embeddedId(role), bold && !heavy && !f.isBold(), italic && !f.isItalic()));
            }
            // Last resort: any added font, so text is never invisible when the library
            // was built without embedded fonts.
            if (faces.isEmpty()) {
                for (Entry e : entries) {
                    TrueTypeFont f = loadEntry(e);
                    if (f != null) {
                        faces.add(new FontFace(f, e.id, bold && !f.isBold(), italic && !f.isItalic()));
                        break;
                    }
                }
            }
            if (faces.isEmpty()) {
                throw new HwpException(ErrorCode.UNSUPPORTED,
                        "No fonts available: built without embedded fonts and no font folder set");
            }
            FontSet set = new FontSet(faces);
            sets.put(key, set);
            return set;
        }
    }
}
