// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;

import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] 복합 문서(CFB/OLE) 읽기: HWP 5.0 과 OLE 개체의 저장 형식.
 *
 * Read-only reader for the Compound File Binary format (MS-CFB, "OLE2"),
 * the container used by HWP 5.0. Supports v3 (512-byte) and v4 (4096-byte)
 * sectors, the mini stream, and DIFAT chains.
 */
public final class CfbReader {
    private static final int END_OF_CHAIN = -2;
    private static final int FREE_SECT = -1;
    private static final byte[] SIGNATURE = {(byte) 0xD0, (byte) 0xCF, (byte) 0x11, (byte) 0xE0, (byte) 0xA1,
            (byte) 0xB1, (byte) 0x1A, (byte) 0xE1};

    private ByteList data = new ByteList();
    private int sectorSize = 512;
    private int miniSectorSize = 64;
    private long miniCutoff = 4096;
    private int firstDirSector = 0;
    private int firstMiniFatSector = -2;
    private int numFatSectors = 0;
    private int firstDifatSector = -2;
    private int numDifatSectors = 0;
    private IntList fat = new IntList();
    private IntList miniFat = new IntList();
    private ArrayList<DirEntry> entries = new ArrayList<>();
    private ByteList miniStream = new ByteList();
    private boolean damaged = false;
    private Map<String, Integer> streams = new TreeMap<>();

    public static class DirEntry {
        public String name = ""; // UTF-8 (HWP stream names are ASCII)
        public int type = 0; // 1 storage, 2 stream, 5 root
        public int left = -1;
        public int right = -1;
        public int child = -1;
        public int startSector = 0;
        public long size = 0;
    }

    /**
     * True when the file structure had damage that was skipped (a truncated file, a broken
     * sector chain or directory entry).
     */
    public boolean damaged() { return damaged; }

    /** Takes ownership of the file bytes. */
    public CfbReader(ByteList fileData) {
        data = fileData;
        if (!isCfb(data)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a compound file (CFB)");
        }
        readHeader();
        // A truncated file ends inside a sector: pad it so the sectors that are there can be read.
        final int fileSize = data.size();
        int rem = fileSize % sectorSize;
        if (rem != 0) data.resize(fileSize + sectorSize - rem, 0);
        readFat();
        // [한글] 길이가 섹터 크기의 배수가 아니어도 쓰는 섹터(FAT 에서 빈 섹터가 아닌 것)가 모두 파일 안에
        // 온전히 있으면 손상이 아니다. 정상 문서도 끝에 몇 바이트(예: 줄바꿈)가 덧붙어 있을 수 있다.
        // 쓰는 섹터가 원래 파일 끝을 넘을 때만(잘린 파일) 손상으로 본다.
        // A file whose length is not a whole number of sectors is damaged only when a sector in use
        // reaches past the original end (a truncated file); a few trailing bytes are harmless.
        if (rem != 0) {
            for (int i = fat.size() - 1; i >= 0; i--) {
                if (fat.get(i) == FREE_SECT) continue;
                if ((long) (i + 2) * sectorSize > fileSize) damaged = true;
                break;
            }
        }
        readDirectory();
    }

    public static boolean isCfb(ByteList data) {
        if (data.size() < 512) {
            return false;
        }
        for (int i = 0; i < 8; i++) {
            if (data.get(i) != (SIGNATURE[i] & 0xFF)) {
                return false;
            }
        }
        return true;
    }

    private int readI32At(int offset) {
        if (offset < 0 || offset + 4 > data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB read out of bounds");
        }
        int v = data.get(offset) | (data.get(offset + 1) << 8) | (data.get(offset + 2) << 16)
                | (data.get(offset + 3) << 24);
        return v;
    }

    private int readU16At(int offset) {
        if (offset < 0 || offset + 2 > data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB read out of bounds");
        }
        return (data.get(offset) & 0xFF) | ((data.get(offset + 1) & 0xFF) << 8);
    }

    private int sectorOffset(int sector) {
        long off = (long) (sector + 1) * sectorSize;
        if (sector < 0 || off + sectorSize > (long) data.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB sector out of range");
        }
        return (int) off;
    }

