// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

import hwpimg.HwpDocument;
import hwpimg.HwpException;
import hwpimg.api.ImageFormat;
import hwpimg.api.RenderOptions;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicInteger;

/** 성능 측정(Java): Bench.cs 와 인자, 하는 일, 출력이 같다. */
public final class Bench {
    public static void main(String[] a) throws Exception {
        List<String> files = Files.readAllLines(Paths.get(a[0]), StandardCharsets.UTF_8);
        String outDir = a[1];
        int rounds = Integer.parseInt(a[4]);
        int threads = Integer.parseInt(a[5]);
        AtomicInteger failed = new AtomicInteger();
        new File(outDir).mkdirs();
        // 컴퓨터에 설치된 글꼴은 쓰지 않고 내장 글꼴만 쓴다. 어느 컴퓨터에서나 같은 일을 재기 위해서다.
        HwpDocument.setFontDirectory("");
        for (int round = 1; round <= rounds; round++) {
            final int r = round;
            AtomicInteger next = new AtomicInteger();
            String[] lines = new String[files.size()];
            long all = System.nanoTime();
            Thread[] workers = new Thread[threads];
            for (int t = 0; t < threads; t++) {
                workers[t] = new Thread(() -> {
                    RenderOptions options = new RenderOptions();
                    options.dpi = Integer.parseInt(a[3]);
                    options.vectorPdf = a[2].equals("vpdf");
                    switch (a[2]) {
                        case "jpg": options.format = ImageFormat.JPEG; break;
                        case "tif": options.format = ImageFormat.TIFF; break;
                        case "pdf": case "vpdf": options.format = ImageFormat.PDF; break;
                        default: options.format = ImageFormat.PNG;
                    }
                    int i;
                    while ((i = next.getAndIncrement()) < files.size()) {
                        String name = new File(files.get(i)).getName();
                        long t0 = System.nanoTime();
                        int pages = -1;
                        try (HwpDocument doc = HwpDocument.open(files.get(i))) {
                            pages = doc.pageCount();
                            doc.savePages(outDir, name, options);
                        } catch (HwpException e) {
                            failed.incrementAndGet();
                            System.err.println(name + ": " + e.getMessage());
                        }
                        lines[i] = String.format(Locale.ROOT, "%d,%s,%d,%.2f", r, name, pages, (System.nanoTime() - t0) / 1e6);
                    }
                });
                workers[t].start();
            }
            for (Thread w : workers) w.join();
            double total = (System.nanoTime() - all) / 1e6;
            for (String line : lines) System.out.println(line);
            System.out.println(String.format(Locale.ROOT, "#round,%d,%.1f", r, total));
        }
        System.exit(failed.get() == 0 ? 0 : 1);
    }
}
