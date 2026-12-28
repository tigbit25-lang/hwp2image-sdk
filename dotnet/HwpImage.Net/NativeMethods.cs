// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

using System;
using System.IO;
using System.Runtime.InteropServices;

namespace HwpImage
{
    /// <summary>P/Invoke declarations for hwpimg.dll (see native/include/hwpimg.h).</summary>
    // [한글] hwpimg.dll 의 C 함수 선언 (P/Invoke). 각 함수의 뜻은 native/include/hwpimg.h 와 같다.
    // 모든 함수는 cdecl, 문자열은 UTF-16(LPWStr). 결과 코드가 0 이 아니면 Check 가 예외로 바꾼다.
    internal static class NativeMethods
    {
        internal const string DllName = "hwpimg.dll";
        // [한글] 이 래퍼가 기대하는 DLL API 버전. 다르면 EnsureLoaded 가 예외를 던진다.
        internal const int ApiVersion = 5;

        [StructLayout(LayoutKind.Sequential)]
        // [한글] C 의 HwpRenderOptions 와 같은 배치 (필드 순서와 크기를 바꾸면 안 됨). StructSize 로 버전을 구분한다.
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
        // [한글] 문서 열기 (파일/메모리, 암호 유무). 성공하면 doc 핸들, 실패하면 오류 코드.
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
        // [한글] 핸들 닫기 (DocumentHandle.ReleaseHandle 에서만 부름).
        internal static extern void hwpimg_close(IntPtr doc);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_set_font_dir([MarshalAs(UnmanagedType.LPWStr)] string dir);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_page_count(DocumentHandle doc, out int count);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        // [한글] 텍스트 추출: 돌려받은 버퍼는 hwpimg_free_buffer 로 해제해야 한다.
        internal static extern int hwpimg_extract_text(DocumentHandle doc, out IntPtr text, out int length);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_render_page_to_file(DocumentHandle doc, int page, ref HwpRenderOptions options,
            [MarshalAs(UnmanagedType.LPWStr)] string outPath);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        // [한글] 쪽 하나를 메모리로: buffer 는 hwpimg_free_buffer 로 해제.
        internal static extern int hwpimg_render_page_to_buffer(DocumentHandle doc, int page, ref HwpRenderOptions options,
            out IntPtr buffer, out int length);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_export_all(DocumentHandle doc, ref HwpRenderOptions options,
            [MarshalAs(UnmanagedType.LPWStr)] string outPath);

        // [한글] 모든 쪽을 접두어 + 쪽 번호 + 확장자 파일로 저장 (압축은 DLL 안에서 여러 스레드로).
        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_save_pages(DocumentHandle doc, ref HwpRenderOptions options,
            [MarshalAs(UnmanagedType.LPWStr)] string pathPrefix, [MarshalAs(UnmanagedType.LPWStr)] string extension);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int hwpimg_set_max_threads(int count);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        internal static extern int hwpimg_render_text([MarshalAs(UnmanagedType.LPWStr)] string text,
            [MarshalAs(UnmanagedType.LPWStr)] string faceName, double sizePt, int style,
            ref HwpRenderOptions options, out IntPtr buffer, out int length);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        internal static extern void hwpimg_free_buffer(IntPtr buffer);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        // [한글] 이 스레드의 마지막 오류 메시지 (DLL 이 가진 메모리; 해제하지 않음).
        internal static extern IntPtr hwpimg_last_error();

        // ------------------------------------------------------------------ loading

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        // [한글] DLL 을 미리 올려 두면 이후 DllImport 가 같은 DLL 을 쓴다.
        private static extern IntPtr LoadLibrary(string path);

        private static readonly object LoadLock = new object();
        private static bool _loaded;

        /// <summary>
        /// Loads x64\hwpimg.dll or x86\hwpimg.dll from the wrapper's folder to match the process bitness,
        /// so an AnyCPU application works on both. Falls back to the normal DLL search path.
        /// </summary>
        // [한글] 프로세스 비트 수에 맞는 x64/x86 폴더의 hwpimg.dll 을 먼저 올린다 (AnyCPU 앱 지원; 없으면 기본 검색 경로).
        // API 버전이 맞지 않으면 HwpImageException. 한 번만 실행되도록 잠근다.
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

        // [한글] 결과 코드가 0 이 아니면 DLL 의 오류 메시지로 HwpImageException 을 던진다.
        internal static void Check(int result)
        {
            if (result == 0) return;
            string message = Marshal.PtrToStringUni(hwpimg_last_error());
            throw new HwpImageException((ErrorCode)result, string.IsNullOrEmpty(message) ? "hwpimg error " + result : message);
        }
    }

    /// <summary>Owns a native HwpDoc pointer and closes it exactly once.</summary>
    // [한글] 네이티브 문서 포인터를 감싸 정확히 한 번 닫는다 (GC·Dispose 어느 쪽이든).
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
