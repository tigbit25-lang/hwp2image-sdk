// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.function.Function;
import java.util.function.Supplier;

/** 객체 목록과 배열 도우미. */
public final class Lists {
    private Lists() {}

    /** 마지막 요소. */
    public static <T> T back(List<T> v) { return v.get(v.size() - 1); }

    /** 요소마다 {@code f}를 적용한 새 목록(깊은 복사용). */
    public static <T> ArrayList<T> copy(List<T> v, Function<T, T> f) {
        ArrayList<T> r = new ArrayList<>(v.size());
        for (T e : v) r.add(f.apply(e));
        return r;
    }

    public static <T> T[] copy(T[] v, Function<T, T> f) {
        T[] r = v.clone();
        for (int i = 0; i < r.length; i++) r[i] = r[i] == null ? null : f.apply(r[i]);
        return r;
    }

    /** 배열의 자리마다 새 객체를 넣습니다. */
    public static <T> T[] fill(T[] v, Supplier<T> s) {
        for (int i = 0; i < v.length; i++) v[i] = s.get();
        return v;
    }

    /** 빈 목록 {@code n}개의 배열. */
    @SuppressWarnings("unchecked")
    public static <T> ArrayList<T>[] arrayOfLists(int n) {
        ArrayList<T>[] r = new ArrayList[n];
        for (int i = 0; i < n; i++) r[i] = new ArrayList<>();
        return r;
    }

    /** 오름차순 목록에 {@code x}와 같은 값이 있는지. */
    public static boolean binarySearch(DoubleList v, double x) {
        int first = 0;
        int count = v.size();
        while (count > 0) {
            int half = count / 2;
            if (v.get(first + half) < x) {
                first += half + 1;
                count -= half + 1;
            } else {
                count = half;
            }
        }
        return first < v.size() && !(x < v.get(first));
    }

    /** {@code d}에서 {@code what}(한 글자가 한 바이트)이 처음 나오는 위치. 없으면 -1. */
    public static int indexOf(ByteList d, String what, int from) {
        for (int i = from; i + what.length() <= d.size(); i++) {
            int k = 0;
            while (k < what.length() && d.get(i + k) == what.charAt(k)) k++;
            if (k == what.length()) return i;
        }
        return -1;
    }

    /** 아직 비어 있는(null) 목록 자리 {@code n}개의 배열. */
    @SuppressWarnings("unchecked")
    public static <T> ArrayList<T>[] nullLists(int n) { return new ArrayList[n]; }

    public static <T> ArrayList<T> filled(int n, Supplier<? extends T> s) {
        if (n < 0) throw new IndexOutOfBoundsException("size " + n);
        ArrayList<T> r = new ArrayList<>(n);
        for (int i = 0; i < n; i++) r.add(s.get());
        return r;
    }

    /** 길이를 바꿉니다. 늘어난 자리에는 {@code s}가 만든 객체가 들어갑니다. */
    public static <T> void resize(ArrayList<T> v, int n, Supplier<? extends T> s) {
        if (n < 0) throw new IndexOutOfBoundsException("size " + n);
        if (n < v.size()) v.subList(n, v.size()).clear();
        while (v.size() < n) v.add(s.get());
    }

    public static <T> void assign(ArrayList<T> v, int n, Supplier<? extends T> s) {
        v.clear();
        resize(v, n, s);
    }

    public static <T> void assignFrom(ArrayList<T> v, ArrayList<T> o) {
        if (v == o) return;
        v.clear();
        v.addAll(o);
    }

    /** 두 목록의 내용을 맞바꿉니다. */
    public static <T> void swap(ArrayList<T> a, ArrayList<T> b) {
        ArrayList<T> t = new ArrayList<>(a);
        a.clear();
        a.addAll(b);
        b.clear();
        b.addAll(t);
    }

    /** 순서가 같은 요소의 자리를 지키는 정렬. */
    public static <T> void sort(List<T> v, Less<T> less) {
        v.sort((a, b) -> less.less(a, b) ? -1 : (less.less(b, a) ? 1 : 0));
    }

    public static <T extends Comparable<T>> void sort(List<T> v) { Collections.sort(v); }

    /** {@code in}을 거꾸로 {@code out} 뒤에 붙입니다. */
    public static <T> void appendReversed(List<T> out, List<T> in) {
        for (int i = in.size() - 1; i >= 0; i--) out.add(in.get(i));
    }

    /** {@code c} 형이면 그 형으로, 아니면 null. */
    public static <T> T as(Object o, Class<T> c) { return c.isInstance(o) ? c.cast(o) : null; }

    /** 정렬된 목록에서 {@code x}보다 큰 첫 자리. */
    public static int upperBound(DoubleList v, double x) {
        int i = 0;
        while (i < v.size() && v.get(i) <= x) i++;
        return i;
    }

    /** 바로 그 객체({@code ==})가 있는 자리, 없으면 -1. */
    public static <T> int identityIndex(List<T> v, T x) {
        for (int i = 0; i < v.size(); i++) {
            if (v.get(i) == x) return i;
        }
        return -1;
    }

    /** {@code index} 자리에 넣습니다. 짧으면 늘리고, 터무니없는 번호는 무시합니다. */
    public static <T> void putAt(ArrayList<T> v, int index, T item, Supplier<T> s) {
        if (index < 0 || index > 100000) return;
        if (v.size() <= index) resize(v, index + 1, s);
        v.set(index, item);
    }
}
