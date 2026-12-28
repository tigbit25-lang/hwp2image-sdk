// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

/*
 * hwpimg C API - HWP/HWPX to image (PNG, JPEG, TIFF, PDF) conversion.
 *
 * [한글 설명] 한글 문서(HWP 5.0, HWPX, HWP 3.x)를 쪽 단위 그림(PNG, JPEG, TIFF)이나
 * PDF로 바꾸는 C API 입니다. C# 래퍼(HwpImage.Net)는 이 함수들을 P/Invoke 로 부릅니다.
 *  - 문자열은 모두 UTF-16(char16_t, C# string 과 같음)이고 끝에 NUL 이 있어야 합니다.
 *  - 모든 함수는 HwpImgResult 를 돌려줍니다. 실패하면 hwpimg_last_error() 가
 *    그 스레드의 마지막 오류 문장을 돌려줍니다.
 *  - 라이브러리가 돌려준 버퍼는 반드시 hwpimg_free_buffer() 로 해제합니다.
 *  - 내부 예외는 모두 함수 경계에서 잡아 오류 코드로 바꾸므로, 손상된 문서를 넣어도
 *    호출한 프로그램이 죽지 않습니다.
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

/* API 버전: 구조체나 함수가 추가될 때마다 올라갑니다. */
#define HWPIMG_API_VERSION 5

/* 결과 코드: 0 성공, 1 잘못된 인수, 2 파일 입출력 오류, 3 한글 문서가 아님,
   4 손상된 파일, 5 암호가 걸린 문서, 6 지원하지 않는 기능, 7 쪽 번호 범위 밖,
   8 암호가 틀림, 99 내부 오류. */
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

/* 출력 형식 */
#define HWPIMG_FORMAT_PNG 0
#define HWPIMG_FORMAT_JPEG 1
#define HWPIMG_FORMAT_TIFF 2
#define HWPIMG_FORMAT_PDF 3

/* TIFF 압축: 없음, LZW(기본), PackBits */
#define HWPIMG_TIFF_NONE 0
#define HWPIMG_TIFF_LZW 1
#define HWPIMG_TIFF_PACKBITS 2

/* hwpimg_render_text 의 글꼴 모양: 진하게, 기울임 */
#define HWPIMG_STYLE_BOLD 1
#define HWPIMG_STYLE_ITALIC 2

/* 열린 문서 핸들. hwpimg_open_* 로 얻고 hwpimg_close 로 닫습니다.
   한 핸들을 여러 스레드에서 불러도 안전합니다 (쪽 그리기는 차례로, 압축은 동시에 처리). 여러 문서를 동시에
   빨리 변환하려면 문서마다 따로 엽니다. */
typedef struct HwpDoc HwpDoc;

/* 변환 옵션. hwpimg_default_options 로 기본값을 채운 뒤 필요한 것만 바꿉니다.
   structSize 는 sizeof(HwpRenderOptions): 예전 버전으로 만든 프로그램도 그대로 동작하게 합니다.
   format 출력 형식, dpi 해상도(기본 96), jpegQuality JPEG 품질 1~100(기본 90),
   tiffCompression TIFF 압축, background 배경색 0xAARRGGBB(기본 흰색),
   pdfVector PDF 를 글자/선/도형 그대로(1, 글꼴 포함·글자 검색 가능) 또는 쪽 그림으로(0) 저장. */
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

/* 이 DLL 의 API 버전 (HWPIMG_API_VERSION) */
HWPIMG_API int32_t HWPIMG_CALL hwpimg_api_version(void);
/* options 를 기본값으로 채웁니다 (structSize 포함). */
HWPIMG_API void HWPIMG_CALL hwpimg_default_options(HwpRenderOptions* options);

/* 파일 경로 또는 메모리에서 문서를 엽니다. 형식(HWP 5.0, HWPX, HWP 3.x)은 내용으로 판별합니다. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_file(const char16_t* path, HwpDoc** outDoc);
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_memory(const uint8_t* data, int32_t length, HwpDoc** outDoc);
/* 암호 문서와 손상 문서는 열지 않습니다: 모든 여는 함수가 암호 문서에는 HWPIMG_E_ENCRYPTED(5),
   손상 문서(읽을 수 없는 부분이 있는 문서)에는 HWPIMG_E_CORRUPT_FILE(4)을 돌려줍니다. 아래 두 함수는
   예전 호환을 위해 남겼으며 암호를 쓰지 않습니다(암호를 풀지 않음). HWPIMG_E_WRONG_PASSWORD 는 더 나오지 않습니다.
   Password-protected and damaged documents are not opened: every open function returns
   HWPIMG_E_ENCRYPTED or HWPIMG_E_CORRUPT_FILE. The two functions below are kept for compatibility
   and ignore the password (nothing is decrypted). */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_file_with_password(const char16_t* path, const char16_t* password,
                                                                   HwpDoc** outDoc);
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_open_memory_with_password(const uint8_t* data, int32_t length,
                                                                     const char16_t* password, HwpDoc** outDoc);
