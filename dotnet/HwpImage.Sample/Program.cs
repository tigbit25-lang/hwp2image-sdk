// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;
using System.IO;
using HwpImage;

namespace HwpImageSample
{
    /// <summary>
    /// Usage: HwpImage.Sample.exe input.hwp [output-folder] [password]
    /// Prints the start of the text, then writes every page as PNG and JPEG, and the whole document as TIFF and PDF.
    /// </summary>
    internal static class Program
    {
        private static int Main(string[] args)
        {
            if (args.Length < 1)
            {
                Console.Error.WriteLine("usage: HwpImage.Sample <input.hwp|input.hwpx> [output-folder] [password]");
                return 2;
            }
            string input = args[0];
            string outDir = args.Length > 1 ? args[1] : Path.Combine(Path.GetDirectoryName(Path.GetFullPath(input)) ?? ".", "out");
            // A folder deleted just before (Explorer, a sync tool) can stay locked for a moment:
            // the whole run is tried again a few times on file errors.
            try
            {
                for (int attempt = 1; ; attempt++)
                {
                    int code = Run(input, outDir, args, attempt < 3);
                    if (code != RetryCode) return code;
                    System.Threading.Thread.Sleep(1000 * attempt);
                }
            }
            catch (Exception e)
            {
                Report("Unexpected error: " + e);
                return 1;
            }
        }

        /// <summary>Writes an error to both the error and the normal output, so it shows however the
        /// program is run.</summary>
        private static void Report(string message)
        {
            Console.Error.WriteLine(message);
            Console.Out.WriteLine(message);
        }

        private const int RetryCode = -1;

        private static int Run(string input, string outDir, string[] args, bool mayRetry)
        {
            try
            {
                HwpDocument.EnsureFolder(outDir);
                using (var doc = args.Length > 2 ? HwpDocument.Open(input, args[2]) : HwpDocument.Open(input))
                {
                    string text = doc.ExtractText();
                    Console.WriteLine(text.Length > 500 ? text.Substring(0, 500) + "..." : text);

                    string name = Path.GetFileNameWithoutExtension(input);
                    int pages = doc.PageCount;
                    // One PNG (150 dpi) and one JPEG per page, then all pages as TIFF, PDF and vector PDF.
                    doc.SavePages(outDir, name, new RenderOptions { Format = ImageFormat.Png, Dpi = 150 });
                    doc.SavePages(outDir, name, new RenderOptions { Format = ImageFormat.Jpeg, JpegQuality = 90 });
                    doc.SaveAll(Path.Combine(outDir, name + ".tif"), new RenderOptions { Format = ImageFormat.Tiff });
                    doc.SaveAll(Path.Combine(outDir, name + ".pdf"), new RenderOptions { Format = ImageFormat.Pdf, Dpi = 150 });
                    // Vector PDF: text stays text (searchable), lines and shapes stay sharp at any zoom.
                    doc.SaveAll(Path.Combine(outDir, name + "-vector.pdf"),
                                new RenderOptions { Format = ImageFormat.Pdf, VectorPdf = true });
                    Console.WriteLine("Wrote " + pages + " page(s) to " + outDir);
                }
                return 0;
            }
            catch (HwpImageException e)
            {
                Report("Error " + e.Code + ": " + e.Message);
                return 1;
            }
            catch (IOException e)
            {
                if (mayRetry)
                {
                    Report("File error, trying again: " + e.Message);
                    return RetryCode;
                }
                Report("File error: " + e);
                return 1;
            }
            catch (UnauthorizedAccessException e)
            {
                if (mayRetry)
                {
                    Report("Access denied, trying again: " + e.Message);
                    return RetryCode;
                }
                Report("Access denied: " + e);
                return 1;
            }
        }
    }
}
