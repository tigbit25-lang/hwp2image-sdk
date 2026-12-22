// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;

import java.io.IOException;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.InvalidPathException;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Collections;

/** 파일 입출력. 파일 시스템을 다루는 곳은 여기와 RandomAccessFile뿐입니다. */
public final class FileUtil {
    /** 이보다 큰 문서는 받지 않습니다. */
    private static final long MAX_FILE_SIZE = 512L * 1024 * 1024;

    private FileUtil() {}

    private static Path toPath(String path) {
        try {
            return Paths.get(path);
        } catch (InvalidPathException e) {
            throw new HwpException(ErrorCode.IO_ERROR, "Invalid path: " + path + " (한글 파일 이름은 LANG이 UTF-8인 환경에서만 열 수 있습니다)", e);
        }
    }

    /** 파일 전체를 읽습니다. */
    public static ByteList readAll(String path) {
        Path p = toPath(path);
        try {
            if (Files.size(p) > MAX_FILE_SIZE) throw new HwpException(ErrorCode.IO_ERROR, "File too large or unreadable: " + path);
            return ByteList.wrap(Files.readAllBytes(p));
        } catch (IOException | SecurityException e) {
            throw new HwpException(ErrorCode.IO_ERROR, "Cannot open file: " + path, e);
        }
    }

    /** 파일을 새로 쓰거나 덮어씁니다. */
    public static void writeAll(String path, ByteList data) {
        try (java.io.OutputStream out = Files.newOutputStream(toPath(path))) {
            out.write(data.a, 0, data.size());
        } catch (IOException | SecurityException e) {
            throw new HwpException(ErrorCode.IO_ERROR, "Cannot write file: " + path, e);
        }
    }

    /** {@code dir} 바로 아래의 파일 경로(이름순). 폴더가 없으면 빈 목록입니다. */
    public static ArrayList<String> listFiles(String dir) {
        ArrayList<String> out = new ArrayList<>();
        try (DirectoryStream<Path> s = Files.newDirectoryStream(toPath(dir))) {
            for (Path p : s) {
                if (Files.isRegularFile(p)) out.add(p.toString());
            }
        } catch (IOException | java.nio.file.DirectoryIteratorException | SecurityException e) {
            return out;
        }
        Collections.sort(out);
        return out;
    }

    /** jar에 들어 있는 자료 파일을 읽습니다. 없으면 null. */
    public static ByteList readResource(Class<?> owner, String name) {
        try (java.io.InputStream in = owner.getResourceAsStream(name)) {
            if (in == null) return null;
            byte[] buf = new byte[Math.max(8192, in.available())];
            int n = 0;
            while (true) {
                int r = in.read(buf, n, buf.length - n);
                if (r < 0) break;
                n += r;
                if (n == buf.length) buf = java.util.Arrays.copyOf(buf, n * 2);
            }
            return ByteList.wrap(java.util.Arrays.copyOf(buf, n));
        } catch (IOException e) {
            return null;
        }
    }
}
