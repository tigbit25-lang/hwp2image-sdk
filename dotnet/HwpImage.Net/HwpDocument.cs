// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;
using System.IO;
using System.Runtime.InteropServices;

namespace HwpImage
{
    /// <summary>
    /// An opened HWP 5.0 or HWPX document. Dispose it to release native memory.
    /// Instances are not thread-safe; use one per thread.
    /// <para>열린 한글 문서(HWP 5.0, HWPX, HWP 3.x). 다 쓰면 Dispose 로 네이티브 메모리를 돌려줍니다.
    /// 한 인스턴스는 한 스레드에서 쓰고, 여러 문서를 동시에 변환하려면 문서마다 따로 엽니다.</para>
    /// </summary>
    public sealed class HwpDocument : IDisposable
    {
        private readonly DocumentHandle _handle;

        private HwpDocument(DocumentHandle handle)
        {
            _handle = handle;
        }

        /// <summary>
        /// Opens a .hwp or .hwpx file. A password-protected document throws HwpImageException
        /// with ErrorCode.Encrypted and a damaged one with ErrorCode.CorruptFile; neither is converted.
        /// <para>.hwp/.hwpx 파일을 엽니다. 암호 문서는 ErrorCode.Encrypted, 손상 문서는 ErrorCode.CorruptFile 예외가 나며 변환하지 않습니다.</para>
        /// </summary>
        public static HwpDocument Open(string path)
        {
            if (path == null) throw new ArgumentNullException("path");
            NativeMethods.EnsureLoaded();
            DocumentHandle h;
            NativeMethods.Check(NativeMethods.hwpimg_open_file(path, out h));
            return new HwpDocument(h);
        }

        /// <summary>Opens a document from its bytes. <para>파일 내용(바이트 배열)으로 문서를 엽니다.</para></summary>
        public static HwpDocument Open(byte[] data)
        {
            if (data == null) throw new ArgumentNullException("data");
            NativeMethods.EnsureLoaded();
            DocumentHandle h;
            NativeMethods.Check(NativeMethods.hwpimg_open_memory(data, data.Length, out h));
            return new HwpDocument(h);
        }

        /// <summary>
        /// Kept for compatibility: the password is not used and password-protected documents are not
        /// decrypted (they throw ErrorCode.Encrypted, damaged ones ErrorCode.CorruptFile).
        /// <para>호환을 위해 남긴 함수로 암호를 쓰지 않습니다. 암호 문서는 풀지 않고 ErrorCode.Encrypted, 손상 문서는 ErrorCode.CorruptFile 예외가 납니다.</para>
        /// </summary>
        public static HwpDocument Open(string path, string password)
        {
            if (path == null) throw new ArgumentNullException("path");
            if (password == null) throw new ArgumentNullException("password");
            NativeMethods.EnsureLoaded();
            DocumentHandle h;
            NativeMethods.Check(NativeMethods.hwpimg_open_file_with_password(path, password, out h));
            return new HwpDocument(h);
        }

        /// <summary>Kept for compatibility; the password is not used. <para>호환을 위해 남긴 함수로 암호를 쓰지 않습니다.</para></summary>
        public static HwpDocument Open(byte[] data, string password)
        {
            if (data == null) throw new ArgumentNullException("data");
            if (password == null) throw new ArgumentNullException("password");
            NativeMethods.EnsureLoaded();
            DocumentHandle h;
            NativeMethods.Check(NativeMethods.hwpimg_open_memory_with_password(data, data.Length, password, out h));
            return new HwpDocument(h);
        }

        /// <summary>
        /// Sets a folder of .ttf/.ttc fonts that is searched first, by font name, when rendering
        /// (process-wide). By default only the fonts built into the DLL are used; fonts installed
        /// on the computer are never used, so the output is the same on every computer. Pass an
        /// empty string to go back to the built-in fonts only. Fonts built into the DLL are used
        /// for any face not found.
        /// <para>변환에 쓸 글꼴 폴더를 지정합니다(프로세스 전체). 기본은 DLL 내장 글꼴만 쓰며,
        /// 컴퓨터에 설치된 글꼴은 쓰지 않아 윈도우·리눅스 어디서나 같은 결과가 나옵니다.
        /// 빈 문자열이면 다시 내장 글꼴만 씁니다.</para>
        /// </summary>
        public static void SetFontDirectory(string directory)
        {
            if (directory == null) throw new ArgumentNullException("directory");
            NativeMethods.EnsureLoaded();
            NativeMethods.Check(NativeMethods.hwpimg_set_font_dir(directory));
        }

