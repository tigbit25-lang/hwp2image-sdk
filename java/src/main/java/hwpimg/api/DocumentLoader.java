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
 * Detects the input format (HWP 5.0 or HWPX) and runs the matching parser.
 */
public final class DocumentLoader {
    /** `password` (UTF-8) opens password-protected documents; it is ignored for others. */
    public static Document load(ByteList data, String password) {
        if (CfbReader.isCfb(data)) {
            return HwpParser.parse(data, password);
        }
        if (HwpxParser.isHwpx(data)) {
            return HwpxParser.parse(data, password);
        }
        if (Hwp3Parser.isHwp3(data)) {
            return Hwp3Parser.parse(data, password);
        }
        throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Input is not an HWP 5.0, HWPX or HWP 3.x document");
    }

    public static Document loadFile(String utf8Path, String password) {
        return load(FileUtil.readAll(utf8Path), password);
    }

    private DocumentLoader() {}
}