/* 문서를 닫고 메모리를 돌려줍니다. NULL 이면 아무것도 하지 않습니다. */
HWPIMG_API void HWPIMG_CALL hwpimg_close(HwpDoc* doc);

/* 글꼴 폴더 지정: 기본은 DLL 에 들어 있는 글꼴만 씁니다. 컴퓨터에 설치된 글꼴(윈도우 글꼴 등)은
   쓰지 않으므로 윈도우와 리눅스, 어느 컴퓨터에서나 같은 결과가 나옵니다. 폴더를 주면 그 폴더의
   .ttf/.ttc 를 글꼴 이름으로 먼저 찾고, 없는 글꼴은 내장 글꼴로 그립니다. 빈 문자열이면 다시
   내장 글꼴만 씁니다. 줄 나눔과 쪽 수는 글꼴과 관계없이 한컴 글자 폭 표로 정합니다.
   By default only the fonts built into the DLL are used; fonts installed on the computer
   are never used, so the output is the same on Windows and Linux. This call adds the
   .ttf/.ttc files of one folder, searched first by font name; an empty string goes back to
   the built-in fonts only. Fonts built into the DLL are used for any face not found. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_set_font_dir(const char16_t* dir);

/* 쪽 수 (처음 부를 때 쪽 나누기를 합니다). 쪽 수는 한컴오피스 인쇄 쪽 수에 맞춥니다.
   Number of pages after layout (the document is laid out on first use). */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_page_count(HwpDoc* doc, int32_t* outCount);

/* 문서 전체의 글자. hwpimg_free_buffer 로 해제합니다.
   Plain text of the whole document. Release with hwpimg_free_buffer. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_extract_text(HwpDoc* doc, char16_t** outText, int32_t* outLength);

/* 한 쪽을 파일 또는 메모리 버퍼로 변환합니다. page 는 0부터 셉니다.
   Renders one page; `page` is 0-based. HWPIMG_E_PAGE_OUT_OF_RANGE for a bad index. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_render_page_to_file(HwpDoc* doc, int32_t page,
                                                               const HwpRenderOptions* options,
                                                               const char16_t* outPath);
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_render_page_to_buffer(HwpDoc* doc, int32_t page,
                                                                 const HwpRenderOptions* options,
                                                                 uint8_t** outBuffer, int32_t* outLength);
/* 모든 쪽을 한 파일로: 여러 쪽 TIFF 또는 PDF (PNG/JPEG 는 HWPIMG_E_INVALID_ARGUMENT).
   All pages into one file: multi-page TIFF or PDF (PNG/JPEG are rejected). */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_export_all(HwpDoc* doc, const HwpRenderOptions* options,
                                                      const char16_t* outPath);

/* 모든 쪽을 쪽마다 파일 하나로 저장합니다: pathPrefix + 쪽 번호(1부터) + extension.
   예: u"C:/out/doc_p", u".png" -> C:/out/doc_p1.png, doc_p2.png ... PNG 와 JPEG 만 됩니다. 한 쪽씩 부르는
   것보다 빠릅니다 (압축을 여러 스레드에서 함께 함). API 버전 5에서 추가.
   Every page into its own PNG or JPEG file, named pathPrefix + page number (from 1) + extension.
   Faster than one call per page: pictures are compressed on several threads. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_save_pages(HwpDoc* doc, const HwpRenderOptions* options,
                                                      const char16_t* pathPrefix, const char16_t* extension);

/* hwpimg_save_pages 와 hwpimg_export_all 이 문서 하나에 쓸 스레드 수 (프로세스 전체 설정). 0(기본)은 자동으로
   CPU 수에 맞춰 최대 4개, 1이면 한 스레드만 씁니다. 여러 문서를 동시에 변환하는 서버라면 1이 알맞습니다.
   스레드 수와 관계없이 결과 파일은 같습니다. 값은 0~64. API 버전 5에서 추가.
   Threads used for one document (process-wide): 0, the default, picks up to 4 by the number of
   processors; 1 uses the calling thread only. The output does not depend on it. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_set_max_threads(int32_t count);

/* 시험용: 지정한 글꼴로 글자를 그려 어떤 글꼴이 쓰이는지 확인합니다.
   Test helper: draws `text` (lines separated by '\n') with the named font, size in points
   and HWPIMG_STYLE_* flags, and returns one image in options->format. Uses the same fonts
   as page rendering, so it shows which font a face name resolves to. Release with
   hwpimg_free_buffer. */
HWPIMG_API HwpImgResult HWPIMG_CALL hwpimg_render_text(const char16_t* text, const char16_t* faceName,
                                                       double sizePt, int32_t style,
                                                       const HwpRenderOptions* options,
                                                       uint8_t** outBuffer, int32_t* outLength);

/* 라이브러리가 돌려준 버퍼 해제 */
HWPIMG_API void HWPIMG_CALL hwpimg_free_buffer(void* buffer);
/* 이 스레드의 마지막 오류 문장 (다음 호출 전까지 유효) */
HWPIMG_API const char16_t* HWPIMG_CALL hwpimg_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* HWPIMG_H */
