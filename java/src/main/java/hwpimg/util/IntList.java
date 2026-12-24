// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

import java.util.Arrays;
import java.util.Collection;

/**
 * int 목록.
 *
 * <p>박싱(예: {@code ArrayList<Integer>})을 피하려고 만든 단순한 목록입니다. 범위를 벗어난 읽기는
 * {@link IndexOutOfBoundsException}이 되고, 엔진 바깥 경계에서 HwpException으로 바뀝니다.
 */
public final class IntList {
    /** 값이 들어 있는 배열. 앞에서부터 {@link #size()}개만 유효합니다. */
    public int[] a;
    private int n;

    public IntList() { a = EMPTY; }

    /** 0으로 채운 {@code size}개짜리 목록. */
    public IntList(int size) {
        a = new int[checkSize(size)];
        n = size;
    }

    /** {@code value}로 채운 {@code size}개짜리 목록. */
    public IntList(int size, int value) {
        this(size);
        if (value != 0) Arrays.fill(a, value);
    }

    private static final int[] EMPTY = {};

    private static int checkSize(int size) {
        if (size < 0) throw new IndexOutOfBoundsException("size " + size);
        return size;
    }

    /** 나열한 값으로 만든 목록. */
    public static IntList values(int... v) {
        IntList r = new IntList();
        r.assignValues(v);
        return r;
    }

    public int size() { return n; }
    public boolean isEmpty() { return n == 0; }
    public int get(int i) { return a[i]; }
    public void set(int i, int v) { a[i] = v; }
    /** 마지막 값. */
    public int back() { return a[n - 1]; }
    public void clear() { n = 0; }
    public void removeLast() { n--; }

    private void grow(int need) {
        if (need < 0) throw new IndexOutOfBoundsException("size " + need);
        if (need > a.length) a = Arrays.copyOf(a, (int) Math.max(need, Math.min(Integer.MAX_VALUE - 16, a.length * 3L / 2 + 8)));
    }

    public void add(int v) {
        if (n == a.length) grow(n + 1);
        a[n++] = v;
    }

    /** {@code count}개의 {@code v}를 뒤에 붙입니다. */
    public void addFill(int count, int v) {
        grow(n + count);
        Arrays.fill(a, n, n + count, v);
        n += count;
    }

    public void addAll(IntList o) { addRange(o, 0, o.n); }

    /** {@code o[from, to)}를 뒤에 붙입니다. */
    public void addRange(IntList o, int from, int to) {
        checkRange(o, from, to);
        int c = to - from;
        grow(n + c);
        System.arraycopy(o.a, from, a, n, c);
        n += c;
    }

    private static void checkRange(IntList o, int from, int to) {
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
    public void assign(IntList o, int from, int to) {
        checkRange(o, from, to);
        a = Arrays.copyOfRange(o.a, from, to);
        n = to - from;
    }

    public void assignFrom(IntList o) { assign(o, 0, o.n); }

    public void assignValues(int... v) {
        n = 0;
        for (int x : v) add(x);
    }

    /** {@code [from, to)}를 복사한 새 목록. */
    public IntList sub(int from, int to) {
        IntList r = new IntList();
        r.assign(this, from, to);
        return r;
    }

    public IntList copy() { return sub(0, n); }
    public void fill(int v) { Arrays.fill(a, 0, n, v); }

    /** 두 목록의 내용을 맞바꿉니다. */
    public void swap(IntList o) {
        int[] t = a;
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
    public int lowerBound(int v) {
        int lo = 0;
        int hi = n;
        while (lo < hi) {
            int mid = (lo + hi) >>> 1;
            if (a[mid] < v) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    /** 정수 두 개의 앞뒤를 정하는 비교. */
    public interface IntLess {
        boolean less(int x, int y);
    }

    /** 정수 조건. */
    public interface IntTest {
        boolean test(int v);
    }

    /** 순서가 같은 값의 자리를 지키는 정렬. */
    public void sort(IntLess less) {
        Integer[] t = new Integer[n];
        for (int i = 0; i < n; i++) t[i] = a[i];
        Arrays.sort(t, (x, y) -> less.less(x, y) ? -1 : (less.less(y, x) ? 1 : 0));
        for (int i = 0; i < n; i++) a[i] = t[i];
    }

    public boolean any(IntTest test) {
        for (int i = 0; i < n; i++) {
            if (test.test(a[i])) return true;
        }
        return false;
    }

    public static IntList of(Collection<Integer> c) {
        IntList r = new IntList();
        for (int v : c) r.add(v);
        return r;
    }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof IntList)) return false;
        IntList b = (IntList) o;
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
