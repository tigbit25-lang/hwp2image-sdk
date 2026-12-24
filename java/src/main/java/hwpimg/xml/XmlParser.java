// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.xml;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;

import java.util.ArrayList;
import java.util.HashMap;

/**
 * 검증하지 않는 작은 XML 해석기. HWPX와 OPF에 필요한 요소, 속성, 글, CDATA, 주석, 처리 명령, 미리 정한
 * 엔티티와 숫자 엔티티를 읽습니다. 외부 엔티티와 DTD를 아예 다루지 않으므로 XXE 공격과 관계없고, 손상된
 * XML에서도 앞부분을 살릴 수 있어 자바의 표준 해석기 대신 씁니다.
 */
public final class XmlParser {
    private static final int MAX_DEPTH = 512;

    private final ByteList source;
    private final byte[] in;
    private final int size;
    private final boolean lenient;
    private int pos = 0;
    private boolean damaged = false;
    private XmlElement root = null;
    // 같은 이름이 되풀이되므로 문자열을 함께 씁니다.
    private final HashMap<String, String> names = new HashMap<>();

    private XmlParser(ByteList in, boolean lenient) {
        this.source = in;
        this.in = in.a;
        this.size = in.size();
        this.lenient = lenient;
    }

    /** UTF-8 문서를 읽어 뿌리 요소를 돌려줍니다. 잘못된 문서면 HwpException을 던집니다. */
    public static XmlElement parse(ByteList utf8) { return new XmlParser(utf8, false).run(); }

    /**
     * 손상된 XML을 읽습니다. 짝이 맞지 않는 끝 태그는 건너뛰고, 처음 오류가 난 곳에서 멈춰 그 앞까지 읽은
     * 요소를 돌려줍니다. 뿌리 요소도 읽지 못했을 때만 예외를 던집니다.
     */
    public static XmlElement parseSalvage(ByteList utf8, boolean[] damaged) {
        XmlParser p = new XmlParser(utf8, true);
        XmlElement r = p.run();
        damaged[0] = p.damaged;
        return r;
    }

    private XmlElement run() {
        // UTF-8 BOM은 건너뜁니다.
        if (size >= 3 && in[0] == (byte) 0xEF && in[1] == (byte) 0xBB && in[2] == (byte) 0xBF) pos = 3;
        if (!lenient) {
            walk();
            return root;
        }
        try {
            walk();
        } catch (HwpException e) {
            if (root == null) throw e;
            damaged = true;
        }
        return root;
    }

    private void walk() {
        ArrayList<XmlElement> stack = new ArrayList<>();
        while (pos < size) {
            if (in[pos] != '<') {
                String text = readUntil('<');
                if (!stack.isEmpty()) addText(stack.get(stack.size() - 1), decode(text));
                continue;
            }
            if (startsWith("<!--")) {
                skipPast("-->");
            } else if (startsWith("<![CDATA[")) {
                pos += 9;
                int start = pos;
                skipPast("]]>");
                if (!stack.isEmpty()) addText(stack.get(stack.size() - 1), utf8(start, pos - 3));
            } else if (startsWith("<?")) {
                skipPast("?>");
            } else if (startsWith("<!")) {
                skipPast(">"); // DOCTYPE(안쪽 선언은 지원하지 않음)
            } else if (startsWith("</")) {
                endTag(stack);
            } else {
                startTag(stack);
            }
        }
        if (root == null) throw fail("Empty XML document");
        if (!stack.isEmpty()) throw fail("Unclosed element <" + stack.get(stack.size() - 1).name + ">");
    }

    private void endTag(ArrayList<XmlElement> stack) {
        pos += 2;
        String name = readName();
        skipSpaces();
        expect('>');
        int top = stack.size() - 1;
        if (top >= 0 && stack.get(top).name.equals(name)) {
            stack.remove(top);
            return;
        }
        if (!lenient) throw fail("Mismatched end tag </" + name + ">");
        // 짝이 맞는 요소까지 닫고, 없으면 이 끝 태그를 무시합니다.
        damaged = true;
        int k = stack.size();
        while (k > 0 && !stack.get(k - 1).name.equals(name)) k--;
        if (k > 0) stack.subList(k - 1, stack.size()).clear();
    }

