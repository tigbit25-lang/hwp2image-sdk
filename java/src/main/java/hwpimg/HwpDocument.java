// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg;

import hwpimg.api.DocumentExporter;
import hwpimg.api.DocumentLoader;
import hwpimg.api.DocumentRenderer;
import hwpimg.api.ImageExporter;
import hwpimg.api.ImageFormat;
import hwpimg.api.RenderOptions;
import hwpimg.api.TextExtractor;
import hwpimg.api.TextSampleRenderer;
import hwpimg.font.FontManager;
import hwpimg.io.FileUtil;
import hwpimg.model.Document;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;

import java.awt.image.BufferedImage;
import java.io.Closeable;
import java.io.File;

/**
 * 열린 한글 문서 하나(HWP 5.0, HWPX, HWP 3.x). 라이브러리를 쓰는 프로그램은 이 클래스만 알면 됩니다.
 *
 * <pre>
 * try (HwpDocument doc = HwpDocument.open("보고서.hwp")) {
 *     RenderOptions options = new RenderOptions();
 *     options.format = ImageFormat.PNG;
 *     options.dpi = 150;
 *     doc.savePages("결과", "보고서", options);   // 결과/보고서_p1.png, _p2.png ...
 *
 *     options.format = ImageFormat.PDF;
 *     doc.saveAll("결과/보고서.pdf", options);
 * }
 * </pre>
 *
 * <p>모든 메서드는 실패하면 {@link HwpException}만 던집니다. 손상된 문서 때문에 생긴 배열 범위 오류나
 * 메모리 부족도 HwpException으로 바꿔서 알리므로, 쓰는 쪽은 이 예외 하나만 처리하면 됩니다.
 *
 * <p>한 문서를 여러 스레드에서 함께 써도 안전합니다(쪽 그리기는 한 번에 하나씩, 압축은 동시에). 빠르게 하려면
 * 스레드마다 문서를 따로 여세요. 서로 다른 문서는 동시에 변환됩니다.
 */
public final class HwpDocument implements Closeable {
    /** 글꼴은 프로그램 전체가 함께 씁니다. null이면 처음 쓸 때 만듭니다. */
    private static FontManager sharedFonts;
    private static final Object FONT_LOCK = new Object();

    /** 문서 하나를 저장할 때 쓸 스레드 수 (0: 자동). */
    private static volatile int maxThreads = 0;

    private Document document;
    /** 쪽 배치와 그리기 상태. 글꼴 설정이 바뀌면 다시 만듭니다. */
    private DocumentRenderer renderer;
    private FontManager rendererFonts;

    private HwpDocument(Document document) {
        this.document = document;
    }

    // ---- 열기 ----

    /**
     * 파일을 엽니다. 형식(HWP 5.0, HWPX, HWP 3.x)은 확장자가 아니라 내용으로 구분합니다.
     * 암호 문서는 {@link ErrorCode#ENCRYPTED}, 손상 문서는 {@link ErrorCode#CORRUPT_FILE} 오류가 나며 변환하지 않습니다.
     */
    public static HwpDocument open(String path) { return open(path, ""); }

    /** 파일을 엽니다. */
    public static HwpDocument open(File file) {
        require(file != null, "file must not be null");
        return open(file.getPath(), "");
    }

