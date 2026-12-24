// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

import java.util.Arrays;

/**
 * double 목록.
 *
 * <p>박싱(예: {@code ArrayList<Integer>})을 피하려고 만든 단순한 목록입니다. 범위를 벗어난 읽기는
 * {@link IndexOutOfBoundsException}이 되고, 엔진 바깥 경계에서 HwpException으로 바뀝니다.
 */
public final class DoubleList {
    /** 값이 들어 있는 배열. 앞에서부터 {@link #size()}개만 유효합니다. */
    public double[] a;
    private int n;

    public DoubleList() { a = EMPTY; }

    /** 0으로 채운 {@code size}개짜리 목록. */
    public DoubleList(int size) {
        a = new double[checkSize(size)];
        n = size;
    }

    /** {@code value}로 채운 {@code size}개짜리 목록. */
    public DoubleList(int size, double value) {
        this(size);
        if (value != 0) Arrays.fill(a, value);
    }

    private static final double[] EMPTY = {};

    private static int checkSize(int size) {
        if (size < 0) throw new IndexOutOfBoundsException("size " + size);
        return size;
    }

    /** 나열한 값으로 만든 목록. */
    public static DoubleList values(double... v) {
        DoubleList r = new DoubleList();
        r.assignValues(v);
        return r;
    }

    public int size() { return n; }
    public boolean isEmpty() { return n == 0; }
    public double get(int i) { return a[i]; }
    public void set(int i, double v) { a[i] = v; }
    /** 마지막 값. */
    public double back() { return a[n - 1]; }
    public void clear() { n = 0; }
    public void removeLast() { n--; }

    private void grow(int need) {
        if (need < 0) throw new IndexOutOfBoundsException("size " + need);
        if (need > a.length) a = Arrays.copyOf(a, (int) Math.max(need, Math.min(Integer.MAX_VALUE - 16, a.length * 3L / 2 + 8)));
    }

    public void add(double v) {
        if (n == a.length) grow(n + 1);
        a[n++] = v;
    }

    /** {@code count}개의 {@code v}를 뒤에 붙입니다. */
    public void addFill(int count, double v) {
        grow(n + count);
        Arrays.fill(a, n, n + count, v);
        n += count;
    }

    public void addAll(DoubleList o) { addRange(o, 0, o.n); }

    /** {@code o[from, to)}를 뒤에 붙입니다. */
    public void addRange(DoubleList o, int from, int to) {
        checkRange(o, from, to);
        int c = to - from;
        grow(n + c);
        System.arraycopy(o.a, from, a, n, c);
        n += c;
    }

    private static void checkRange(DoubleList o, int from, int to) {
        if (from < 0 || to < from || to > o.n) throw new IndexOutOfBoundsException(from + ".." + to + " of " + o.n);
    }

    /** 길이를 바꿉니다. 늘어난 자리는 0입니다. */
    public void resize(int size) { resize(size, 0); }

    public void resize(int size, double v) {
        if (size > n) addFill(size - n, v);
        else n = checkSize(size);
    }

    /** {@code size}개의 {@code v}로 바꿉니다. */
    public void assign(int size, double v) {
        n = 0;
        addFill(checkSize(size), v);
    }

    /** {@code o[from, to)}의 값으로 바꿉니다. */
    public void assign(DoubleList o, int from, int to) {
        checkRange(o, from, to);
        a = Arrays.copyOfRange(o.a, from, to);
        n = to - from;
    }

    public void assignFrom(DoubleList o) { assign(o, 0, o.n); }

    public void assignValues(double... v) {
        n = 0;
        for (double x : v) add(x);
    }

    /** {@code [from, to)}를 복사한 새 목록. */
    public DoubleList sub(int from, int to) {
        DoubleList r = new DoubleList();
        r.assign(this, from, to);
        return r;
    }

    public DoubleList copy() { return sub(0, n); }
    public void fill(double v) { Arrays.fill(a, 0, n, v); }

    /** 두 목록의 내용을 맞바꿉니다. */
    public void swap(DoubleList o) {
        double[] t = a;
        int m = n;
        a = o.a;
        n = o.n;
        o.a = t;
        o.n = m;
    }

    public boolean contains(double v) {
        for (int i = 0; i < n; i++) {
            if (get(i) == v) return true;
        }
        return false;
    }

    public void sort() { Arrays.sort(a, 0, n); }

    /** 정렬된 목록에서 이웃한 같은 값을 하나로 줄입니다. */
    public void unique() {
        int m = 0;
        for (int i = 0; i < n; i++) {
            if (m == 0 || a[m - 1] != a[i]) a[m++] = a[i];
        }
        n = m;
    }

    /** 정렬된 목록에서 {@code v}보다 작지 않은 첫 자리. */
    public int lowerBound(double v) {
        int lo = 0;
        int hi = n;
        while (lo < hi) {
            int mid = (lo + hi) >>> 1;
            if (a[mid] < v) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    public static DoubleList from(IntList o) {
        DoubleList r = new DoubleList(o.size());
        for (int i = 0; i < o.size(); i++) r.a[i] = o.get(i);
        return r;
    }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof DoubleList)) return false;
        DoubleList b = (DoubleList) o;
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
