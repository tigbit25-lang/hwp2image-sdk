// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Pair;

import java.util.ArrayList;

/**
 * [한글] ZIP 읽기 (HWPX).
 *
 * Minimal read-only ZIP reader (stored and DEFLATE entries) for HWPX packages.
 */
public final class ZipReader {
    private static final long SIG_LOCAL = 0x04034b50;
    private static final long SIG_CENTRAL = 0x02014b50;
    private static final long SIG_EOCD = 0x06054b50;

    private ByteList data = new ByteList();
    private ArrayList<Entry> entries = new ArrayList<>();
    private ArrayList<Pair<String, ByteList>> replaced = new ArrayList<>();
    private boolean damaged = false;

    public static class Entry {
        public String name = "";
        public int method = 0;
        public long compressedSize = 0;
        public long size = 0;
        public long localHeaderOffset = 0;
    }

    /** True when the package structure was damaged (its entries were found by scanning). */
    public boolean damaged() { return damaged; }

    // namespace
    public static boolean isZip(ByteList data) {
        return data.size() >= 22 && data.get(0) == 'P' && data.get(1) == 'K' && data.get(2) == 3 && data.get(3) == 4;
    }

    public ZipReader(ByteList fileData) {
        data = fileData;
        if (!isZip(data)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a ZIP package");
        }
        boolean ok = false;
        try {
            ok = readCentralDirectory();
        } catch (RuntimeException e) {
            ok = false;
        }
        if (!ok) {
            // A truncated or damaged package: find the entries from their local headers.
            damaged = true;
            entries.clear();
            scanLocalHeaders();
            if (entries.isEmpty()) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "ZIP central directory not found");
            }
        }
    }

    private boolean readCentralDirectory() {
        // Find the End Of Central Directory record (scan back over a possible comment).
        int size = data.size();
        int eocd = -1;
        int minPos = size - 22 - 0xFFFF;
        if (minPos < 0) {
            minPos = 0;
        }
        for (int p = size - 22; p >= minPos; p--) {
            if (data.get(p) == 0x50 && data.get(p + 1) == 0x4B && data.get(p + 2) == 0x05
                    && data.get(p + 3) == 0x06) {
                eocd = p;
                break;
            }
        }
        if (eocd < 0) return false;
        ByteReader e = new ByteReader(data, eocd, size - eocd);
        if (e.readU32() != SIG_EOCD) return false;
        e.skip(6);
        int count = e.readU16();
        e.readU32(); // central directory size
        long cdOffset = e.readU32();
        if (cdOffset >= size) return false;
        ByteReader r = new ByteReader(data, (int) cdOffset, size - (int) cdOffset);
        for (int i = 0; i < count; i++) {
            if (r.readU32() != SIG_CENTRAL) return false;
            r.skip(6);
            Entry en = new Entry();
            en.method = r.readU16();
            r.skip(8); // time, date, crc
            en.compressedSize = r.readU32();
            en.size = r.readU32();
            int nameLen = r.readU16();
            int extraLen = r.readU16();
            int commentLen = r.readU16();
            r.skip(8);
            en.localHeaderOffset = r.readU32();
            ByteList nameBytes = r.readBytes(nameLen);
            en.name = nameBytes.utf8(0, nameBytes.size()); // UTF-8
            r.skip(extraLen + commentLen);
            entries.add(en);
        }
        return true;
    }

    private void scanLocalHeaders() {
        int size = data.size();
        IntList starts = new IntList();
        for (int p = 0; p + 30 <= size; p++) {
            if (data.get(p) == 0x50 && data.get(p + 1) == 0x4B && data.get(p + 2) == 3 && data.get(p + 3) == 4) {
                starts.add(p);
            }
        }
        for (int k = 0; k < starts.size(); k++) {
            int p = starts.get(k);
            ByteReader r = new ByteReader(data, p, size - p);
            r.skip(6);
            int flags = r.readU16();
            Entry en = new Entry();
            en.method = r.readU16();
            r.skip(8);
            en.compressedSize = r.readU32();
            en.size = r.readU32();
            int nameLen = r.readU16();
            int extraLen = r.readU16();
            if (en.method != 0 && en.method != 8) continue;
            if (p + 30 + nameLen + extraLen > size || nameLen == 0) continue;
            en.name = data.utf8(p + 30, p + 30 + nameLen);
            en.localHeaderOffset = p;
            long dataStart = (long) p + 30 + nameLen + extraLen;
            long next = k + 1 < starts.size() ? starts.get(k + 1) : size;
            // Sizes written after the data (flag bit 3), or past the end: the data runs to the next header.
            if ((flags & 8) != 0 || en.compressedSize == 0 || dataStart + en.compressedSize > size) {
                en.compressedSize = Math.max(0, next - dataStart);
                en.size = 0;
            }
            if (find(en.name) == null) {
                entries.add(en);
            }
        }
    }

    private Entry find(String name) {
        for (Entry e : entries) {
            if (e.name.equals(name)) return e;
        }
        return null;
    }

    public boolean has(String name) { return find(name) != null; }

    public ArrayList<String> names() {
        ArrayList<String> out = new ArrayList<>();
        for (Entry e : entries) {
            out.add(e.name);
        }
        return out;
    }

    /**
     * Makes read(name) return `content` instead of the stored entry (used for parts
     * decrypted from a password-protected package).
     */
    public void replace(String name, ByteList content) {
        Entry e = find(name);
        StringBuilder key = new StringBuilder(e != null ? e.name : name);
        for (Pair<String, ByteList> r : replaced) {
            if (r.first.equals(key.toString())) {
                r.second = content;
                return;
            }
        }
        replaced.add(new Pair<>(key.toString(), content));
    }

    public ByteList read(String name) {
        boolean[] complete = {true};
        return readEntry(name, false, complete);
    }

    /**
     * Reads what can be read of an entry in a damaged package: the data up to the damage.
     * `complete` tells whether the whole entry was read.
     */
    public ByteList readSalvage(String name, boolean[] complete) {
        return readEntry(name, true, complete);
    }

    private ByteList readEntry(String name, boolean salvage, boolean[] complete) {
        complete[0] = true;
        Entry e = find(name);
        if (e == null) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "ZIP entry not found: " + name);
        }
        for (Pair<String, ByteList> r : replaced) {
            if (r.first.equals(e.name)) return r.second.copy();
        }
        int size = data.size();
        if (e.localHeaderOffset + 30 > size) {
            if (salvage) {
                complete[0] = false;
                return new ByteList();
            }
            throw new HwpException(ErrorCode.CORRUPT_FILE, "ZIP local header out of range");
        }
        ByteReader r = new ByteReader(data, (int) e.localHeaderOffset, size - (int) e.localHeaderOffset);
        long start = 0;
        if (r.readU32() != SIG_LOCAL) {
            if (!salvage) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "ZIP local header signature");
            }
            // A damaged local header: its data follows the fixed part and the name.
            start = e.localHeaderOffset + 30 + (long) e.name.length();
            complete[0] = false;
        } else {
            r.skip(22);
            int nameLen = r.readU16();
            int extraLen = r.readU16();
            start = e.localHeaderOffset + 30 + nameLen + extraLen;
        }
        long length = e.compressedSize;
        if (start + length > size || e.size > Inflate.MAX_OUTPUT) {
            if (!salvage || e.size > Inflate.MAX_OUTPUT || start >= size) {
                if (salvage) {
                    complete[0] = false;
                    return new ByteList();
                }
                throw new HwpException(ErrorCode.CORRUPT_FILE, "ZIP entry data out of range");
            }
            length = size - start; // truncated package: read what is there
            complete[0] = false;
        }
        int from = (int) start;
        int len = (int) length;
        if (e.method == 0) {
            return data.sub(from, from + len);
        }
        if (e.method == 8) {
            if (salvage) {
                boolean[] whole = {true};
                ByteList out = Inflate.inflateRawSalvage(data, from, len, whole);
                if (!whole[0]) {
                    complete[0] = false;
                }
                return out;
            }
            return Inflate.inflateRaw(data, from, len, (int) e.size);
        }
        throw new HwpException(ErrorCode.UNSUPPORTED, "ZIP compression method not supported: " + name);
    }
}