    /**
     * 호환을 위해 남긴 함수로 {@code password}는 쓰지 않습니다. 암호 문서는 풀지 않고 {@link ErrorCode#ENCRYPTED},
     * 손상 문서는 {@link ErrorCode#CORRUPT_FILE} 오류가 납니다.
     */
    public static HwpDocument open(String path, String password) {
        require(path != null && password != null, "path and password must not be null");
        try {
            return new HwpDocument(DocumentLoader.loadFile(path, password));
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /** 메모리에 있는 문서를 엽니다. */
    public static HwpDocument open(byte[] data) { return open(data, ""); }

    /** 호환을 위해 남긴 함수로 암호를 쓰지 않습니다. 암호 문서는 ENCRYPTED, 손상 문서는 CORRUPT_FILE 예외가 납니다. */
    public static HwpDocument open(byte[] data, String password) {
        require(data != null && password != null, "data and password must not be null");
        try {
            // 복사해 두면 호출한 쪽이 나중에 배열을 고쳐도 문서가 달라지지 않습니다.
            return new HwpDocument(DocumentLoader.load(ByteList.wrap(data.clone()), password));
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    // ---- 글꼴 ----

    /**
     * 글꼴(.ttf, .ttc)이 든 폴더를 정합니다. 프로그램 전체에 적용됩니다. 그 폴더에 없는 글꼴은 JAR에
     * 들어 있는 글꼴로 그립니다. 정하지 않거나 빈 문자열을 주면 JAR에 든 글꼴만 씁니다. 컴퓨터에
     * 설치된 글꼴은 찾지 않으므로 Windows와 리눅스에서 같은 결과가 나옵니다.
     */
    public static void setFontDirectory(String directory) {
        require(directory != null, "directory must not be null");
        try {
            FontManager fonts = new FontManager();
            if (!directory.isEmpty()) fonts.addFontDirectory(directory);
            synchronized (FONT_LOCK) {
                sharedFonts = fonts;
            }
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    private static FontManager fonts() {
        synchronized (FONT_LOCK) {
            if (sharedFonts == null) {
                sharedFonts = new FontManager();
            }
            return sharedFonts;
        }
    }

    // ---- 속도 ----

    /**
     * {@link #savePages}와 {@link #saveAll}이 문서 하나에 쓸 스레드 수(0~64). 프로그램 전체에 적용됩니다.
     * 0(기본)은 CPU 수에 맞춰 최대 4개, 1이면 부른 스레드만 씁니다. 여러 문서를 이미 동시에 변환하는
     * 서버라면 1이 알맞습니다. 스레드 수와 관계없이 결과 파일은 같습니다.
     */
    public static void setMaxThreads(int count) {
        require(count >= 0 && count <= DocumentExporter.MAX_THREADS, "count must be 0..64");
        maxThreads = count;
    }

    // ---- 내용 읽기 ----

    /** 쪽 수. 처음 부를 때 쪽 배치를 계산합니다. */
    public synchronized int pageCount() {
        try {
            return renderer().pageCount();
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /** 문서 전체의 글자. 문단마다 줄을 바꾸고 표의 칸은 탭으로 나눕니다. */
    public synchronized String extractText() {
        try {
            requireOpen();
            return TextExtractor.extract(document);
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    // ---- 변환 ----

    /** 한 쪽(0부터)을 기본 설정(PNG, 96 dpi)으로 변환한 파일 내용. */
    public byte[] renderPage(int page) { return renderPage(page, new RenderOptions()); }

    /** 한 쪽(0부터)을 변환한 파일 내용(PNG, JPEG, TIFF, PDF). */
    public byte[] renderPage(int page, RenderOptions options) {
        try {
            RenderOptions o = checked(options);
            Bitmap b;
            synchronized (this) {
                if (o.format == ImageFormat.PDF && o.vectorPdf) {
                    return renderer().renderVectorPdf(page, page, o).toArray();
                }
                b = renderer().renderPage(page, o);
            }
            // 압축은 잠금 밖에서 하므로 여러 스레드에서 부르면 함께 진행됩니다.
            return ImageExporter.encode(b, o).toArray();
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /** 한 쪽(0부터)을 Java 이미지로 그립니다. 화면에 보여 주거나 더 가공할 때 씁니다. */
    public synchronized BufferedImage renderImage(int page, int dpi) {
        try {
            RenderOptions o = new RenderOptions();
            o.dpi = dpi;
            Bitmap b = renderer().renderPage(page, o);
            BufferedImage image = new BufferedImage(b.width(), b.height(), BufferedImage.TYPE_INT_ARGB);
            image.setRGB(0, 0, b.width(), b.height(), b.pixels().a, 0, b.width());
            return image;
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /** 한 쪽(0부터)을 파일로 저장합니다. */
    public void savePage(int page, String outputPath, RenderOptions options) {
        require(outputPath != null, "outputPath must not be null");
        byte[] bytes = renderPage(page, options);
        try {
            FileUtil.writeAll(outputPath, ByteList.wrap(bytes));
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /**
     * 모든 쪽을 파일 하나에 저장합니다. TIFF와 PDF만 됩니다. PDF는 기본이 쪽 그림이고,
     * {@link RenderOptions#vectorPdf}를 켜면 글자를 검색하고 복사할 수 있는 벡터 PDF가 됩니다.
     */
    public synchronized void saveAll(String outputPath, RenderOptions options) {
        require(outputPath != null, "outputPath must not be null");
        try {
            RenderOptions o = checked(options);
            require(o.format == ImageFormat.TIFF || o.format == ImageFormat.PDF,
                    "saveAll writes TIFF or PDF; use savePages for PNG and JPEG");
            FileUtil.writeAll(outputPath, DocumentExporter.exportAll(renderer(), o, maxThreads));
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /**
     * 쪽마다 파일 하나씩 저장합니다: 이름_p1.png, 이름_p2.png ... 폴더가 없으면 만듭니다.
     * TIFF와 PDF는 모든 쪽이 든 파일 하나를 만듭니다. 저장한 파일 경로를 돌려줍니다.
     * 압축을 여러 스레드에서 함께 하므로 쪽마다 {@link #savePage}를 부르는 것보다 빠릅니다.
     */
    public synchronized String[] savePages(String folder, String baseName, RenderOptions options) {
        require(folder != null && baseName != null && !baseName.isEmpty(), "folder and baseName are required");
        RenderOptions o = checked(options);
        File dir = new File(folder);
        if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) {
            throw new HwpException(ErrorCode.IO_ERROR, "Could not create the output folder: " + folder);
        }
        String ext = extensionOf(o.format);
        if (o.format == ImageFormat.TIFF || o.format == ImageFormat.PDF) {
            String one = new File(dir, baseName + ext).getPath();
            saveAll(one, o);
            return new String[] {one};
        }
        String prefix = new File(dir, baseName + "_p").getPath();
        String[] paths = new String[pageCount()];
        for (int i = 0; i < paths.length; i++) paths[i] = prefix + (i + 1) + ext;
        try {
            DocumentExporter.savePages(renderer(), o, prefix, ext, maxThreads);
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
        return paths;
    }

    /** 형식에 맞는 파일 확장자(점 포함). */
    public static String extensionOf(ImageFormat format) {
        switch (format) {
            case JPEG: return ".jpg";
            case TIFF: return ".tif";
            case PDF: return ".pdf";
            default: return ".png";
        }
    }

    /**
     * 글꼴 확인용: 글자를 주어진 글꼴로 그린 그림 파일을 만듭니다. 줄은 "\n"으로 나눕니다.
     */
    public static byte[] renderText(String text, String fontName, double sizePt, boolean bold, boolean italic,
            RenderOptions options) {
        require(text != null, "text must not be null");
        try {
            RenderOptions o = checked(options);
            Bitmap b = TextSampleRenderer.render(fonts(), text, fontName == null ? "" : fontName, sizePt, bold,
                    italic, o);
            return ImageExporter.encode(b, o).toArray();
        } catch (Throwable t) {
            throw HwpException.of(t);
        }
    }

    /** 문서를 닫고 메모리를 놓아 줍니다. 닫은 뒤에 쓰면 오류가 납니다. */
    @Override
    public synchronized void close() {
        document = null;
        renderer = null;
        rendererFonts = null;
    }

    // ---- 내부 ----

    /** 지금 글꼴 설정에 맞는 그리기 상태. 이 객체의 잠금을 쥔 채로 불러야 합니다. */
    private DocumentRenderer renderer() {
        requireOpen();
        FontManager current = fonts();
        if (renderer == null || rendererFonts != current) {
            rendererFonts = current;
            renderer = new DocumentRenderer(document, current);
        }
        return renderer;
    }

    private void requireOpen() { require(document != null, "The document is closed"); }

    private static RenderOptions checked(RenderOptions options) {
        RenderOptions o = options == null ? new RenderOptions() : options.copy();
        require(o.format != null, "options.format must not be null");
        o.validate();
        return o;
    }

    private static void require(boolean condition, String message) {
        if (!condition) throw new HwpException(ErrorCode.INVALID_ARGUMENT, message);
    }
}
