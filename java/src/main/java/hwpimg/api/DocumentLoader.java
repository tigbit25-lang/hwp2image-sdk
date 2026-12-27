// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.hwp.HwpParser;
import hwpimg.hwp3.Hwp3Parser;
import hwpimg.hwpx.HwpxParser;
import hwpimg.io.CfbReader;
import hwpimg.io.FileUtil;
import hwpimg.model.Document;
import hwpimg.util.ByteList;

/**
 * [한글] 파일/메모리에서 문서 형식(HWP 5.0, HWPX, HWP 3.x)을 내용으로 판별해 알맞은 파서로 읽는다. 암호 문서는 암호로 푼다.
 *
 * Detects the input format (HWP 5.0 or HWPX) and runs the matching parser.
 */
public final class DocumentLoader {
    private static final String HEX = "0123456789ABCDEF";

    /**
     * `password` is kept for API compatibility and not used: password-protected documents are never
     * decrypted and always report Encrypted. Damaged documents report CorruptFile.
     * [한글] 암호가 걸린 문서는 암호를 받아도 풀지 않고 암호 오류(Encrypted)만 낸다. 손상된 문서(읽을 수 있는
     * 부분만 남기고 나머지를 건너뛴 문서)는 변환하지 않고 손상 오류(CorruptFile)를 낸다. 배포용 문서는 그대로 읽는다.
     */
    private static Document rejectDamaged(Document doc) {
        if (doc != null && doc.damaged) throw new HwpException(ErrorCode.CORRUPT_FILE, "The document is damaged");
        return doc;
    }

    /**
     * [한글] 문단 모양의 "문단 앞에서 항상 쪽 나눔"(속성 19번 비트, HWPX pageBreakBefore)이 켜진 본문 문단은 쪽 나누기를
     * 넣은 문단과 같이 새 쪽에서 시작한다. 표 칸이나 글상자 안의 문단에는 쓰지 않는다 (37787 문서의 한컴 2024 PDF).
     * Body paragraphs whose shape asks for a page break before them start a page like a paragraph with a page break.
     */
    public static Document applyBreakBefore(Document doc) {
        if (doc == null) return doc;
        java.util.ArrayList<hwpimg.model.ParaShape> shapes = doc.docInfo.paraShapes;
        for (hwpimg.model.Section section : doc.sections) {
            for (hwpimg.model.Paragraph para : section.paragraphs) {
                if (para.paraShapeId < 0 || para.paraShapeId >= shapes.size()) continue;
                if ((shapes.get(para.paraShapeId).attr1 & (1L << 19)) != 0) para.breakType |= 4;
            }
        }
        return doc;
    }

    public static Document load(ByteList data, String password) {
        if (CfbReader.isCfb(data)) {
            return applyBreakBefore(rejectDamaged(HwpParser.parse(data, "")));
        }
        if (HwpxParser.isHwpx(data)) {
            return applyBreakBefore(rejectDamaged(HwpxParser.parse(data, "")));
        }
        if (Hwp3Parser.isHwp3(data)) {
            return applyBreakBefore(rejectDamaged(Hwp3Parser.parse(data, "")));
        }
        // [한글] 어떤 형식에도 맞지 않으면, 실제로 읽은 크기와 앞 8바이트를 오류에 함께 적는다.
        // 정상 파일이 가끔 이 오류를 낸다는 보고가 있어, 그때 무엇을 읽었는지 알 수 있게 한다.
        StringBuilder head = new StringBuilder();
        for (int i = 0; i < data.size() && i < 8; ++i) {
            if (i > 0) {
                head.append(' ');
            }
            head.append(HEX.charAt(data.get(i) >> 4));
            head.append(HEX.charAt(data.get(i) & 0xF));
        }
        throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT,
                "Input is not an HWP 5.0, HWPX or HWP 3.x document (read " + String.valueOf(data.size())
                + " bytes, starting " + (head.length() == 0 ? "-" : head.toString()) + ")");
    }

    // 읽은 내용이 비었거나 앞부분이 전부 0이면 파일을 아직 제대로 읽지 못한 것으로 본다
    // (백신 검사·복사 중·클라우드 파일 내려받기 중 등).
    private static boolean looksUnread(ByteList data) {
        int n = Math.min(data.size(), 4096);
        for (int i = 0; i < n; ++i) {
            if (data.get(i) != 0) return false;
        }
        return true;
    }

    public static Document loadFile(String utf8Path, String password) {
        // 처음 여는 순간 다른 프로그램(백신 검사 등)이 파일을 붙잡고 있으면 내용이 덜 읽혀
        // "지원하지 않는 형식"으로 잘못 보고될 수 있다. 형식·손상 오류가 나면 잠깐 기다렸다
        // 다시 읽어 보고, 내용이 바뀌었으면 한 번 더 해석한다. 내용이 그대로면 원래 오류를 낸다.
        ByteList data = FileUtil.readAll(utf8Path);
        for (int attempt = 0; ; ++attempt) {
            try {
                if (looksUnread(data)) {
                    throw new HwpException(ErrorCode.IO_ERROR, "File content could not be read yet: " + utf8Path);
                }
                return load(data, password);
            } catch (RuntimeException error) {
                HwpException e = HwpException.of(error);
                boolean retryable = e.code() == ErrorCode.UNSUPPORTED_FORMAT || e.code() == ErrorCode.CORRUPT_FILE
                        || e.code() == ErrorCode.IO_ERROR;
                if (!retryable || attempt >= 2) {
                    throw error;
                }
                FileUtil.sleep(200 * (attempt + 1));
                ByteList again = FileUtil.readAll(utf8Path);
                if (again.equals(data) && !looksUnread(data)) {
                    throw error;
                }
                data = again;
            }
        }
    }

    private DocumentLoader() {}
}
