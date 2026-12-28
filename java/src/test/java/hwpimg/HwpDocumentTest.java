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

    private static String sample(String name) { return SAMPLES.resolve(name).toString(); }

    /** sample.hwpx 의 한 부분만 바꾼 패키지를 만듭니다 (시험용, 압축 없이 저장). */
    private static byte[] hwpxWithPart(String part, byte[] content) throws Exception {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        try (java.util.zip.ZipInputStream in = new java.util.zip.ZipInputStream(Files.newInputStream(SAMPLES.resolve("sample.hwpx")));
             java.util.zip.ZipOutputStream zip = new java.util.zip.ZipOutputStream(out)) {
            java.util.zip.ZipEntry e;
            while ((e = in.getNextEntry()) != null) {
                java.io.ByteArrayOutputStream buf = new java.io.ByteArrayOutputStream();
                byte[] b = new byte[8192];
                for (int n; (n = in.read(b)) > 0;) buf.write(b, 0, n);
                byte[] data = e.getName().equals(part) ? content : buf.toByteArray();
                zip.putNextEntry(new java.util.zip.ZipEntry(e.getName()));
                zip.write(data);
                zip.closeEntry();
            }
        }
        return out.toByteArray();
    }

    /** HWPX 의 단 나누기 문단이 단 정의를 품으면 다단 나누기, 아니면 단 나누기이고, 크기 고정(protect)도 읽습니다. */
    @Test
    public void hwpxColumnBreakWithColumnsStartsColumnRegion() throws Exception {
        String raw;
        try (java.util.zip.ZipFile z = new java.util.zip.ZipFile(SAMPLES.resolve("sample.hwpx").toFile())) {
            java.io.InputStream in = z.getInputStream(z.getEntry("Contents/section0.xml"));
            java.io.ByteArrayOutputStream buf = new java.io.ByteArrayOutputStream();
            byte[] b = new byte[8192];
            for (int n; (n = in.read(b)) > 0;) buf.write(b, 0, n);
            raw = new String(buf.toByteArray(), StandardCharsets.UTF_8);
        }
        for (boolean zone : new boolean[] {false, true}) {
            int para = raw.indexOf("<hp:p id=\"1\"");
            int flag = raw.indexOf("columnBreak=\"0\"", para);
            int text = raw.indexOf("<hp:t>", para);
            assertTrue(para >= 0 && flag > para && text > flag);
            String xml = raw.substring(0, flag) + "columnBreak=\"1\"" + raw.substring(flag + 15, text)
                    + (zone ? "<hp:ctrl><hp:colPr id=\"\" type=\"NEWSPAPER\" layout=\"LEFT\" colCount=\"2\" sameSz=\"1\" sameGap=\"1000\"/></hp:ctrl>" : "")
                    + "<hp:checkBtn caption=\"A\" value=\"UNCHECKED\"><hp:sz width=\"1250\" height=\"1250\" protect=\"1\"/>"
                    + "<hp:pos treatAsChar=\"1\"/></hp:checkBtn>" + raw.substring(text);
            hwpimg.util.ByteList data = new hwpimg.util.ByteList();
            for (byte b : hwpxWithPart("Contents/section0.xml", xml.getBytes(StandardCharsets.UTF_8))) data.add(b);
            hwpimg.model.Paragraph p = hwpimg.api.DocumentLoader.load(data, "").sections.get(0).paragraphs.get(1);
            assertEquals(zone ? 0x2 : 0x8, p.breakType & 0xE);
            boolean fixed = false;
            for (hwpimg.model.Control c : p.controls) {
                hwpimg.model.ObjectPlacement pl = hwpimg.render.LineLayout.placementOf(c);
                fixed = fixed || (pl != null && pl.sizeProtected());
            }
            assertTrue(fixed);
        }
    }

    /** 칸 줄 위치가 쪽에서 잰 값인 표는 저장된 줄을 버리고, 한 칸이라도 칸에서 잰 값이면 그대로 둡니다. */
    @Test
    public void hwpxTableLinesInPageCoordinatesAreDropped() throws Exception {
        String raw;
        try (java.util.zip.ZipFile z = new java.util.zip.ZipFile(SAMPLES.resolve("sample.hwpx").toFile())) {
            java.io.InputStream in = z.getInputStream(z.getEntry("Contents/section0.xml"));
            java.io.ByteArrayOutputStream buf = new java.io.ByteArrayOutputStream();
            byte[] b = new byte[8192];
            for (int n; (n = in.read(b)) > 0;) buf.write(b, 0, n);
            raw = new String(buf.toByteArray(), StandardCharsets.UTF_8);
        }
        int text = raw.indexOf("<hp:t>", raw.indexOf("<hp:p id=\"1\""));
        assertTrue(text > 0);
        for (boolean paged : new boolean[] {false, true}) {
            StringBuilder table = new StringBuilder("<hp:tbl rowCnt=\"1\" colCnt=\"2\"><hp:sz width=\"8000\" height=\"2000\"/><hp:pos treatAsChar=\"1\"/><hp:tr>");
            for (int col = 0; col < 2; col++) {
                boolean inCell = !paged && col == 1;
                table.append("<hp:tc><hp:subList><hp:p><hp:run><hp:t>a</hp:t></hp:run><hp:linesegarray><hp:lineseg textpos=\"0\" vertpos=\"")
                        .append(inCell ? 0 : 9000).append("\" vertsize=\"1000\" textheight=\"1000\" baseline=\"850\" spacing=\"0\" horzpos=\"")
                        .append(inCell ? 0 : 7000).append("\" horzsize=\"3000\"/></hp:linesegarray></hp:p></hp:subList><hp:cellAddr colAddr=\"")
                        .append(col).append("\" rowAddr=\"0\"/><hp:cellSz width=\"4000\" height=\"2000\"/></hp:tc>");
            }
            String xml = raw.substring(0, text) + table + "</hp:tr></hp:tbl>" + raw.substring(text);
            hwpimg.util.ByteList data = new hwpimg.util.ByteList();
            for (byte b : hwpxWithPart("Contents/section0.xml", xml.getBytes(StandardCharsets.UTF_8))) data.add(b);
            int lists = 0;
            int lines = 0;
            for (hwpimg.model.Control c : hwpimg.api.DocumentLoader.load(data, "").sections.get(0).paragraphs.get(1).controls) {
                for (List<hwpimg.model.Paragraph> list : c.lists) {
                    lists++;
                    for (hwpimg.model.Paragraph p : list) lines += p.lineSegs.size();
                }
            }
            assertEquals(2, lists);
            assertEquals(paged ? 0 : 2, lines);
        }
    }

    private static ErrorCode codeOf(byte[] data, String password) {
        try (HwpDocument doc = HwpDocument.open(data, password)) {
            return ErrorCode.OK;
        } catch (HwpException e) {
            return e.code();
        }
    }

    /** 암호 문서는 암호를 주어도 풀지 않고(ENCRYPTED), 손상 문서는 일부만 변환하지 않고 CORRUPT_FILE 을 냅니다. */
    @Test
    public void encryptedAndDamagedDocumentsAreRejected() throws Exception {
        String zero16 = "AAAAAAAAAAAAAAAAAAAAAA==";
        String zero32 = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=";
        String manifest = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><odf:manifest xmlns:odf=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\">"
                + "<odf:file-entry odf:full-path=\"Contents/section0.xml\" odf:media-type=\"application/xml\">"
                + "<odf:encryption-data odf:checksum-type=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0#sha256-1k\" odf:checksum=\"" + zero32 + "\">"
                + "<odf:algorithm odf:algorithm-name=\"http://www.w3.org/2001/04/xmlenc#aes256-cbc\" odf:initialisation-vector=\"" + zero16 + "\"/>"
                + "<odf:start-key-generation odf:start-key-generation-name=\"http://www.w3.org/2000/09/xmldsig#sha256\" odf:key-size=\"32\"/>"
                + "<odf:key-derivation odf:key-derivation-name=\"PBKDF2\" odf:key-size=\"32\" odf:iteration-count=\"1024\" odf:salt=\"" + zero16 + "\"/>"
                + "</odf:encryption-data></odf:file-entry></odf:manifest>";
        byte[] locked = hwpxWithPart("META-INF/manifest.xml", manifest.getBytes(StandardCharsets.UTF_8));
        assertEquals(ErrorCode.ENCRYPTED, codeOf(locked, ""));
        assertEquals(ErrorCode.ENCRYPTED, codeOf(locked, "secret"));
        byte[] section;
        try (java.util.zip.ZipFile z = new java.util.zip.ZipFile(SAMPLES.resolve("sample.hwpx").toFile())) {
            java.io.InputStream in = z.getInputStream(z.getEntry("Contents/section0.xml"));
            java.io.ByteArrayOutputStream buf = new java.io.ByteArrayOutputStream();
            byte[] b = new byte[8192];
            for (int n; (n = in.read(b)) > 0;) buf.write(b, 0, n);
            section = buf.toByteArray();
        }
        byte[] cut = java.util.Arrays.copyOf(section, section.length / 2);
        assertEquals(ErrorCode.CORRUPT_FILE, codeOf(hwpxWithPart("Contents/section0.xml", cut), ""));
        assertEquals(ErrorCode.OK, codeOf(Files.readAllBytes(SAMPLES.resolve("sample.hwpx")), ""));
        // HWP(CFB): 끝에 몇 바이트(줄바꿈)가 덧붙은 정상 문서는 열리고, 끝이 잘린 문서와 FileHeader 서명이
        // 덮어써진 문서는 손상 오류를 냅니다.
        byte[] hwp = Files.readAllBytes(SAMPLES.resolve("sample.hwp"));
        byte[] trailing = java.util.Arrays.copyOf(hwp, hwp.length + 2);
        trailing[hwp.length] = '\r';
        trailing[hwp.length + 1] = '\n';
        assertEquals(ErrorCode.OK, codeOf(trailing, ""));
        assertEquals(ErrorCode.CORRUPT_FILE, codeOf(java.util.Arrays.copyOf(hwp, hwp.length - 700), ""));
        byte[] sig = "HWP Document File".getBytes(StandardCharsets.US_ASCII);
        int at = -1;
        for (int i = 0; at < 0 && i + sig.length <= hwp.length; i++) {
            if (java.util.Arrays.equals(java.util.Arrays.copyOfRange(hwp, i, i + sig.length), sig)) at = i;
        }
        assertTrue(at >= 0);
        byte[] brokenHeader = hwp.clone();
        java.util.Arrays.fill(brokenHeader, at, at + sig.length, (byte) 0xFF);
        assertEquals(ErrorCode.CORRUPT_FILE, codeOf(brokenHeader, ""));
    }

    /** 스레드 수가 달라도 저장 결과가 같고, 도중의 오류는 HwpException으로 전해집니다. */
    @Test
    public void threadCountDoesNotChangeTheFiles() throws Exception {
        RenderOptions o = new RenderOptions();
        o.dpi = 60;
        try (HwpDocument doc = HwpDocument.open(sample("sample.hwpx"))) {
            for (ImageFormat format : ImageFormat.values()) {
                o.format = format;
                HwpDocument.setMaxThreads(1);
                String[] one = doc.savePages(folder.newFolder().getPath(), "one", o);
                HwpDocument.setMaxThreads(3);
                String[] many = doc.savePages(folder.newFolder().getPath(), "many", o);
                assertEquals(one.length, many.length);
                for (int i = 0; i < one.length; i++) {
                    assertArrayEquals(Files.readAllBytes(Paths.get(one[i])), Files.readAllBytes(Paths.get(many[i])));
                }
            }
            // 두 번째 쪽 파일 자리에 폴더가 있으면 쓸 수 없습니다.
            o.format = ImageFormat.PNG;
            File blocked = folder.newFolder();
            assertTrue(new File(blocked, "x_p2.png").mkdir());
            try {
                doc.savePages(blocked.getPath(), "x", o);
                fail("expected an I/O error");
            } catch (HwpException e) {
                assertEquals(ErrorCode.IO_ERROR, e.code());
            }
        } finally {
            HwpDocument.setMaxThreads(0);
        }
        try {
            HwpDocument.setMaxThreads(65);
            fail("expected an argument error");
        } catch (HwpException e) {
            assertEquals(ErrorCode.INVALID_ARGUMENT, e.code());
        }
    }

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
