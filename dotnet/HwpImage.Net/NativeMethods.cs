// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;
using System.IO;
using System.Runtime.InteropServices;

namespace HwpImage
{
    /// <summary>P/Invoke declarations for hwpimg.dll (see native/include/hwpimg.h).</summary>
    internal static class NativeMethods
    {
        internal const string DllName = "hwpimg.dll";
        internal const int ApiVersion = 4;

        [StructLayout(LayoutKind.Sequential)]
        internal struct HwpRenderOptions
        {
            public int StructSize;
            public int Format;
            public int Dpi;
            public int JpegQuality;
            public int TiffCompression;
            public uint Background;
            public int PdfVector;
        }

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_api_version();

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern void hwpimg_default_options(ref HwpRenderOptions options);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_open_file([MarshalAs(UnmanagedType.LPWStr)] string path, out DocumentHandle doc);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_open_memory(byte[] data, int length, out DocumentHandle doc);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_open_file_with_password([MarshalAs(UnmanagedType.LPWStr)] string path,
            [MarshalAs(UnmanagedType.LPWStr)] string password, out DocumentHandle doc);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_open_memory_with_password(byte[] data, int length,
            [MarshalAs(UnmanagedType.LPWStr)] string password, out DocumentHandle doc);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern void hwpimg_close(IntPtr doc);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_set_font_dir([MarshalAs(UnmanagedType.LPWStr)] string dir);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_page_count(DocumentHandle doc, out int count);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_extract_text(DocumentHandle doc, out IntPtr text, out int length);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_render_page_to_file(DocumentHandle doc, int page, ref HwpRenderOptions options,
            [MarshalAs(UnmanagedType.LPWStr)] string outPath);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_render_page_to_buffer(DocumentHandle doc, int page, ref HwpRenderOptions options,
            out IntPtr buffer, out int length);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_export_all(DocumentHandle doc, ref HwpRenderOptions options,
            [MarshalAs(UnmanagedType.LPWStr)] string outPath);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_render_text([MarshalAs(UnmanagedType.LPWStr)] string text,
            [MarshalAs(UnmanagedType.LPWStr)] string faceName, double sizePt, int style,
            ref HwpRenderOptions options, out IntPtr buffer, out int length);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern void hwpimg_free_buffer(IntPtr buffer);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern IntPtr hwpimg_last_error();

        // ------------------------------------------------------------------ loading

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr LoadLibrary(string path);

        private static readonly object LoadLock = new object();
        private static bool _loaded;

        /// <summary>
        /// Loads x64\hwpimg.dll or x86\hwpimg.dll from the wrapper's folder to match the process bitness,
        /// so an AnyCPU application works on both. Falls back to the normal DLL search path.
        /// </summary>
        internal static void EnsureLoaded()
        {
            if (_loaded) return;
            lock (LoadLock)
            {
                if (_loaded) return;
                string baseDir = Path.GetDirectoryName(typeof(NativeMethods).Assembly.Location) ?? AppDomain.CurrentDomain.BaseDirectory;
                string arch = Environment.Is64BitProcess ? "x64" : "x86";
                string candidate = Path.Combine(Path.Combine(baseDir, arch), DllName);
                if (File.Exists(candidate) && LoadLibrary(candidate) == IntPtr.Zero)
                {
                    throw new HwpImageException(ErrorCode.Internal,
                        "Failed to load " + candidate + " (Win32 error " + Marshal.GetLastWin32Error() + ")");
                }
                int version = hwpimg_api_version();
                if (version != ApiVersion)
                {
                    throw new HwpImageException(ErrorCode.Internal,
                        "hwpimg.dll API version " + version + " does not match wrapper version " + ApiVersion);
                }
                _loaded = true;
            }
        }

        internal static void Check(int result)
        {
            if (result == 0) return;
            string message = Marshal.PtrToStringUni(hwpimg_last_error());
            throw new HwpImageException((ErrorCode)result, string.IsNullOrEmpty(message) ? "hwpimg error " + result : message);
        }
    }

    /// <summary>Owns a native HwpDoc pointer and closes it exactly once.</summary>
    internal sealed class DocumentHandle : SafeHandle
    {
        public DocumentHandle() : base(IntPtr.Zero, true) { }

        public override bool IsInvalid { get { return handle == IntPtr.Zero; } }

        protected override bool ReleaseHandle()
        {
            NativeMethods.hwpimg_close(handle);
            return true;
        }
    }
}
