// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;

namespace HwpImage
{
    /// <summary>Error codes returned by hwpimg.dll. Values match HWPIMG_E_* in hwpimg.h. <para>hwpimg.dll 오류 코드 (hwpimg.h 의 HWPIMG_E_* 와 같은 값).</para></summary>
    public enum ErrorCode
    {
        Ok = 0,
        InvalidArgument = 1,
        IoError = 2,
        UnsupportedFormat = 3,
        CorruptFile = 4,
        /// <summary>The document is password protected: open it with a password. <para>암호가 걸린 문서: 암호와 함께 여세요.</para></summary>
        Encrypted = 5,
        Unsupported = 6,
        PageOutOfRange = 7,
        /// <summary>The password given to HwpDocument.Open does not match the document. <para>암호가 맞지 않습니다.</para></summary>
        WrongPassword = 8,
        Internal = 99
    }

    /// <summary>Output file format. <para>출력 형식.</para></summary>
    public enum ImageFormat
    {
        Png = 0,
        Jpeg = 1,
        Tiff = 2,
        Pdf = 3
    }

    /// <summary>TIFF compression scheme. <para>TIFF 압축 방식.</para></summary>
    public enum TiffCompression
    {
        None = 0,
        Lzw = 1,
        PackBits = 2
    }

    /// <summary>Thrown when the native library reports an error. <para>네이티브 라이브러리가 오류를 알리면 나는 예외. 프로그램을 멈추지 않고 이 예외로 받습니다.</para></summary>
    [Serializable]
    public class HwpImageException : Exception
    {
        public HwpImageException(ErrorCode code, string message) : base(message)
        {
            Code = code;
        }

        /// <summary>The native error code. <para>오류 코드.</para></summary>
        public ErrorCode Code { get; private set; }
    }

    /// <summary>Options for rendering pages. <para>쪽 변환 옵션.</para></summary>
    public sealed class RenderOptions
    {
        public RenderOptions()
        {
            Format = ImageFormat.Png;
            Dpi = 96;
            JpegQuality = 90;
            TiffCompression = TiffCompression.Lzw;
            BackgroundArgb = unchecked((int)0xFFFFFFFF);
        }

        /// <summary>Output format. Default PNG. <para>출력 형식 (기본 PNG).</para></summary>
        public ImageFormat Format { get; set; }

        /// <summary>Resolution in dots per inch (1 to 1200). Default 96. <para>해상도 DPI (1~1200, 기본 96).</para></summary>
        public int Dpi { get; set; }

        /// <summary>JPEG quality, 1 to 100. Default 90. <para>JPEG 품질 (1~100, 기본 90).</para></summary>
        public int JpegQuality { get; set; }

        /// <summary>TIFF compression. Default LZW. <para>TIFF 압축 (기본 LZW).</para></summary>
        public TiffCompression TiffCompression { get; set; }

        /// <summary>Background colour as 0xAARRGGBB. Default opaque white. <para>배경색 0xAARRGGBB (기본 흰색).</para></summary>
        public int BackgroundArgb { get; set; }

        /// <summary>
        /// PDF only: when true, text, lines and shapes are written as vectors (fonts embedded,
        /// text can be searched and copied) instead of one picture per page. Default false.
        /// <para>PDF 전용: true 면 글자·선·도형을 그대로 저장(글꼴 포함, 글자 검색·복사 가능), false 면 쪽마다 그림 한 장.</para>
        /// </summary>
        public bool VectorPdf { get; set; }

        internal NativeMethods.HwpRenderOptions ToNative()
        {
            if (Dpi < 1 || Dpi > 1200) throw new ArgumentOutOfRangeException("Dpi", "Dpi must be between 1 and 1200.");
            if (JpegQuality < 1 || JpegQuality > 100) throw new ArgumentOutOfRangeException("JpegQuality", "JpegQuality must be between 1 and 100.");
            var o = new NativeMethods.HwpRenderOptions();
            NativeMethods.hwpimg_default_options(ref o);
            o.Format = (int)Format;
            o.Dpi = Dpi;
            o.JpegQuality = JpegQuality;
            o.TiffCompression = (int)TiffCompression;
            o.Background = unchecked((uint)BackgroundArgb);
            o.PdfVector = VectorPdf ? 1 : 0;
            return o;
        }
    }
}
