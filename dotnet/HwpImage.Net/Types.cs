// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;

namespace HwpImage
{
    /// <summary>Error codes returned by hwpimg.dll. Values match HWPIMG_E_* in hwpimg.h.</summary>
    public enum ErrorCode
    {
        Ok = 0,
        InvalidArgument = 1,
        IoError = 2,
        UnsupportedFormat = 3,
        CorruptFile = 4,
        /// <summary>The document is password protected: open it with a password.</summary>
        Encrypted = 5,
        Unsupported = 6,
        PageOutOfRange = 7,
        /// <summary>The password given to HwpDocument.Open does not match the document.</summary>
        WrongPassword = 8,
        Internal = 99
    }

    /// <summary>Output file format.</summary>
    public enum ImageFormat
    {
        Png = 0,
        Jpeg = 1,
        Tiff = 2,
        Pdf = 3
    }

    /// <summary>TIFF compression scheme.</summary>
    public enum TiffCompression
    {
        None = 0,
        Lzw = 1,
        PackBits = 2
    }

    /// <summary>Thrown when the native library reports an error.</summary>
    [Serializable]
    public class HwpImageException : Exception
    {
        public HwpImageException(ErrorCode code, string message) : base(message)
        {
            Code = code;
        }

        /// <summary>The native error code.</summary>
        public ErrorCode Code { get; private set; }
    }

    /// <summary>Options for rendering pages.</summary>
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

        /// <summary>Output format. Default PNG.</summary>
        public ImageFormat Format { get; set; }

        /// <summary>Resolution in dots per inch (1 to 1200). Default 96.</summary>
        public int Dpi { get; set; }

        /// <summary>JPEG quality, 1 to 100. Default 90.</summary>
        public int JpegQuality { get; set; }

        /// <summary>TIFF compression. Default LZW.</summary>
        public TiffCompression TiffCompression { get; set; }

        /// <summary>Background colour as 0xAARRGGBB. Default opaque white.</summary>
        public int BackgroundArgb { get; set; }

        /// <summary>
        /// PDF only: when true, text, lines and shapes are written as vectors (fonts embedded,
        /// text can be searched and copied) instead of one picture per page. Default false.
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
