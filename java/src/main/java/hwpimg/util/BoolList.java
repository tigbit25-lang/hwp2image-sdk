// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

import java.util.Arrays;

/** boolean 목록. */
public final class BoolList {
    public boolean[] a;
    private int n;

    public BoolList() { a = new boolean[0]; }

    public BoolList(int size) {
        a = new boolean[size];
        n = size;
    }

    public BoolList(int size, boolean value) {
        this(size);
        if (value) Arrays.fill(a, true);
    }

    public int size() { return n; }
    public boolean isEmpty() { return n == 0; }
    public boolean get(int i) { return a[i]; }
    public void set(int i, boolean v) { a[i] = v; }
    public boolean back() { return a[n - 1]; }
    public void clear() { n = 0; }

    public void add(boolean v) {
        if (n == a.length) a = Arrays.copyOf(a, n * 3 / 2 + 8);
        a[n++] = v;
    }

    /** {@code size}개의 {@code v}로 바꿉니다. */
    public void assign(int size, boolean v) {
        a = new boolean[size];
        n = size;
        if (v) Arrays.fill(a, true);
    }

    public BoolList copy() {
        BoolList r = new BoolList();
        r.a = Arrays.copyOf(a, n);
        r.n = n;
        return r;
    }
}
