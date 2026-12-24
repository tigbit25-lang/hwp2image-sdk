// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.xml;

import java.util.ArrayList;

/**
 * XML 요소. 이름은 접두사를 그대로 두고("hp:p"), {@link #localName()}은 접두사를 뗀 이름을 돌려주므로
 * 이름공간 접두사와 상관없이 찾을 수 있습니다. 글은 이름이 빈 요소로 들어 있습니다.
 */
public final class XmlElement {
    /** 접두사가 붙은 이름. 예: "hp:run" */
    public final String name;
    /** 글 요소의 내용. */
    public final String text;
    /** 문서 순서대로의 자식. */
    public final ArrayList<XmlElement> children = new ArrayList<>();
    private final String local;
    // 속성: 접두사를 뗀 이름과 값
    private final ArrayList<String> attrNames = new ArrayList<>(4);
    private final ArrayList<String> attrValues = new ArrayList<>(4);

    XmlElement(String name, String text) {
        this.name = name;
        this.text = text;
        this.local = localOf(name);
    }

    static String localOf(String q) { return q.substring(q.indexOf(':') + 1); }

    void addAttribute(String qualified, String value) {
        attrNames.add(localOf(qualified));
        attrValues.add(value);
    }

    public boolean isText() { return name.isEmpty(); }
    public String localName() { return local; }
    public boolean is(String localName) { return local.equals(localName); }

    /** 속성 값, 없으면 빈 문자열. */
    public String attr(String localName) { return attr(localName, ""); }

    /** 속성 값, 없으면 {@code fallback}. */
    public String attr(String localName, String fallback) {
        int i = attrNames.indexOf(localName);
        return i < 0 ? fallback : attrValues.get(i);
    }

    /** 정수 속성. 4294967295처럼 부호 없이 적힌 값은 int로 접습니다. */
    public int attrInt(String localName, int fallback) { return (int) attrLong(localName, fallback); }

    public long attrLong(String localName, long fallback) {
        String v = attr(localName, "");
        int i = 0;
        int n = v.length();
        while (i < n && (v.charAt(i) == ' ' || (v.charAt(i) >= 9 && v.charAt(i) <= 13))) i++;
        boolean negative = i < n && v.charAt(i) == '-';
        if (i < n && (v.charAt(i) == '-' || v.charAt(i) == '+')) i++;
        int start = i;
        long r = 0;
        while (i < n && v.charAt(i) >= '0' && v.charAt(i) <= '9') {
            int d = v.charAt(i++) - '0';
            // 넘치면 C의 strtoll처럼 가장 큰 값(작은 값)에 멈춥니다.
            if (r > (Long.MAX_VALUE - d) / 10) return negative ? Long.MIN_VALUE : Long.MAX_VALUE;
            r = r * 10 + d;
        }
        if (i == start) return fallback;
        return negative ? -r : r;
    }

    /** 이름이 같은 첫 자식, 없으면 null. */
    public XmlElement child(String localName) {
        for (XmlElement c : children) {
            if (!c.isText() && c.is(localName)) return c;
        }
        return null;
    }

    /** 이름이 같은 모든 자식. */
    public ArrayList<XmlElement> childrenNamed(String localName) {
        ArrayList<XmlElement> out = new ArrayList<>();
        for (XmlElement c : children) {
            if (!c.isText() && c.is(localName)) out.add(c);
        }
        return out;
    }

    /** 이름이 같은 첫 자손(깊이 우선), 없으면 null. */
    public XmlElement find(String localName) {
        for (XmlElement c : children) {
            if (c.isText()) continue;
            if (c.is(localName)) return c;
            XmlElement d = c.find(localName);
            if (d != null) return d;
        }
        return null;
    }

    /** 모든 자손의 글을 이은 것. */
    public String allText() {
        StringBuilder out = new StringBuilder();
        appendText(out);
        return out.toString();
    }

    private void appendText(StringBuilder out) {
        for (XmlElement c : children) {
            if (c.isText()) out.append(c.text);
            else c.appendText(out);
        }
    }
}
