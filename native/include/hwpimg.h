// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

/*
 * hwpimg C API - HWP/HWPX to image (PNG, JPEG, TIFF, PDF) conversion.
 *
 * All strings are UTF-16 (char16_t, same as C# string / Java String), NUL-terminated.
 * Every function returns an HwpImgResult; on failure hwpimg_last_error() returns a
 * message for the calling thread. Buffers returned by the library must be released
 * with hwpimg_free_buffer().
 */
#ifndef HWPIMG_H
#define HWPIMG_H

#include <stdint.h>

#ifdef __cplusplus
#include <cstddef>
extern "C" {
#else
#include <uchar.h>
#endif

#if defined(_WIN32)
#  if defined(HWPIMG_BUILDING_DLL)
#    define HWPIMG_API __declspec(dllexport)
#  else
#    define HWPIMG_API __declspec(dllimport)
#  endif
#  define HWPIMG_CALL __cdecl
#else
#  define HWPIMG_API __attribute__((visibility("default")))
#  define HWPIMG_CALL
#endif

#define HWPIMG_API_VERSION 4

typedef int32_t HwpImgResult;
#define HWPIMG_OK 0
#define HWPIMG_E_INVALID_ARGUMENT 1
#define HWPIMG_E_IO 2
#define HWPIMG_E_UNSUPPORTED_FORMAT 3
#define HWPIMG_E_CORRUPT_FILE 4
#define HWPIMG_E_ENCRYPTED 5
#define HWPIMG_E_UNSUPPORTED 6
#define HWPIMG_E_PAGE_OUT_OF_RANGE 7
#define HWPIMG_E_WRONG_PASSWORD 8
#define HWPIMG_E_INTERNAL 99

#define HWPIMG_FORMAT_PNG 0
#define HWPIMG_FORMAT_JPEG 1
#define HWPIMG_FORMAT_TIFF 2
#define HWPIMG_FORMAT_PDF 3

#define HWPIMG_TIFF_NONE 0
#define HWPIMG_TIFF_LZW 1
#define HWPIMG_TIFF_PACKBITS 2

#define HWPIMG_STYLE_BOLD 1
#define HWPIMG_STYLE_ITALIC 2

typedef struct HwpDoc HwpDoc;

typedef struct HwpRenderOptions {
    int32_t structSize;      /* sizeof(HwpRenderOptions), for forward compatibility */
    int32_t format;          /* HWPIMG_FORMAT_* */
    int32_t dpi;             /* default 96 */
    int32_t jpegQuality;     /* 1..100, default 90 */
    int32_t tiffCompression; /* HWPIMG_TIFF_*, default LZW */
    uint32_t background;     /* 0xAARRGGBB, default 0xFFFFFFFF (white) */
    int32_t pdfVector;       /* PDF only: 1 = text, lines and shapes as vectors (fonts embedded,
                                text searchable), 0 = each page as one picture. Default 0.
                                Added in API version 4; older callers pass a smaller structSize. */
} HwpRenderOptions;

HWPIMG_API int32_t HWPIMG_CALL hwpimg_api_version(void);
HWPIMG_API void HWPIMG_CALL hwpimg_default_options(HwpRenderOptions* options);

HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_file(const char16_t* path, HwpDoc** outDoc);
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_memory(const uint8_t* data, int32_t length, HwpDoc** outDoc);
/* Password-protected documents (HWP 5.0, HWPX): the open functions above return
   HWPIMG_E_ENCRYPTED; open them with the password instead. HWPIMG_E_WRONG_PASSWORD
   means it did not match. The password is ignored for documents without one. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_file_with_password(const char16_t* path, const char16_t* password,
                                                                   HwpDoc** outDoc);
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_memory_with_password(const uint8_t* data, int32_t length,
                                                                     const char16_t* password, HwpDoc** outDoc);
HWPIMG_API void HWPIMG_CALL hwpimg_close(HwpDoc* doc);

/* Fonts searched first by font name when rendering. By default these are the fonts
   installed on the computer (%WINDIR%\Fonts and the user's own fonts folder), so
   documents look as they do in Hancom Office. This call replaces them with the .ttf/.ttc
   files of one folder; an empty string uses only the fonts built into the DLL (the same
   output on every computer). Fonts built into the DLL are used for any face not found. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_set_font_dir(const char16_t* dir);

/* Number of pages after layout (the document is laid out on first use). */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_page_count(HwpDoc* doc, int32_t* outCount);

/* Plain text of the whole document. Release with hwpimg_free_buffer. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_extract_text(HwpDoc* doc, char16_t** outText, int32_t* outLength);

/* Renders one page; `page` is 0-based. HWPIMG_E_PAGE_OUT_OF_RANGE for a bad index. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_render_page_to_file(HwpDoc* doc, int32_t page,
                                                               const HwpRenderOptions* options,
                                                               const char16_t* outPath);
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_render_page_to_buffer(HwpDoc* doc, int32_t page,
                                                                 const HwpRenderOptions* options,
                                                                 uint8_t** outBuffer, int32_t* outLength);
/* All pages into one file: multi-page TIFF or PDF (PNG/JPEG are rejected). */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_export_all(HwpDoc* doc, const HwpRenderOptions* options,
                                                      const char16_t* outPath);

/* Test helper: draws `text` (lines separated by '\n') with the named font, size in points
   and HWPIMG_STYLE_* flags, and returns one image in options->format. Uses the same fonts
   as page rendering, so it shows which font a face name resolves to. Release with
   hwpimg_free_buffer. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_render_text(const char16_t* text, const char16_t* faceName,
                                                       double sizePt, int32_t style,
                                                       const HwpRenderOptions* options,
                                                       uint8_t** outBuffer, int32_t* outLength);

HWPIMG_API void HWPIMG_CALL hwpimg_free_buffer(void* buffer);
HWPIMG_API const char16_t* HWPIMG_CALL hwpimg_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* HWPIMG_H */
