// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;

/**
 * [한글] 바이트 배열에서 리틀엔디언 정수를 읽는다 (범위 검사).
 *
 * Little-endian reader over a byte buffer. This is the ONLY place that turns
 * raw bytes into numbers, so the rest of the engine never touches unsigned
 * arithmetic (Java has no unsigned types). Values that may exceed the int32
 * range are returned as long (Java long).
 */
public final class ByteReader {
    private ByteList data;
    private int start;
    private int end;
    private int pos;

    public int position() { return pos - start; }
    public int length() { return end - start; }
    public int remaining() { return end - pos; }
    public boolean hasRemaining() { return pos < end; }

    /** Reads from data[offset, offset + length). The buffer must outlive the reader. */
    public ByteReader(ByteList data, int offset, int length) {
        this.data = data;
        start = offset;
        end = offset + length;
        pos = offset;
        if (offset < 0 || length < 0 || (long) offset + length > (long) data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "ByteReader range out of bounds");
        }
    }

    public ByteReader(ByteList data) { this(data, 0, data.size()); }

    private void require(int count) {
        if (count < 0 || pos + count > end) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Unexpected end of data");
        }
    }

    public void seek(int position) {
        if (position < 0 || start + position > end) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Seek out of bounds");
        }
        pos = start + position;
    }

    public void skip(int count) {
        require(count);
        pos += count;
    }

    public int readU8() {
        require(1);
        return data.get(pos++) & 0xFF;
    }

    public int readI8() {
        int v = readU8();
        return v >= 0x80 ? v - 0x100 : v;
    }

    public int readU16() {
        require(2);
        int v = (data.get(pos) & 0xFF) | ((data.get(pos + 1) & 0xFF) << 8);
        pos += 2;
        return v;
    }

    public int readI16() {
        int v = readU16();
        return v >= 0x8000 ? v - 0x10000 : v;
    }

    public long readU32() {
        require(4);
        long v = (long) (data.get(pos) & 0xFF) | ((long) (data.get(pos + 1) & 0xFF) << 8)
                | ((long) (data.get(pos + 2) & 0xFF) << 16) | ((long) (data.get(pos + 3) & 0xFF) << 24);
        pos += 4;
        return v;
    }

    public int readI32() {
        long v = readU32();
        return (int) (v >= 0x80000000L ? v - 0x100000000L : v);
    }

    public long readI64() {
        long lo = readU32();
        long hi = readU32();
        return (hi << 32) | lo;
    }

    public double readF64() {
        long bits = readI64();
        return Double.longBitsToDouble(bits);
    }

    /** Reads `count` UTF-16 code units. */
    public String readUtf16(int count) {
        require(count * 2);
        StringBuilder s = new StringBuilder();
        for (int i = 0; i < count; i++) {
            s.append((char) readU16());
        }
        return s.toString();
    }

    /** HWP string: u16 length followed by that many UTF-16 code units. */
    public String readHwpString() {
        int len = readU16();
        return readUtf16(len);
    }

    public ByteList readBytes(int count) {
        require(count);
        ByteList out = data.sub(pos, pos + count);
        pos += count;
        return out;
    }

    private static void requireAt(ByteList data, long offset, int count) {
        if (offset < 0 || offset + count > (long) data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Font table offset out of bounds");
        }
    }

    // Big-endian random access (TrueType/OpenType tables). Bounds-checked.
    public static int u8At(ByteList data, long offset) {
        requireAt(data, offset, 1);
        return data.get((int) offset) & 0xFF;
    }

    public static int u16beAt(ByteList data, long offset) {
        requireAt(data, offset, 2);
        int o = (int) offset;
        return ((data.get(o) & 0xFF) << 8) | (data.get(o + 1) & 0xFF);
    }

    public static int i16beAt(ByteList data, long offset) {
        int v = u16beAt(data, offset);
        return v >= 0x8000 ? v - 0x10000 : v;
    }

    public static long u32beAt(ByteList data, long offset) {
        requireAt(data, offset, 4);
        int o = (int) offset;
        return ((long) (data.get(o) & 0xFF) << 24) | ((data.get(o + 1) & 0xFF) << 16)
                | ((data.get(o + 2) & 0xFF) << 8) | (data.get(o + 3) & 0xFF);
    }

    public static int i32beAt(ByteList data, long offset) {
        long v = u32beAt(data, offset);
        return (int) (v >= 0x80000000L ? v - 0x100000000L : v);
    }
}
