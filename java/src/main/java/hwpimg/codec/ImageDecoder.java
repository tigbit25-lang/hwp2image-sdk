// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;

/**
 * [한글] 그림 형식을 내용으로 판별해 알맞은 디코더로 읽는다.
 *
 * Picks the decoder from the file signature: PNG, JPEG, GIF, TIFF, PCX or BMP/DIB.
 */
public final class ImageDecoder {
    /** True when the data looks like a supported raster format. */
    public static boolean canDecode(ByteList d) {
        return PngDecoder.isPng(d) || JpegDecoder.isJpeg(d) || GifDecoder.isGif(d) || TiffDecoder.isTiff(d)
                || PcxDecoder.isPcx(d) || BmpDecoder.isBmp(d);
    }

    /** Throws HwpException(UnsupportedFormat) for other formats (WMF, EMF, ...). */
    public static Bitmap decode(ByteList d) {
        if (PngDecoder.isPng(d)) return PngDecoder.decode(d);
        if (JpegDecoder.isJpeg(d)) return JpegDecoder.decode(d);
        if (GifDecoder.isGif(d)) return GifDecoder.decode(d);
        if (TiffDecoder.isTiff(d)) return TiffDecoder.decode(d);
        if (PcxDecoder.isPcx(d)) return PcxDecoder.decode(d);
        if (BmpDecoder.isBmp(d)) return BmpDecoder.decode(d);
        throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Unsupported image format");
    }

    private ImageDecoder() {}
}
