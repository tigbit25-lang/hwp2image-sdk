// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;

import java.io.Closeable;
import java.io.IOException;

/** 파일의 일부만 읽습니다. 글꼴 이름을 볼 때 글꼴 파일 전체를 읽지 않으려고 씁니다. */
public final class RandomAccessFile implements Closeable {
    private final java.io.RandomAccessFile in;
    private final long length;

    public RandomAccessFile(String path) {
        try {
            in = new java.io.RandomAccessFile(path, "r");
        } catch (IOException | SecurityException e) {
            throw new HwpException(ErrorCode.IO_ERROR, "Cannot open file: " + path, e);
        }
        try {
            length = in.length();
        } catch (IOException e) {
            close();
            throw new HwpException(ErrorCode.IO_ERROR, "Cannot read file: " + path, e);
        }
    }

    /** {@code offset}부터 {@code count}바이트. 파일 범위를 벗어나거나 읽지 못하면 빈 목록입니다. */
    public ByteList read(long offset, int count) {
        if (offset < 0 || count <= 0 || offset + count > length) return new ByteList();
        try {
            byte[] b = new byte[count];
            in.seek(offset);
            in.readFully(b);
            return ByteList.wrap(b);
        } catch (IOException e) {
            return new ByteList();
        }
    }

    @Override
    public void close() {
        try {
            in.close();
        } catch (IOException e) {
            // 읽기만 했으므로 닫기 실패는 무시합니다.
        }
    }
}
