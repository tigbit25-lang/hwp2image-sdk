// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.HwpException;
import hwpimg.io.ByteReader;
import hwpimg.io.RandomAccessFile;
import hwpimg.util.ByteList;
import hwpimg.util.LongList;

import java.util.ArrayList;

/**
 * [한글] 글꼴 파일에서 이름/모양 정보를 읽는다.
 *
 * Reads only the names and style of each face in a font file (table
 * directory, 'name', 'head', 'OS/2'), without loading the whole file, so a
 * large font folder such as C:\Windows\Fonts can be indexed quickly.
 */
public final class FontInfoReader {
    private static final long TAG_TTCF = 0x74746366L; // 'ttcf'
    private static final long TAG_TRUE = 0x74727565L; // 'true'
    private static final long SFNT_V1 = 0x00010000L;
    private static final long TAG_NAME = 0x6E616D65L; // 'name'
    private static final long TAG_HEAD = 0x68656164L; // 'head'
    private static final long TAG_OS2 = 0x4F532F32L; // 'OS/2'
    private static final long TAG_GLYF = 0x676C7966L; // 'glyf'
    private static final int MAX_TABLE_READ = 1024 * 1024;

    // Reads `length` bytes at `offset`, or an empty buffer when the range is not in the file.
    private static ByteList readTable(RandomAccessFile file, long offset, long length) {
        if (length <= 0 || length > MAX_TABLE_READ) return new ByteList();
        return file.read(offset, (int) length);
    }

    private static boolean readFace(RandomAccessFile file, long base, FontFaceInfo info) {
        ByteList header = readTable(file, base, 12);
        if (header.isEmpty()) return false;
        long version = ByteReader.u32beAt(header, 0);
        if (version != SFNT_V1 && version != TAG_TRUE) return false; // CFF (.otf) and others
        int numTables = ByteReader.u16beAt(header, 4);
        ByteList dir = readTable(file, base + 12, 16L * numTables);
        if (dir.isEmpty()) return false;
        long nameOff = -1;
        long nameLen = 0;
        long headOff = -1;
        long os2Off = -1;
        long os2Len = 0;
        boolean hasGlyf = false;
        for (int i = 0; i < numTables; i++) {
            long tag = ByteReader.u32beAt(dir, 16L * i);
            long off = ByteReader.u32beAt(dir, 16L * i + 8);
            long len = ByteReader.u32beAt(dir, 16L * i + 12);
            if (tag == TAG_NAME) {
                nameOff = off;
                nameLen = len;
            } else if (tag == TAG_HEAD) {
                headOff = off;
            } else if (tag == TAG_OS2) {
                os2Off = off;
                os2Len = len;
            } else if (tag == TAG_GLYF) {
                hasGlyf = true;
            }
        }
        if (!hasGlyf || nameOff < 0) return false;
        ByteList name = readTable(file, nameOff, nameLen);
        if (name.isEmpty()) return false;
        TrueTypeFont.parseNames(name, 0, nameLen, info.familyNames, info.fullNames);
        if (info.familyNames.isEmpty()) return false;
        if (headOff >= 0) {
            ByteList head = readTable(file, headOff, 54);
            if (!head.isEmpty()) {
                int macStyle = ByteReader.u16beAt(head, 44);
                info.bold = (macStyle & 1) != 0;
                info.italic = (macStyle & 2) != 0;
            }
        }
        if (os2Off >= 0 && os2Len >= 64) {
            ByteList os2 = readTable(file, os2Off, 64);
            if (!os2.isEmpty()) {
                int weight = ByteReader.u16beAt(os2, 4);
                int fsSelection = ByteReader.u16beAt(os2, 62);
                if ((fsSelection & 1) != 0) {
                    info.italic = true;
                }
                if ((fsSelection & 0x20) != 0 || weight >= 600) {
                    info.bold = true;
                }
            }
        }
        return true;
    }

    /**
     * Faces with TrueType outlines in the file; empty when it is not such a font.
     * Throws HwpException(IoError) when the file cannot be read.
     */
    // namespace
    public static ArrayList<FontFaceInfo> read(String path) {
        ArrayList<FontFaceInfo> faces = new ArrayList<>();
        try (RandomAccessFile file = new RandomAccessFile(path)) {
            ByteList header = file.read(0, 12);
            if (header.size() < 12) return faces;
            LongList offsets = new LongList();
            if (ByteReader.u32beAt(header, 0) == TAG_TTCF) {
                long count = ByteReader.u32beAt(header, 8);
                if (count <= 0 || count > 256) return faces;
                ByteList table = readTable(file, 12, 4 * count);
                if (table.isEmpty()) return faces;
                for (long i = 0; i < count; i++) {
                    offsets.add(ByteReader.u32beAt(table, 4 * i));
                }
            } else {
                offsets.add(0);
            }
            for (int i = 0; i < offsets.size(); i++) {
                FontFaceInfo info = new FontFaceInfo();
                info.faceIndex = i;
                try {
                    if (readFace(file, offsets.get(i), info)) {
                        faces.add(info);
                    }
                } catch (RuntimeException e) {
                    // Damaged face: skip it.
                }
            }
            return faces;
        }
    }

    private FontInfoReader() {}
}
