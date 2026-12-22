// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import hwpimg.api.ImageFormat;
import hwpimg.api.RenderOptions;

import org.junit.BeforeClass;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.awt.image.BufferedImage;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

import javax.imageio.ImageIO;

/** 사용자용 API(HwpDocument)를 저장소의 표본 문서로 확인합니다. */
public class HwpDocumentTest {
    private static final Path SAMPLES = Paths.get("..", "samples");

    @Rule
    public TemporaryFolder folder = new TemporaryFolder();

    @BeforeClass
    public static void useBuiltInFonts() {
        // 어느 컴퓨터에서나 같은 결과가 나오도록 JAR에 든 글꼴만 씁니다.
        HwpDocument.setFontDirectory("");
    }

    private static String sample(String name) { return SAMPLES.resolve(name).toString(); }

    @Test
    public void readsTextAndPagesOfBothFormats() {
        for (String name : new String[] {"sample.hwp", "sample.hwpx"}) {
            try (HwpDocument doc = HwpDocument.open(sample(name))) {
                assertTrue(name, doc.pageCount() >= 3);
                assertTrue(name, doc.extractText().contains("가나다라"));
            }
        }
    }

    /** public/pages.tsv에는 한컴이 만든 PDF의 쪽 수가 적혀 있습니다. */
    @Test
    public void publicFormsHaveTheSamePageCountAsHancom() throws Exception {
        List<String> rows = Files.readAllLines(SAMPLES.resolve("public/pages.tsv"), StandardCharsets.UTF_8);
        int checked = 0;
        for (String row : rows) {
            String[] cols = row.split("\t");
            if (cols.length < 2) continue;
            try (HwpDocument doc = HwpDocument.open(sample("public/" + cols[0]))) {
                assertEquals(cols[0], Integer.parseInt(cols[1].trim()), doc.pageCount());
            }
            checked++;
        }
        assertTrue(checked > 100);
    }

    @Test
    public void writesEveryFormat() throws Exception {
        try (HwpDocument doc = HwpDocument.open(sample("sample.hwp"))) {
            int pages = doc.pageCount();
            RenderOptions o = new RenderOptions();
            for (ImageFormat f : ImageFormat.values()) {
                o.format = f;
                String[] files = doc.savePages(folder.getRoot().getPath() + "/" + f, "page", o);
                boolean one = f == ImageFormat.TIFF || f == ImageFormat.PDF;
                assertEquals(one ? 1 : pages, files.length);
                for (String file : files) assertTrue(file, new File(file).length() > 100);
            }
            // Java에 들어 있는 해독기로 다시 읽어서 그림이 맞는지 봅니다.
            BufferedImage drawn = doc.renderImage(0, 96);
            BufferedImage png = ImageIO.read(new ByteArrayInputStream(doc.renderPage(0)));
            assertEquals(drawn.getWidth(), png.getWidth());
            assertEquals(drawn.getHeight(), png.getHeight());
            for (int y = 0; y < png.getHeight(); y += 7) {
                for (int x = 0; x < png.getWidth(); x += 7) assertEquals(drawn.getRGB(x, y), png.getRGB(x, y));
            }
            o.format = ImageFormat.JPEG;
            BufferedImage jpg = ImageIO.read(new ByteArrayInputStream(doc.renderPage(0, o)));
            assertEquals(png.getWidth(), jpg.getWidth());
            o.format = ImageFormat.PDF;
            o.vectorPdf = true;
            String pdf = new String(doc.renderPage(0, o), StandardCharsets.ISO_8859_1);
            assertTrue(pdf.startsWith("%PDF-") && pdf.contains("/FontFile2"));
        }
    }

    @Test
    public void reportsErrorsAsHwpException() throws Exception {
        expect(ErrorCode.IO_ERROR, () -> HwpDocument.open(sample("missing.hwp")));
        expect(ErrorCode.UNSUPPORTED_FORMAT, () -> HwpDocument.open("한글 문서가 아님".getBytes(StandardCharsets.UTF_8)));
        expect(ErrorCode.UNSUPPORTED_FORMAT, () -> HwpDocument.open(new byte[0]));
        expect(ErrorCode.INVALID_ARGUMENT, () -> HwpDocument.open((String) null));
        HwpDocument doc = HwpDocument.open(sample("sample.hwpx"));
        expect(ErrorCode.PAGE_OUT_OF_RANGE, () -> doc.renderPage(9999));
        RenderOptions bad = new RenderOptions();
        bad.dpi = 0;
        expect(ErrorCode.INVALID_ARGUMENT, () -> doc.renderPage(0, bad));
        expect(ErrorCode.INVALID_ARGUMENT, () -> doc.saveAll("x.png", new RenderOptions()));
        doc.close();
        expect(ErrorCode.INVALID_ARGUMENT, doc::pageCount);
    }

    private static void expect(ErrorCode code, Runnable action) {
        try {
            action.run();
        } catch (HwpException e) {
            assertEquals(e.getMessage(), code, e.code());
            return;
        }
        fail("HwpException(" + code + ")이 나야 합니다");
    }

    /** 바이트를 아무렇게나 바꾼 문서를 넣어도 HwpException 말고는 새어 나오지 않아야 합니다. */
    @Test(timeout = 120000)
    public void damagedFilesNeverCrash() throws Exception {
        Random random = new Random(1);
        for (String name : new String[] {"sample.hwp", "sample.hwpx", "public/law-form-01.hwp"}) {
            byte[] original = Files.readAllBytes(SAMPLES.resolve(name));
            for (int round = 0; round < 60; round++) {
                byte[] data = original.clone();
                int changes = 1 + random.nextInt(30);
                for (int i = 0; i < changes; i++) data[random.nextInt(data.length)] = (byte) random.nextInt(256);
                if (round % 5 == 0) data = java.util.Arrays.copyOf(data, random.nextInt(data.length));
                try (HwpDocument doc = HwpDocument.open(data)) {
                    doc.extractText();
                    if (doc.pageCount() > 0) doc.renderPage(0);
                } catch (HwpException e) {
                    // 읽을 수 없는 문서는 이 예외로 알려야 합니다.
                }
            }
        }
    }

    /** 여러 스레드에서 동시에 변환해도 하나씩 변환한 것과 결과가 같아야 합니다. */
    @Test
    public void threadsGiveTheSameResult() throws Exception {
        String[] names = {"sample.hwp", "sample.hwpx", "public/law-form-01.hwp", "public/law-form-02.hwp"};
        ExecutorService pool = Executors.newFixedThreadPool(8);
        try {
            List<Future<byte[]>> results = new ArrayList<>();
            for (int i = 0; i < 40; i++) {
                String name = names[i % names.length];
                results.add(pool.submit(() -> {
                    try (HwpDocument doc = HwpDocument.open(sample(name))) {
                        return doc.renderPage(0);
                    }
                }));
            }
            for (int i = 0; i < results.size(); i++) {
                try (HwpDocument doc = HwpDocument.open(sample(names[i % names.length]))) {
                    assertArrayEquals(names[i % names.length], doc.renderPage(0), results.get(i).get());
                }
            }
        } finally {
            pool.shutdown();
        }
    }
}
