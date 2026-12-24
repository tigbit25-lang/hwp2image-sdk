// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.util;

import java.util.ArrayList;
import java.util.Map;

/** Map 도우미. */
public final class Maps {
    private Maps() {}

    /** 열쇠가 없을 때만 넣고, 들어 있는 값을 돌려줍니다. */
    public static <K, V> V emplace(Map<K, V> m, K key, V value) {
        if (m.containsKey(key)) return m.get(key);
        m.put(key, value);
        return value;
    }

    /** 모든 항목을 순서대로 담은 목록. */
    public static <K, V> ArrayList<Pair<K, V>> pairs(Map<K, V> m) {
        ArrayList<Pair<K, V>> r = new ArrayList<>(m.size());
        for (Map.Entry<K, V> e : m.entrySet()) r.add(new Pair<>(e.getKey(), e.getValue()));
        return r;
    }
}
