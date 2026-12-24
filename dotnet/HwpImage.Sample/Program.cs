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
    // [한글] 예제 프로그램: 문서 텍스트 앞부분을 출력하고, 쪽마다 PNG·JPEG, 전체를 TIFF·PDF·벡터 PDF 로 저장한다.
    // 사용법: HwpImage.Sample.exe 입력.hwp [출력 폴더] [암호]
    internal static class Program
    {
        // [한글] 파일 오류가 나면 잠시 쉬고 최대 몇 번 다시 시도한다 (방금 지운 폴더가 잠겨 있는 경우). 종료 코드: 0 성공, 1 오류, 2 인수 오류.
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
        // [한글] 오류를 표준 오류와 표준 출력 모두에 쓴다 (어떻게 실행해도 보이도록).
        private static void Report(string message)
        {
            Console.Error.WriteLine(message);
            Console.Out.WriteLine(message);
        }

        private const int RetryCode = -1;

        // [한글] 한 번의 변환. 변환 오류는 코드와 메시지를 출력하고 1, 파일 오류는 mayRetry 면 다시 시도하라고 알린다.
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
