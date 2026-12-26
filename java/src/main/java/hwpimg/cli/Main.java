// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.cli;

import hwpimg.HwpDocument;
import hwpimg.HwpException;
import hwpimg.api.ImageFormat;
import hwpimg.api.RenderOptions;

import java.io.File;
import java.io.FileDescriptor;
import java.io.FileOutputStream;
import java.io.PrintStream;
import java.nio.charset.Charset;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * 명령줄 도구. JAR를 그대로 실행하면 이 클래스가 돕니다.
 *
 * <pre>
 * java -jar hwp2image.jar 문서.hwp                         문서와 같은 폴더에 PNG
 * java -jar hwp2image.jar *.hwpx --format pdf --out 결과   결과 폴더에 PDF
 * </pre>
 */
public final class Main {
    private static final String USAGE = ""
            + "사용법: java -jar hwp2image.jar <파일.hwp|파일.hwpx> [...] [옵션]\n"
            + "  --format png|jpg|tif|pdf|txt   결과 형식 (기본 png)\n"
            + "  --vector                       PDF를 글자 검색이 되는 벡터 PDF로 (기본은 쪽 그림 PDF)\n"
            + "  --out <폴더>                   결과 폴더 (기본은 문서가 있는 폴더)\n"
            + "  --dpi <1-1200>                 해상도 (기본 96)\n"
            + "  --quality <1-100>              JPEG 품질 (기본 90)\n"
            + "  --page <번호>                  한 쪽만 (1부터)\n"
            + "  --password <암호>              암호 문서의 암호\n"
            + "  --fonts <폴더>                 글꼴 폴더 (없는 글꼴은 JAR에 든 글꼴로)\n"
            + "  --info                         변환하지 않고 쪽 수만 보기\n"
            + "  --encoding <이름>              화면 출력 인코딩 (예: utf-8, ms949). 환경 변수 HWP2IMAGE_ENCODING 도 같음";

    private Main() {}

    public static void main(String[] args) {
        System.exit(run(args));
    }

    /** 끝난 상태 번호: 0 모두 성공, 1 변환하지 못한 파일이 있음, 2 잘못된 옵션. */
    static int run(String[] args) {
        String forced = encodingOption(args);
        PrintStream out = console(FileDescriptor.out, forced);
        PrintStream err = console(FileDescriptor.err, forced);
        List<String> files = new ArrayList<>();
        RenderOptions options = new RenderOptions();
        String format = "png";
        String outDir = null;
        String password = "";
        int page = 0;
        boolean info = false;
        try {
            for (int i = 0; i < args.length; i++) {
                String a = args[i];
                switch (a) {
                    case "--format": format = value(args, ++i).toLowerCase(Locale.ROOT); break;
                    case "--vector": options.vectorPdf = true; break;
                    case "--out": outDir = value(args, ++i); break;
                    case "--dpi": options.dpi = number(args, ++i); break;
                    case "--quality": options.jpegQuality = number(args, ++i); break;
                    case "--page":
                        page = number(args, ++i);
                        if (page < 1) throw new IllegalArgumentException("쪽 번호는 1부터입니다: " + page);
                        break;
                    case "--password": password = value(args, ++i); break;
                    case "--fonts": HwpDocument.setFontDirectory(value(args, ++i)); break;
                    case "--builtin-fonts": break; // 예전 옵션. 기본이 내장 글꼴이라 할 일이 없습니다.
                    case "--info": info = true; break;
                    case "--encoding": value(args, ++i); break; // 출력 스트림을 만들 때 이미 읽었다
                    case "-h":
                    case "--help": out.println(USAGE); return 0;
                    default:
                        if (a.startsWith("--")) throw new IllegalArgumentException("모르는 옵션입니다: " + a);
                        files.add(a);
                }
            }
            if (files.isEmpty()) throw new IllegalArgumentException("변환할 파일을 적어 주세요.");
            switch (format) {
                case "png": case "txt": options.format = ImageFormat.PNG; break;
                case "jpg": case "jpeg": options.format = ImageFormat.JPEG; break;
                case "tif": case "tiff": options.format = ImageFormat.TIFF; break;
                case "pdf": options.format = ImageFormat.PDF; break;
                default: throw new IllegalArgumentException("모르는 형식입니다: " + format);
            }
            options.validate();
        } catch (IllegalArgumentException | HwpException e) {
            err.println(e.getMessage());
            err.println(USAGE);
            return 2;
        }

        int failed = 0;
        for (String file : files) {
            try (HwpDocument doc = HwpDocument.open(file, password)) {
                convert(doc, new File(file), outDir, format, options, page, info, out);
            } catch (HwpException e) {
                // 한 파일이 실패해도 나머지는 계속 변환합니다.
                failed++;
                err.println(file + ": 실패 (" + e.code() + ") " + e.getMessage());
            }
        }
        return failed == 0 ? 0 : 1;
    }

