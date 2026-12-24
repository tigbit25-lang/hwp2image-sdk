// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

/** {@code a}가 {@code b}보다 앞에 오는지 정하는 비교. */
public interface Less<T> {
    boolean less(T a, T b);
}
