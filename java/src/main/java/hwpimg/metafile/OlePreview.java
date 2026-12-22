// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.io.CfbReader;
import hwpimg.util.ByteList;

import java.util.ArrayList;

/**
 * [한글] OLE 개체(차트 등)의 미리보기 그림을 꺼낸다.
 *
 * Finds the picture an embedded OLE object (chart, spreadsheet ...) keeps for
 * display: the cached presentation in "\x02OlePres000" (a WMF, an EMF or a DIB),
 * or an image file wrapped in "\x01Ole10Native".
 */
public final class OlePreview {
    private static int le32(ByteList d, int o) {
        if (o + 4 > d.size()) return 0;
        return d.get(o) | (d.get(o + 1) << 8) | (d.get(o + 2) << 16) | (d.get(o + 3) << 24);
    }

    private static ByteList unwrap(ByteList data) {
        if (CfbReader.isCfb(data)) return data.copy();
        if (data.size() > 8) {
            ByteList rest = data.sub(4, data.size());
            if (CfbReader.isCfb(rest)) return rest;
        }
        return new ByteList();
    }

    private static ByteList tail(ByteList d, int from) {
        if (from >= d.size()) return new ByteList();
        return d.sub(from, d.size());
    }

    // Presentation stream: clipboard format, target device, aspect, lindex, advf, reserved, width, height, size, data.
    private static ByteList presentation(ByteList s) {
        if (s.size() < 40) return new ByteList();
        int o = 0;
        int marker = le32(s, 0);
        int format = 0;
        if (marker == 0xFFFFFFFF || marker == 0xFFFFFFFE) {
            format = le32(s, 4);
            o = 8;
        } else {
            // Registered format name of `marker` bytes.
            if (Integer.compareUnsigned(marker, 256) > 0) return new ByteList();
            o = 4 + marker;
        }
        int td = le32(s, o);
        if (Integer.compareUnsigned(td, 4) < 0 || td > s.size()) return new ByteList();
        o += td; // target device (its size counts itself)
        o += 4 * 4; // aspect, lindex, advf, reserved
        o += 8; // width, height (HIMETRIC)
        int size = le32(s, o);
        o += 4;
        if (o >= s.size()) return new ByteList();
        ByteList data = tail(s, o);
        if (Integer.compareUnsigned(size, 0) > 0 && size < data.size()) {
            data.resize(size);
        }
        // 등록 이름 형식("PNG" 등)으로 저장된 그림 파일 미리보기 (새 버전 한글의 차트 등).
        if (data.size() > 8) {
            boolean png = data.get(0) == 0x89 && data.get(1) == 'P' && data.get(2) == 'N' && data.get(3) == 'G';
            boolean jpg = data.get(0) == 0xFF && data.get(1) == 0xD8 && data.get(2) == 0xFF;
            boolean gif = data.get(0) == 'G' && data.get(1) == 'I' && data.get(2) == 'F' && data.get(3) == '8';
            if (png || jpg || gif) return data;
        }
        if (format == 3 || format == 14 || format == 8 || format == 2 || format == 0) {
            if (WmfPlayer.isWmf(data) || EmfPlayer.isEmf(data)) return data;
            if (format == 8 && data.size() > 40 && Integer.compareUnsigned(le32(data, 0), 12) >= 0
                    && Integer.compareUnsigned(le32(data, 0), 124) <= 0) {
                return data;
            }
        }
        return new ByteList();
    }

    // Image file signatures inside a native data stream.
    private static ByteList embeddedImage(ByteList s) {
        for (int i = 0; i + 8 < s.size() && i < 4096; i++) {
            boolean png = s.get(i) == 0x89 && s.get(i + 1) == 'P' && s.get(i + 2) == 'N' && s.get(i + 3) == 'G';
            boolean jpg = s.get(i) == 0xFF && s.get(i + 1) == 0xD8 && s.get(i + 2) == 0xFF;
            boolean gif = s.get(i) == 'G' && s.get(i + 1) == 'I' && s.get(i + 2) == 'F' && s.get(i + 3) == '8';
            if (png || jpg || gif) return tail(s, i);
        }
        return new ByteList();
    }

    /** True when `data` is an OLE compound file (optionally after a 4-byte length). */
    // namespace
    public static boolean isOle(ByteList data) { return !unwrap(data).isEmpty(); }

    /** The preview: WMF (with metafile header), EMF, packed DIB or image file bytes. Empty when none. */
    public static ByteList extract(ByteList data) {
        ByteList cfbData = unwrap(data);
        if (cfbData.isEmpty()) return new ByteList();
        try {
            CfbReader cfb = new CfbReader(cfbData);
            ArrayList<String> paths = cfb.streamPaths();
            // Presentation streams, lowest number first.
            for (int i = 0; i < 1000; i++) {
                String name = "\u0002OlePres" + (i < 10 ? "00" : i < 100 ? "0" : "") + String.valueOf(i);
                if (!cfb.hasStream(name)) {
                    if (i > 2) break;
                    continue;
                }
                ByteList pic = presentation(cfb.readStream(name));
                if (!pic.isEmpty()) return pic;
            }
            if (cfb.hasStream("\u0001Ole10Native")) {
                ByteList img = embeddedImage(cfb.readStream("\u0001Ole10Native"));
                if (!img.isEmpty()) return img;
            }
            // Some writers store the metafile itself as a stream.
            for (String p : paths) {
                ByteList s = cfb.readStream(p);
                if (EmfPlayer.isEmf(s) || WmfPlayer.isWmf(s)) return s;
            }
        } catch (RuntimeException e) {
            return new ByteList();
        }
        return new ByteList();
    }

    private OlePreview() {}
}
