// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.codec.EncodedPage;
import hwpimg.io.FileUtil;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;

import java.util.ArrayList;
import java.util.HashMap;

/**
 * [한글] 문서의 모든 쪽을 파일로 저장한다. 쪽 그리기는 한 번에 하나씩, 압축은 여러 스레드에서 함께 한다.
 *
 * Saves every page of a document. A document's renderer handles one page at a time, but
 * compressing the finished picture takes most of the time and depends on nothing else, so that
 * part runs on several threads. The output is the same whatever the number of threads.
 */
public final class DocumentExporter {
    /** Most threads used when the caller does not choose. */
    public static final int AUTO_THREADS = 4;
    public static final int MAX_THREADS = 64;
    /** Pixels of pages being worked on at the same time (about 7 bytes of memory per pixel). */
    private static final long MAX_PIXELS_IN_FLIGHT = 40L * 1000 * 1000;

    private interface PageWork {
        void run(int page, Bitmap bmp);
    }

    /**
     * [한글] 쪽을 차례로 그려 일꾼 스레드에 나눠 준다. 그리기는 잠금을 쥔 스레드 하나만 하고(DocumentRenderer 는 한 번에 한
     * 쪽만 그릴 수 있다), 그린 그림은 그 스레드가 이어서 처리한다. 어느 쪽에서든 오류가 나면 남은 쪽을 시작하지 않고, 앞쪽의
     * 오류를 다시 던진다.
     */
    private static class PageLoop {
        private DocumentRenderer renderer;
        private RenderOptions options;
        private int pages;
        private PageWork work;
        private final Object renderLock = new Object();
        private int next = 0;
        private int errorPage = 0;
        private Throwable error;

        public PageLoop(DocumentRenderer renderer, RenderOptions options, int pages, PageWork work) {
            this.renderer = renderer;
            this.options = options;
            this.pages = pages;
            this.work = work;
        }

        public void run(int threads) {
            ArrayList<Thread> helpers = new ArrayList<>();
            try {
                for (int i = 1; i < threads; i++) {
                    Thread t = new Thread(this::loop, "hwpimg-export-" + i);
                    t.setDaemon(true);
                    t.start();
                    helpers.add(t);
                }
            } catch (OutOfMemoryError e) {
                // No more threads to be had: the ones that started and this one do the work.
            }
            loop();
            boolean interrupted = false;
            for (Thread t : helpers) {
                while (t.isAlive()) {
                    try {
                        t.join();
                    } catch (InterruptedException e) {
                        interrupted = true; // the pages under way are finished first
                    }
                }
            }
            if (interrupted) {
                Thread.currentThread().interrupt();
            }
            if (error instanceof Error) throw (Error) error;
            if (error != null) throw (RuntimeException) error;
        }

        private void loop() {
            for (;;) {
                int page = -1;
                try {
                    Bitmap bmp = null;
                    synchronized (renderLock) {
                        if (next >= pages) return;
                        page = next++;
                        bmp = renderer.renderPage(page, options);
                    }
                    work.run(page, bmp);
                } catch (RuntimeException | Error e) {
                    fail(page, e);
                    return;
                }
            }
        }

        private void fail(int page, Throwable e) {
            synchronized (renderLock) {
                next = pages;
                if (error == null || page < errorPage) {
                    error = e;
                    errorPage = page;
                }
            }
        }
    }

    private static long largestPage(DocumentRenderer renderer, RenderOptions options, int pages) {
        long most = 1;
        int[] w = {0};
        int[] h = {0};
        for (int i = 0; i < pages; i++) {
            renderer.pageSize(i, options.dpi, w, h);
            most = Math.max(most, (long) w[0] * h[0]);
        }
        return most;
    }

    /** Threads to use for `pages` pages of `pagePixels` pixels when `requested` were asked for (0: choose). */
    public static int threadsFor(int requested, int pages, long pagePixels) {
        int n = requested;
        if (n <= 0) {
            n = Math.min(AUTO_THREADS, Runtime.getRuntime().availableProcessors());
        }
        n = Math.min(n, MAX_THREADS);
        n = Math.min(n, pages);
        // At most a quarter of the Java heap for the pages under way.
        long limit = Math.min(MAX_PIXELS_IN_FLIGHT, Runtime.getRuntime().maxMemory() / 4 / 7);
        n = (int) Math.min((long) n, limit / Math.max(1, pagePixels));
        return Math.max(1, n);
    }

    /** One file per page: `prefix` + page number (from 1) + `extension`. `threads` 0 chooses. */
    public static void savePages(DocumentRenderer renderer, RenderOptions options, String prefix, String extension,
            int threads) {
        options.validate();
        int pages = renderer.pageCount();
        PageLoop loop = new PageLoop(renderer, options, pages,
                (page, bmp) -> FileUtil.writeAll(prefix + (page + 1) + extension, ImageExporter.encode(bmp, options)));
        loop.run(threadsFor(threads, pages, largestPage(renderer, options, pages)));
    }

    /**
     * Every page in one TIFF or PDF. `threads` 0 chooses.
     *
     * [한글] 압축은 끝나는 순서가 뒤바뀔 수 있으므로 앞쪽이 다 붙을 때까지 모아 두었다가 쪽 순서로 붙인다.
     */
    public static ByteList exportAll(DocumentRenderer renderer, RenderOptions options, int threads) {
        options.validate();
        int pages = renderer.pageCount();
        if (options.format == ImageFormat.PDF && options.vectorPdf) return renderer.renderVectorPdf(0, pages - 1, options);
        ImageExporter exporter = new ImageExporter(options);
        HashMap<Integer, EncodedPage> waiting = new HashMap<>();
        int[] appended = {0};
        PageLoop loop = new PageLoop(renderer, options, pages, (page, bmp) -> {
            EncodedPage encoded = exporter.encodePage(bmp);
            synchronized (waiting) {
                waiting.put(page, encoded);
                for (EncodedPage p = waiting.remove(appended[0]); p != null; p = waiting.remove(appended[0])) {
                    exporter.append(p);
                    appended[0]++;
                }
            }
        });
        loop.run(threadsFor(threads, pages, largestPage(renderer, options, pages)));
        return exporter.finish();
    }

    private DocumentExporter() {}
}