    private static void convert(HwpDocument doc, File file, String outDir, String format, RenderOptions options,
            int page, boolean info, PrintStream out) {
        if (info) {
            out.println(file + ": " + doc.pageCount() + "쪽");
            return;
        }
        File parent = outDir != null ? new File(outDir) : file.getAbsoluteFile().getParentFile();
        if (!parent.isDirectory()) parent.mkdirs();
        String name = file.getName();
        int dot = name.lastIndexOf('.');
        String base = dot > 0 ? name.substring(0, dot) : name;
        if (format.equals("txt")) {
            String path = new File(parent, base + ".txt").getPath();
            hwpimg.io.FileUtil.writeAll(path, hwpimg.util.ByteList.utf8Bytes(doc.extractText()));
            out.println(path);
        } else if (page > 0) {
            String path = new File(parent, base + "_p" + page + HwpDocument.extensionOf(options.format)).getPath();
            doc.savePage(page - 1, path, options);
            out.println(path);
        } else {
            for (String path : doc.savePages(parent.getPath(), base, options)) out.println(path);
        }
    }

    private static String value(String[] args, int i) {
        if (i >= args.length) throw new IllegalArgumentException(args[i - 1] + " 뒤에 값이 필요합니다.");
        return args[i];
    }

    private static int number(String[] args, int i) {
        String s = value(args, i);
        try {
            return Integer.parseInt(s);
        } catch (NumberFormatException e) {
            throw new IllegalArgumentException(args[i - 1] + "에는 숫자를 적어 주세요: " + s);
        }
    }

    /** 콘솔 글자 집합에 맞춘 출력. Windows 명령 창에서도 한글이 깨지지 않게 합니다. */
    /**
     * 사용자가 고른 출력 인코딩: --encoding 옵션, 없으면 환경 변수 HWP2IMAGE_ENCODING. 없거나 모르는 이름이면 null.
     * Java 판과 콘솔에 따라 콘솔 인코딩을 알 수 없을 때(예: UTF-8 콘솔인데 Java 가 MS949 로 알려 줌) 직접 고른다.
     */
    static String encodingOption(String[] args) {
        String name = null;
        for (int i = 0; i + 1 < args.length; i++) {
            if (args[i].equals("--encoding")) name = args[i + 1];
        }
        if (name == null) name = System.getenv("HWP2IMAGE_ENCODING");
        if (name == null || name.isEmpty()) return null;
        try {
            return Charset.forName(name.equalsIgnoreCase("cp65001") ? "UTF-8" : name).name();
        } catch (IllegalArgumentException e) {
            return null;
        }
    }

    private static PrintStream console(FileDescriptor fd, String forced) {
        try {
            String name = forced != null ? forced : consoleCharset(fd == FileDescriptor.err ? "stderr" : "stdout").name();
            return new PrintStream(new FileOutputStream(fd), true, name);
        } catch (java.io.UnsupportedEncodingException e) {
            return new PrintStream(new FileOutputStream(fd), true);
        }
    }

    /**
     * 콘솔 글자 인코딩. 오류 출력은 stderr 의 인코딩을 따로 본다(stdout 만 돌려 받은 경우에도 맞게).
     * Windows 콘솔이 UTF-8(코드 페이지 65001)이면 Java 8~17 은 "cp65001" 을 알려 주는데, 이 이름을 모르는
     * Java 에서는 기본 인코딩(MS949)으로 떨어져 한국어가 깨지므로 UTF-8 로 바꿔 읽는다.
     */
    static java.nio.charset.Charset consoleCharset(String stream) {
        String[] keys = {stream + ".encoding", "sun." + stream + ".encoding", "sun.jnu.encoding"};
        for (String key : keys) {
            String name = System.getProperty(key);
            if (name == null || name.isEmpty()) continue;
            if (name.equalsIgnoreCase("cp65001") || name.equals("65001")) return java.nio.charset.StandardCharsets.UTF_8;
            try {
                return Charset.forName(name);
            } catch (IllegalArgumentException e) {
                // 모르는 이름이면 다음 후보로
            }
        }
        return Charset.defaultCharset();
    }
}
