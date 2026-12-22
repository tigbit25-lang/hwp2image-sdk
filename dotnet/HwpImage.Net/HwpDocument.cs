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
        /// with ErrorCode.Encrypted; open it with <see cref="Open(string, string)"/>.
        /// </summary>
        public static HwpDocument Open(string path)
        {
            if (path == null) throw new ArgumentNullException("path");
            NativeMethods.EnsureLoaded();
            DocumentHandle h;
            NativeMethods.Check(NativeMethods.hwpimg_open_file(path, out h));
            return new HwpDocument(h);
        }

        /// <summary>Opens a document from its bytes.</summary>
        public static HwpDocument Open(byte[] data)
        {
            if (data == null) throw new ArgumentNullException("data");
            NativeMethods.EnsureLoaded();
            DocumentHandle h;
            NativeMethods.Check(NativeMethods.hwpimg_open_memory(data, data.Length, out h));
            return new HwpDocument(h);
        }

        /// <summary>
        /// Opens a password-protected .hwp or .hwpx file (HWP 5.0 saved by Hangul 7.0 or later, or
        /// HWPX). A wrong password throws HwpImageException with ErrorCode.WrongPassword. The password
        /// is ignored for documents that have none.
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

        /// <summary>Opens a password-protected document from its bytes.</summary>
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
        /// (process-wide). By default the fonts installed on the computer are used, so documents
        /// look as they do in Hancom Office; this replaces them with one folder. Pass an empty
        /// string to use only the fonts built into the DLL (the same output on every computer).
        /// Fonts built into the DLL are used for any face not found.
        /// </summary>
        public static void SetFontDirectory(string directory)
        {
            if (directory == null) throw new ArgumentNullException("directory");
            NativeMethods.EnsureLoaded();
            NativeMethods.Check(NativeMethods.hwpimg_set_font_dir(directory));
        }

        /// <summary>
        /// Test helper: draws text (lines separated by "\n") with the named font, size in points and
        /// style, using the same fonts as page rendering, and returns one encoded image.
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

        /// <summary>Number of pages after layout.</summary>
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

        /// <summary>Plain text of the whole document.</summary>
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

        /// <summary>Renders one page (0-based) and returns the encoded file bytes.</summary>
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

        /// <summary>Renders one page (0-based) to a file.</summary>
        public void SavePage(int page, string outputPath, RenderOptions options = null)
        {
            if (outputPath == null) throw new ArgumentNullException("outputPath");
            ThrowIfDisposed();
            var o = (options ?? new RenderOptions()).ToNative();
            NativeMethods.Check(NativeMethods.hwpimg_render_page_to_file(_handle, page, ref o, outputPath));
        }

        /// <summary>Writes all pages into one multi-page TIFF or PDF file.</summary>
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
            for (int i = 0; i < count; i++)
            {
                paths[i] = Path.Combine(folder, baseName + "_p" + (i + 1) + ExtensionOf(opts.Format));
                SavePage(i, paths[i], opts);
            }
            return paths;
        }

        /// <summary>
        /// Creates <paramref name="folder"/> if it does not exist. Retries a few times when the
        /// folder is briefly locked (for example while Explorer or a sync tool is deleting or
        /// scanning it), and reports clearly when a file has the folder's name.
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

        /// <summary>File extension (with the dot) for an output format.</summary>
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