    private void startTag(ArrayList<XmlElement> stack) {
        pos++;
        XmlElement el = new XmlElement(readName(), "");
        boolean selfClosing = false;
        while (true) {
            skipSpaces();
            if (pos >= size) throw fail("Unterminated start tag");
            if (in[pos] == '/') {
                pos++;
                expect('>');
                selfClosing = true;
                break;
            }
            if (in[pos] == '>') {
                pos++;
                break;
            }
            String name = readName();
            skipSpaces();
            expect('=');
            skipSpaces();
            if (pos >= size) throw fail("Unterminated attribute");
            char q = (char) (in[pos] & 0xFF);
            if (q != '"' && q != '\'') throw fail("Attribute value must be quoted");
            pos++;
            String v = readUntil(q);
            expect(q);
            el.addAttribute(name, decode(v));
        }
        if (stack.isEmpty()) {
            if (root != null) throw fail("Multiple root elements");
            root = el;
        } else {
            stack.get(stack.size() - 1).children.add(el);
        }
        if (!selfClosing) {
            if (stack.size() > MAX_DEPTH) throw fail("XML nesting too deep");
            stack.add(el);
        }
    }

    private static HwpException fail(String msg) { return new HwpException(ErrorCode.CORRUPT_FILE, "XML: " + msg); }

    private boolean startsWith(String s) {
        if (pos + s.length() > size) return false;
        for (int i = 0; i < s.length(); i++) {
            if (in[pos + i] != s.charAt(i)) return false;
        }
        return true;
    }

    private void skipPast(String s) {
        while (pos < size) {
            if (startsWith(s)) {
                pos += s.length();
                return;
            }
            pos++;
        }
        throw fail("Missing " + s);
    }

    private static boolean isSpace(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

    private void skipSpaces() {
        while (pos < size && isSpace(in[pos])) pos++;
    }

    private void expect(char c) {
        if (pos >= size || in[pos] != c) throw fail("Expected '" + c + "'");
        pos++;
    }

    private String utf8(int from, int to) {
        return source.utf8(from, to);
    }

    private String readName() {
        int start = pos;
        while (pos < size) {
            int c = in[pos];
            if (isSpace(c) || c == '/' || c == '>' || c == '=') break;
            pos++;
        }
        if (pos == start) throw fail("Empty name");
        String s = utf8(start, pos);
        String known = names.putIfAbsent(s, s);
        return known == null ? s : known;
    }

    private String readUntil(char c) {
        int start = pos;
        while (pos < size && in[pos] != c) pos++;
        return utf8(start, pos);
    }

    /** 엔티티를 글자로 바꿉니다. 모르는 엔티티는 그대로 둡니다. */
    private static String decode(String s) {
        if (s.indexOf('&') < 0) return s;
        StringBuilder out = new StringBuilder(s.length());
        int i = 0;
        while (i < s.length()) {
            char c = s.charAt(i);
            int semi = c == '&' ? s.indexOf(';', i) : -1;
            if (semi < 0 || semi - i > 10) {
                out.append(c);
                i++;
                continue;
            }
            String ent = s.substring(i + 1, semi);
            switch (ent) {
                case "lt":
                    out.append('<');
                    break;
                case "gt":
                    out.append('>');
                    break;
                case "amp":
                    out.append('&');
                    break;
                case "quot":
                    out.append('"');
                    break;
                case "apos":
                    out.append('\'');
                    break;
                default:
                    if (ent.startsWith("#")) out.appendCodePoint(numeric(ent));
                    else out.append(s, i, semi + 1);
                    break;
            }
            i = semi + 1;
        }
        return out.toString();
    }

    /** "#65", "#x41"의 글자 번호. 잘못된 번호는 U+FFFD입니다. */
    private static int numeric(String ent) {
        boolean hex = ent.length() > 1 && (ent.charAt(1) == 'x' || ent.charAt(1) == 'X');
        int radix = hex ? 16 : 10;
        long v = 0;
        for (int i = hex ? 2 : 1; i < ent.length(); i++) {
            int d = ent.charAt(i) < 128 ? Character.digit(ent.charAt(i), radix) : -1;
            if (d < 0) break;
            v = v * radix + d;
        }
        return v <= 0 || v > 0x10FFFF ? 0xFFFD : (int) v;
    }

    private static void addText(XmlElement parent, String text) {
        if (!text.isEmpty()) parent.children.add(new XmlElement("", text));
    }
}