        /// <summary>
        /// Threads SavePages and SaveAll use for one document (process-wide). 0, the default, picks
        /// up to 4 by the number of processors; 1 uses the calling thread only, which suits a server
        /// that already converts several documents at once. The files are the same either way.
        /// <para>SavePages 와 SaveAll 이 문서 하나에 쓸 스레드 수(프로세스 전체, 0~64). 0(기본)은 CPU 수에 맞춰
        /// 최대 4개, 1이면 한 스레드만 씁니다. 여러 문서를 이미 동시에 변환하는 서버라면 1이 알맞습니다.
        /// 스레드 수와 관계없이 결과 파일은 같습니다.</para>
        /// </summary>
        public static void SetMaxThreads(int count)
        {
            NativeMethods.EnsureLoaded();
            NativeMethods.Check(NativeMethods.hwpimg_set_max_threads(count));
        }

        /// <summary>
        /// Test helper: draws text (lines separated by "\n") with the named font, size in points and
        /// style, using the same fonts as page rendering, and returns one encoded image.
        /// <para>시험용: 글꼴 이름이 실제로 어떤 글꼴로 그려지는지 확인하는 그림을 만듭니다.</para>
        /// </summary>
        public static byte[] RenderText(string text, string fontName, double sizePt, bool bold, bool italic,
            RenderOptions options = null)
        {
            if (text == null) throw new ArgumentNullException("text");
            NativeMethods.EnsureLoaded();
            var o = (options ?? new RenderOptions()).ToNative();
            IntPtr buffer;
            int length;
            int style = (bold ? 1 : 0) | (italic ? 2 : 0);
            NativeMethods.Check(NativeMethods.hwpimg_render_text(text, fontName ?? "", sizePt, style, ref o,
                out buffer, out length));
            return CopyAndFree(buffer, length);
        }

        /// <summary>Number of pages after layout. <para>쪽 수 (한컴오피스 인쇄 쪽 수에 맞춤).</para></summary>
        public int PageCount
        {
            get
            {
                ThrowIfDisposed();
                int count;
                NativeMethods.Check(NativeMethods.hwpimg_page_count(_handle, out count));
                return count;
            }
        }

        /// <summary>Plain text of the whole document. <para>문서 전체 글자.</para></summary>
        public string ExtractText()
        {
            ThrowIfDisposed();
            IntPtr ptr;
            int length;
            NativeMethods.Check(NativeMethods.hwpimg_extract_text(_handle, out ptr, out length));
            try
            {
                return Marshal.PtrToStringUni(ptr, length);
            }
            finally
            {
                NativeMethods.hwpimg_free_buffer(ptr);
            }
        }

        /// <summary>Renders one page (0-based) and returns the encoded file bytes. <para>한 쪽(0부터)을 변환해 파일 바이트로 돌려줍니다.</para></summary>
        public byte[] RenderPage(int page, RenderOptions options = null)
        {
            ThrowIfDisposed();
            var o = (options ?? new RenderOptions()).ToNative();
            IntPtr buffer;
            int length;
            NativeMethods.Check(NativeMethods.hwpimg_render_page_to_buffer(_handle, page, ref o, out buffer, out length));
            return CopyAndFree(buffer, length);
        }

        private static byte[] CopyAndFree(IntPtr buffer, int length)
        {
            try
            {
                var bytes = new byte[length];
                if (length > 0) Marshal.Copy(buffer, bytes, 0, length);
                return bytes;
            }
            finally
            {
                NativeMethods.hwpimg_free_buffer(buffer);
            }
        }

        /// <summary>Renders one page (0-based) to a file. <para>한 쪽(0부터)을 파일로 저장합니다.</para></summary>
        public void SavePage(int page, string outputPath, RenderOptions options = null)
        {
            if (outputPath == null) throw new ArgumentNullException("outputPath");
            ThrowIfDisposed();
            var o = (options ?? new RenderOptions()).ToNative();
            NativeMethods.Check(NativeMethods.hwpimg_render_page_to_file(_handle, page, ref o, outputPath));
        }

