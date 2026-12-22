// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.hwp;

import hwpimg.io.ByteReader;
import hwpimg.util.ByteList;
import hwpimg.util.Lists;

import java.util.ArrayList;

/**
 * [한글] HWP 5.0 레코드 (태그, 레벨, 크기) 트리.
 *
 * One record of a DocInfo/BodyText stream. `children` holds the records whose
 * level is exactly one deeper and that follow this record.
 */
public final class Record {
    public int tag = 0;
    public int level = 0;
    public int offset = 0; // payload offset in the stream buffer
    public int size = 0; // payload size
    public ArrayList<Record> children = new ArrayList<>();

    /** Splits a decompressed stream into a list of top-level records with nested children. */
    public static ArrayList<Record> readTree(ByteList stream) {
        ByteReader r = new ByteReader(stream);
        ArrayList<Record> roots = new ArrayList<>();
        // stack[i] = last record seen at level i
        ArrayList<Record> stack = new ArrayList<>();
        while (r.remaining() >= 4) {
            long header = r.readU32();
            Record rec = new Record();
            rec.tag = (int) (header & 0x3FF);
            rec.level = (int) ((header >> 10) & 0x3FF);
            long size = (header >> 20) & 0xFFF;
            if (size == 0xFFF) {
                if (r.remaining() < 4) break;
                size = r.readU32();
            }
            if (size > r.remaining()) {
                break; // truncated stream: keep the records read so far
            }
            rec.size = (int) size;
            rec.offset = r.position();
            r.skip(rec.size);
            // Clamp levels that jump by more than one (seen in damaged files).
            int level = rec.level;
            if (level > stack.size()) {
                level = stack.size();
            }
            if (level == 0) {
                roots.add(rec);
            } else {
                stack.get(level - 1).children.add(rec);
            }
            Lists.resize(stack, level, () -> null);
            stack.add(rec);
        }
        return roots;
    }
}
