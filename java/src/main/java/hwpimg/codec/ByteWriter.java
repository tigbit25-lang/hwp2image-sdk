// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.util.ByteList;

/**
 * [한글] 바이트 배열에 정수/문자열을 쓰는 도우미.
 */
public final class ByteWriter {
    private ByteList buf = new ByteList();

    public void u8(int v) { buf.add(v & 0xFF); }

    public void u16be(int v) {
        u8(v >> 8);
        u8(v);
    }

    public void u32be(long v) {
        u8((int) (v >> 24));
        u8((int) (v >> 16));
        u8((int) (v >> 8));
        u8((int) v);
    }

    public void u16le(int v) {
        u8(v);
        u8(v >> 8);
    }

    public void u32le(long v) {
        u8((int) v);
        u8((int) (v >> 8));
        u8((int) (v >> 16));
        u8((int) (v >> 24));
    }

    public void bytes(ByteList b) { buf.addAll(b); }
    public void ascii(String s) { buf.addLatin1(s); }

    /** Overwrites a little-endian u32 at an earlier position. */
    public void patchU32le(int pos, long v) {
        buf.set(pos, (int) (v & 0xFF) & 0xFF);
        buf.set(pos + 1, (int) ((v >> 8) & 0xFF) & 0xFF);
        buf.set(pos + 2, (int) ((v >> 16) & 0xFF) & 0xFF);
        buf.set(pos + 3, (int) ((v >> 24) & 0xFF) & 0xFF);
    }

    public int size() { return buf.size(); }
    public ByteList data() { return buf; }
    public ByteList take() { return buf; }
}