        /// <summary>Writes all pages into one multi-page TIFF or PDF file. <para>모든 쪽을 여러 쪽 TIFF 또는 PDF 한 파일로 저장합니다.</para></summary>
        public void SaveAll(string outputPath, RenderOptions options)
        {
            if (outputPath == null) throw new ArgumentNullException("outputPath");
            if (options == null) throw new ArgumentNullException("options");
            if (options.Format != ImageFormat.Tiff && options.Format != ImageFormat.Pdf)
            {
                throw new ArgumentException("SaveAll supports only Tiff and Pdf. Use SavePage for PNG and JPEG.", "options");
            }
            ThrowIfDisposed();
            var o = options.ToNative();
            NativeMethods.Check(NativeMethods.hwpimg_export_all(_handle, ref o, outputPath));
        }

        /// <summary>
        /// Saves every page as its own file in <paramref name="folder"/>: name_p1.png, name_p2.png ...
        /// (extension from the format). For TIFF and PDF this writes one multi-page file instead.
        /// Returns the paths written.
        /// Faster than calling SavePage for each page: pictures are compressed on several threads
        /// (see SetMaxThreads).
        /// <para>쪽마다 파일 하나씩 폴더에 저장합니다(이름_p1.png ...). TIFF/PDF 는 여러 쪽 파일 하나. 저장한 경로 목록을 돌려줍니다.
        /// 압축을 여러 스레드에서 함께 하므로 SavePage 를 쪽마다 부르는 것보다 빠릅니다.</para>
        /// </summary>
        public string[] SavePages(string folder, string baseName, RenderOptions options = null)
        {
            if (folder == null) throw new ArgumentNullException("folder");
            if (string.IsNullOrEmpty(baseName)) throw new ArgumentException("baseName is required", "baseName");
            ThrowIfDisposed();
            var opts = options ?? new RenderOptions();
            EnsureFolder(folder);
            if (opts.Format == ImageFormat.Tiff || opts.Format == ImageFormat.Pdf)
            {
                string one = Path.Combine(folder, baseName + ExtensionOf(opts.Format));
                SaveAll(one, opts);
                return new[] { one };
            }
            int count = PageCount;
            var paths = new string[count];
            string prefix = Path.Combine(folder, baseName + "_p");
            string extension = ExtensionOf(opts.Format);
            for (int i = 0; i < count; i++) paths[i] = prefix + (i + 1) + extension;
            var o = opts.ToNative();
            NativeMethods.Check(NativeMethods.hwpimg_save_pages(_handle, ref o, prefix, extension));
            return paths;
        }

        /// <summary>
        /// Creates <paramref name="folder"/> if it does not exist. Retries a few times when the
        /// folder is briefly locked (for example while Explorer or a sync tool is deleting or
        /// scanning it), and reports clearly when a file has the folder's name.
        /// <para>폴더가 없으면 만듭니다. 탐색기나 동기화 프로그램이 잠깐 잠가도 몇 번 다시 시도합니다.</para>
        /// </summary>
        public static void EnsureFolder(string folder)
        {
            if (folder == null) throw new ArgumentNullException("folder");
            if (File.Exists(folder))
                throw new IOException("A file already exists where the output folder should be: " + folder);
            for (int attempt = 0; ; attempt++)
            {
                try
                {
                    Directory.CreateDirectory(folder);
                    if (Directory.Exists(folder)) return;
                }
                catch (IOException)
                {
                    if (attempt >= 9) throw;
                }
                catch (UnauthorizedAccessException)
                {
                    if (attempt >= 9) throw;
                }
                if (attempt >= 9) throw new IOException("Could not create the output folder: " + folder);
                System.Threading.Thread.Sleep(250 * (attempt + 1));
            }
        }

        /// <summary>File extension (with the dot) for an output format. <para>출력 형식의 확장자(점 포함).</para></summary>
        public static string ExtensionOf(ImageFormat format)
        {
            switch (format)
            {
                case ImageFormat.Jpeg: return ".jpg";
                case ImageFormat.Tiff: return ".tif";
                case ImageFormat.Pdf: return ".pdf";
                default: return ".png";
            }
        }

        public void Dispose()
        {
            _handle.Dispose();
        }

        private void ThrowIfDisposed()
        {
            if (_handle.IsClosed) throw new ObjectDisposedException("HwpDocument");
        }
    }
}