    private void readHeader() {
        int shift = readU16At(0x1E);
        int miniShift = readU16At(0x20);
        if (shift != 9 && shift != 12) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Unsupported CFB sector size");
        }
        sectorSize = 1 << shift;
        miniSectorSize = 1 << miniShift;
        numFatSectors = readI32At(0x2C);
        firstDirSector = readI32At(0x30);
        miniCutoff = readI32At(0x38) & 0xFFFFFFFFL;
        firstMiniFatSector = readI32At(0x3C);
        firstDifatSector = readI32At(0x44);
        numDifatSectors = readI32At(0x48);
    }

    private void readFat() {
        // Collect the FAT sector numbers from the header DIFAT and the DIFAT chain.
        IntList fatSectors = new IntList();
        for (int i = 0; i < 109 && fatSectors.size() < numFatSectors; i++) {
            fatSectors.add(readI32At(0x4C + i * 4));
        }
        int difat = firstDifatSector;
        int guard = 0;
        int perSector = sectorSize / 4 - 1;
        while (difat >= 0 && fatSectors.size() < numFatSectors) {
            long at = (long) (difat + 1) * sectorSize;
            if (++guard > numDifatSectors + 1 || at + sectorSize > (long) data.size()) {
                damaged = true; // a DIFAT loop or a sector past the end: use the FAT sectors found so far
                break;
            }
            int off = sectorOffset(difat);
            for (int i = 0; i < perSector && fatSectors.size() < numFatSectors; i++) {
                fatSectors.add(readI32At(off + i * 4));
            }
            difat = readI32At(off + perSector * 4);
        }
        int perFat = sectorSize / 4;
        fat.clear();
        for (int k = 0; k < fatSectors.size(); k++) {
            int s = fatSectors.get(k);
            long at = (long) (s + 1) * sectorSize;
            if (s < 0 || at + sectorSize > (long) data.size()) {
                // A FAT sector past the end of a truncated file: its sectors are missing too.
                fat.addFill(perFat, FREE_SECT);
                damaged = true;
                continue;
            }
            int off = sectorOffset(s);
            for (int i = 0; i < perFat; i++) {
                fat.add(readI32At(off + i * 4));
            }
        }
        miniFat.clear();
        if (firstMiniFatSector >= 0) {
            IntList items = chain(fat, firstMiniFatSector);
            for (int k = 0; k < items.size(); k++) {
                int s = items.get(k);
                if ((long) (s + 2) * sectorSize > (long) data.size()) break;
                int off = sectorOffset(s);
                for (int i = 0; i < perFat; i++) {
                    miniFat.add(readI32At(off + i * 4));
                }
            }
        }
    }

    private IntList chain(IntList table, int start) {
        IntList out = new IntList();
        int cur = start;
        while (cur != END_OF_CHAIN && cur != FREE_SECT) {
            if (cur < 0 || cur >= table.size() || out.size() > table.size()) {
                // A broken link or a loop: keep the sectors before it. Callers that need the
                // whole chain check the length they got.
                damaged = true;
                break;
            }
            out.add(cur);
            cur = table.get(cur);
        }
        return out;
    }

    private void readDirectory() {
        IntList dirSectors = chain(fat, firstDirSector);
        int perSector = sectorSize / 128;
        for (int k = 0; k < dirSectors.size(); k++) {
            int s = dirSectors.get(k);
            if ((long) (s + 2) * sectorSize > (long) data.size()) {
                damaged = true;
                break;
            }
            int base = sectorOffset(s);
            for (int i = 0; i < perSector; i++) {
                int off = base + i * 128;
                DirEntry e = new DirEntry();
                int nameLen = readU16At(off + 64); // bytes, including the terminating NUL
                int chars = nameLen / 2 - 1;
                if (chars > 31) {
                    chars = 31;
                }
                for (int c = 0; c < chars; c++) {
                    int ch = readU16At(off + c * 2);
                    // Stream names in HWP are ASCII; anything else is replaced with '?'.
                    e.name += ch < 0x80 ? (char) (ch & 0xFF) : '?';
                }
                e.type = data.get(off + 66) & 0xFF;
                e.left = readI32At(off + 68);
                e.right = readI32At(off + 72);
                e.child = readI32At(off + 76);
                e.startSector = readI32At(off + 116);
                int sizeLo = readI32At(off + 120);
                int sizeHi = readI32At(off + 124);
                // v3 files may leave garbage in the high dword.
                e.size = sectorSize == 512 ? sizeLo & 0xFFFFFFFFL : ((sizeHi & 0xFFFFFFFFL) << 32)
                        | (sizeLo & 0xFFFFFFFFL);
                entries.add(e);
            }
        }
        if (entries.isEmpty() || entries.get(0).type != 5) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB root entry missing");
        }
        DirEntry root = entries.get(0);
        if (root.size > 0 && root.startSector >= 0) {
            IntList sectors = chain(fat, root.startSector);
            for (int k = 0; k < sectors.size(); k++) {
                int s = sectors.get(k);
                if ((long) (s + 2) * sectorSize > (long) data.size()) {
                    damaged = true;
                    break;
                }
                int off = sectorOffset(s);
                miniStream.addRange(data, off, off + sectorSize);
            }
        }
        collect(root.child, "", 0);
    }

    private void collect(int index, String prefix, int depth) {
        // Iterative over the red-black sibling tree, recursive into storages.
        IntList stack = new IntList();
        if (index >= 0) {
            stack.add(index);
        }
        int visited = 0;
        while (!stack.isEmpty()) {
            int i = stack.back();
            stack.removeLast();
            if (i < 0 || i >= entries.size() || ++visited > entries.size() || depth > 32) {
                damaged = true; // skip the broken branch, keep the entries reached
                continue;
            }
            DirEntry e = entries.get(i);
            if (e.left >= 0) {
                stack.add(e.left);
            }
            if (e.right >= 0) {
                stack.add(e.right);
            }
            String path = prefix.isEmpty() ? e.name : prefix + "/" + e.name;
            if (e.type == 2) {
                streams.put(path, i);
            } else if (e.type == 1) {
                collect(e.child, path, depth + 1);
            }
        }
    }

    /** Stream paths use '/' separators, e.g. "BodyText/Section0". */
    public boolean hasStream(String path) { return streams.containsKey(path); }

    public ArrayList<String> streamPaths() {
        ArrayList<String> out = new ArrayList<>();
        for (Map.Entry<String, Integer> kv : streams.entrySet()) {
            out.add(kv.getKey());
        }
        return out;
    }

    public ByteList readStream(String path) {
        boolean[] complete = {true};
        return read(path, false, complete);
    }

    /**
     * Reads what can be read of a stream in a damaged file: the bytes up to the first sector
     * that is missing or out of the file. `complete` tells whether the whole stream was read.
     */
    public ByteList readStreamSalvage(String path, boolean[] complete) {
        return read(path, true, complete);
    }

    private ByteList read(String path, boolean salvage, boolean[] complete) {
        complete[0] = true;
        Integer it = streams.get(path);
        if (it == null) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB stream not found: " + path);
        }
        DirEntry e = entries.get(it);
        long size64 = e.size;
        if (size64 < 0 || size64 > (long) data.size() * 2 + 0x100000) {
            if (!salvage) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB stream size invalid: " + path);
            }
            size64 = (long) data.size(); // read the chain as far as it goes
            complete[0] = false;
            damaged = true;
        }
        if (size64 > 0x7FFFFFFF) {
            if (!salvage) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB stream too large: " + path);
            }
            size64 = 0x7FFFFFFF;
            complete[0] = false;
            damaged = true;
        }
        int size = (int) size64;
        ByteList out = new ByteList();
        if (e.size < miniCutoff) {
            IntList items = chain(miniFat, e.startSector);
            for (int k = 0; k < items.size(); k++) {
                int s = items.get(k);
                long off = (long) s * miniSectorSize;
                if (off + miniSectorSize > (long) miniStream.size()) {
                    if (salvage) break;
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB mini sector out of range");
                }
                int take = size - out.size();
                if (take > miniSectorSize) {
                    take = miniSectorSize;
                }
                if (take <= 0) break; // 손상된 크기: 음수 범위로 복사하지 않는다
                int from = (int) off;
                out.addRange(miniStream, from, from + take);
                if (out.size() >= size) break;
            }
        } else {
            IntList items = chain(fat, e.startSector);
            for (int k = 0; k < items.size(); k++) {
                int s = items.get(k);
                if (salvage && (long) (s + 2) * sectorSize > (long) data.size()) break;
                int off = sectorOffset(s);
                int take = size - out.size();
                if (take > sectorSize) {
                    take = sectorSize;
                }
                if (take <= 0) break;
                out.addRange(data, off, off + take);
                if (out.size() >= size) break;
            }
        }
        if (out.size() != size) {
            if (salvage) {
                if ((long) out.size() < e.size) {
                    complete[0] = false;
                }
                damaged = true;
                return out;
            }
            throw new HwpException(ErrorCode.CORRUPT_FILE, "CFB stream truncated: " + path);
        }
        return out;
    }
}
