// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

import java.nio.charset.StandardCharsets;
import java.util.Arrays;

/**
 * 바이트 목록. 값은 항상 0~255로 읽고 씁니다(Java의 byte는 부호가 있음).
 *
 * <p>박싱(예: {@code ArrayList<Integer>})을 피하려고 만든 단순한 목록입니다. 범위를 벗어난 읽기는
 * {@link IndexOutOfBoundsException}이 되고, 엔진 바깥 경계에서 HwpException으로 바뀝니다.
 */
public final class ByteList {
    /** 값이 들어 있는 배열. 앞에서부터 {@link #size()}개만 유효합니다. */
    public byte[] a;
    private int n;

    public ByteList() { a = EMPTY; }

    /** 0으로 채운 {@code size}개짜리 목록. */
    public ByteList(int size) {
        a = new byte[checkSize(size)];
        n = size;
    }

    /** {@code value}로 채운 {@code size}개짜리 목록. */
    public ByteList(int size, int value) {
        this(size);
        if (value != 0) Arrays.fill(a, (byte) value);
    }

    private static final byte[] EMPTY = {};

    private static int checkSize(int size) {
        if (size < 0) throw new IndexOutOfBoundsException("size " + size);
        return size;
    }

    /** 나열한 값으로 만든 목록. */
    public static ByteList values(int... v) {
        ByteList r = new ByteList();
        r.assignValues(v);
        return r;
    }

    public int size() { return n; }
    public boolean isEmpty() { return n == 0; }
    public int get(int i) { return a[i] & 0xFF; }
    public void set(int i, int v) { a[i] = (byte) v; }
    /** 마지막 값. */
    public int back() { return a[n - 1] & 0xFF; }
    public void clear() { n = 0; }
    public void removeLast() { n--; }

    private void grow(int need) {
        if (need < 0) throw new IndexOutOfBoundsException("size " + need);
        if (need > a.length) a = Arrays.copyOf(a, (int) Math.max(need, Math.min(Integer.MAX_VALUE - 16, a.length * 3L / 2 + 8)));
    }

    public void add(int v) {
        if (n == a.length) grow(n + 1);
        a[n++] = (byte) v;
    }

    /** {@code count}개의 {@code v}를 뒤에 붙입니다. */
    public void addFill(int count, int v) {
        grow(n + count);
        Arrays.fill(a, n, n + count, (byte) v);
        n += count;
    }

    public void addAll(ByteList o) { addRange(o, 0, o.n); }

    /** {@code o[from, to)}를 뒤에 붙입니다. */
    public void addRange(ByteList o, int from, int to) {
        checkRange(o, from, to);
        int c = to - from;
        grow(n + c);
        System.arraycopy(o.a, from, a, n, c);
        n += c;
    }

    private static void checkRange(ByteList o, int from, int to) {
        if (from < 0 || to < from || to > o.n) throw new IndexOutOfBoundsException(from + ".." + to + " of " + o.n);
    }

    /** 길이를 바꿉니다. 늘어난 자리는 0입니다. */
    public void resize(int size) { resize(size, 0); }

    public void resize(int size, int v) {
        if (size > n) addFill(size - n, v);
        else n = checkSize(size);
    }

    /** {@code size}개의 {@code v}로 바꿉니다. */
    public void assign(int size, int v) {
        n = 0;
        addFill(checkSize(size), v);
    }

    /** {@code o[from, to)}의 값으로 바꿉니다. */
    public void assign(ByteList o, int from, int to) {
        checkRange(o, from, to);
        a = Arrays.copyOfRange(o.a, from, to);
        n = to - from;
    }

    public void assignFrom(ByteList o) { assign(o, 0, o.n); }

    public void assignValues(int... v) {
        n = 0;
        for (int x : v) add(x);
    }

    /** {@code [from, to)}를 복사한 새 목록. */
    public ByteList sub(int from, int to) {
        ByteList r = new ByteList();
        r.assign(this, from, to);
        return r;
    }

    public ByteList copy() { return sub(0, n); }
    public void fill(int v) { Arrays.fill(a, 0, n, (byte) v); }

    /** 두 목록의 내용을 맞바꿉니다. */
    public void swap(ByteList o) {
        byte[] t = a;
        int m = n;
        a = o.a;
        n = o.n;
        o.a = t;
        o.n = m;
    }

    public boolean contains(int v) {
        for (int i = 0; i < n; i++) {
            if (get(i) == v) return true;
        }
        return false;
    }

    /** 배열을 그대로 감쌉니다(복사하지 않음). */
    public static ByteList wrap(byte[] data) {
        ByteList r = new ByteList();
        r.a = data;
        r.n = data.length;
        return r;
    }

    /** 내용만 담은 배열. 남는 자리가 없으면 안쪽 배열을 그대로 돌려줍니다. */
    public byte[] toArray() { return n == a.length ? a : Arrays.copyOf(a, n); }

    public static ByteList utf8Bytes(String s) { return wrap(s.getBytes(StandardCharsets.UTF_8)); }

    /** {@code [from, to)}를 UTF-8 글자로 읽습니다. */
    public String utf8(int from, int to) {
        checkRange(this, from, to);
        String s = new String(a, from, to - from, StandardCharsets.UTF_8);
        // 바꿈 문자가 나왔으면 깨진 바이트가 있다는 뜻입니다. 이때는 C++ 판과 같은 규칙으로 다시 읽습니다.
        return s.indexOf('\uFFFD') < 0 ? s : damagedUtf8(from, to);
    }

    private String damagedUtf8(int from, int to) {
        StringBuilder out = new StringBuilder(to - from);
        int i = from;
        while (i < to) {
            int b = a[i++] & 0xFF;
            int c;
            int extra;
            if (b < 0x80) {
                c = b;
                extra = 0;
            } else if ((b & 0xE0) == 0xC0) {
                c = b & 0x1F;
                extra = 1;
            } else if ((b & 0xF0) == 0xE0) {
                c = b & 0x0F;
                extra = 2;
            } else if ((b & 0xF8) == 0xF0) {
                c = b & 0x07;
                extra = 3;
            } else {
                c = 0xFFFD;
                extra = 0;
            }
            for (int k = 0; k < extra; k++) {
                if (i >= to || (a[i] & 0xC0) != 0x80) {
                    c = 0xFFFD;
                    break;
                }
                c = (c << 6) | (a[i++] & 0x3F);
            }
            if (c >= 0x10000) {
                c -= 0x10000;
                out.append((char) (0xD800 + (c >> 10))).append((char) (0xDC00 + (c & 0x3FF)));
            } else {
                out.append((char) c);
            }
        }
        return out.toString();
    }

    /** 글자마다 한 바이트(ISO-8859-1)로 뒤에 붙입니다. PDF 문법처럼 ASCII인 글에 씁니다. */
    public void addLatin1(String s) {
        int m = s.length();
        grow(n + m);
        for (int i = 0; i < m; i++) a[n + i] = (byte) s.charAt(i);
        n += m;
    }

    /** 앞부분이 {@code text}의 글자들과 같은지. */
    public boolean startsWith(String text) {
        if (n < text.length()) return false;
        for (int i = 0; i < text.length(); i++) {
            if ((a[i] & 0xFF) != text.charAt(i)) return false;
        }
        return true;
    }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof ByteList)) return false;
        ByteList b = (ByteList) o;
        if (b.n != n) return false;
        for (int i = 0; i < n; i++) {
            if (a[i] != b.a[i]) return false;
        }
        return true;
    }

    @Override
    public int hashCode() {
        int h = 1;
        for (int i = 0; i < n; i++) h = 31 * h + (int) a[i];
        return h;
    }
}
