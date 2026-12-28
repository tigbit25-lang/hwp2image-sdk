// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// C API over the engine. This is the only translation unit that knows about DLL
// exports; it contains no Windows API calls.
#include "hwpimg.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/api/DocumentExporter.h"
#include "hwpimg/api/DocumentLoader.h"
#include "hwpimg/api/DocumentRenderer.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/api/TextSampleRenderer.h"
#include "hwpimg/api/TextExtractor.h"
#include "hwpimg/font/FontManager.h"
#include "hwpimg/io/FileUtil.h"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>

using namespace hwpimg;

// [한글] C API 의 문서 핸들. 읽은 문서 모델과, 그 문서의 쪽 배치·그리기 상태를 가진다.
// 같은 문서를 여러 스레드에서 부르면 lock 으로 한 번에 하나씩 처리한다.
struct HwpDoc {
    std::shared_ptr<model::Document> document;
    // Layout and render state; rebuilt when the process-wide fonts change.
    std::mutex lock;
    std::shared_ptr<font::FontManager> fonts;
    std::unique_ptr<api::DocumentRenderer> renderer;
};

namespace {

// [한글] 마지막 오류 메시지 (스레드마다 따로; hwpimg_last_error 가 돌려줌).
thread_local std::u16string g_lastError;
// Fonts are process-wide: the embedded fonts, plus the folder from hwpimg_set_font_dir when one
// is set. Fonts installed on the computer are never used, so Windows and Linux give the same
// output. (컴퓨터에 설치된 글꼴은 쓰지 않는다: 윈도우와 리눅스에서 결과가 같아야 한다.)
std::mutex g_fontLock;
std::shared_ptr<font::FontManager> g_fonts;
// [한글] 한 문서를 저장할 때 쓸 스레드 수 (0: 자동).
std::atomic<int32_t> g_maxThreads{0};

// [한글] 프로세스 공용 글꼴 관리자 (처음 쓸 때 만듦; 내장 글꼴만).
std::shared_ptr<font::FontManager> fonts() {
    std::lock_guard<std::mutex> lock(g_fontLock);
    if (!g_fonts) {
        g_fonts = std::make_shared<font::FontManager>();
    }
    return g_fonts;
}

// [한글] 오류 메시지를 UTF-16 으로 저장한다.
void setError(const std::string& utf8) {
    g_lastError = io::FileUtil::utf8ToUtf16(utf8);
}

// [한글] NUL 로 끝나는 UTF-16 경로를 UTF-8 로.
std::string pathOf(const char16_t* p) {
    std::u16string s;
    while (*p != 0) s.push_back(*p++);
    return io::FileUtil::utf16ToUtf8(s);
}

/// Runs `body`, converting exceptions into result codes.
template <typename F>
// [한글] 모든 API 함수의 공통 틀: 예외를 결과 코드로 바꾼다. C 호출자에게 예외가 새지 않게 한다.
// HwpException 은 그 오류 코드로, 메모리 부족과 그 밖의 예외는 HWPIMG_E_INTERNAL 로. 성공하면 오류 메시지를 비운다.
HwpImgResult guard(F body) {
    try {
        g_lastError.clear();
        body();
        return HWPIMG_OK;
    } catch (const HwpException& e) {
        setError(e.what());
        return static_cast<HwpImgResult>(e.code());
    } catch (const std::bad_alloc&) {
        setError("Out of memory");
        return HWPIMG_E_INTERNAL;
    } catch (const std::exception& e) {
        setError(e.what());
        return HWPIMG_E_INTERNAL;
    } catch (...) {
        setError("Unknown error");
        return HWPIMG_E_INTERNAL;
    }
}

// [한글] 인수 검사: 조건이 거짓이면 InvalidArgument.
void require(bool cond, const char* message) {
    if (!cond) throw HwpException(ErrorCode::InvalidArgument, message);
}

// [한글] NUL 로 끝나는 UTF-16 문자열 (nullptr 은 빈 문자열).
std::u16string stringOf(const char16_t* p) {
    std::u16string s;
    if (p != nullptr) {
        while (*p != 0) s.push_back(*p++);
    }
    return s;
}

// [한글] C 옵션 구조체를 내부 옵션으로. nullptr 이면 기본값.
// structSize 로 버전을 구분한다: API 3 호출자는 pdfVector 없는 짧은 구조체를 넘긴다 (뒤 필드를 읽지 않음).
// 형식 값과 dpi 등의 범위가 틀리면 InvalidArgument.
api::RenderOptions optionsOf(const HwpRenderOptions* o) {
    api::RenderOptions r;
    if (o == nullptr) return r;
    // API version 3 callers pass the structure without pdfVector.
    const int32_t v3Size = static_cast<int32_t>(offsetof(HwpRenderOptions, pdfVector));
    require(o->structSize >= v3Size, "options->structSize is too small");
    r.format = static_cast<api::ImageFormat>(o->format);
    r.dpi = o->dpi;
    r.jpegQuality = o->jpegQuality;
    r.tiffCompression = o->tiffCompression;
    r.background = static_cast<int32_t>(o->background);
    if (o->structSize >= static_cast<int32_t>(sizeof(HwpRenderOptions))) r.vectorPdf = o->pdfVector != 0;
    require(o->format >= 0 && o->format <= 3, "options->format is not a HWPIMG_FORMAT_* value");
    r.validate();
    return r;
}

// [한글] 결과 바이트를 malloc 버퍼에 복사해 돌려준다 (호출자가 hwpimg_free_buffer 로 해제).
void toBuffer(const std::vector<uint8_t>& data, uint8_t** outBuffer, int32_t* outLength) {
    uint8_t* buf = static_cast<uint8_t*>(std::malloc(data.empty() ? 1 : data.size()));
    if (buf == nullptr) throw std::bad_alloc();
    if (!data.empty()) std::memcpy(buf, data.data(), data.size());
    *outBuffer = buf;
    *outLength = static_cast<int32_t>(data.size());
}

/// The document's renderer for the current fonts. Call with doc->lock held.
// [한글] 문서의 렌더러. 글꼴 폴더가 바뀌었으면 새 글꼴로 다시 만든다 (쪽 배치가 글꼴 폭에 달려 있음).
api::DocumentRenderer& rendererOf(HwpDoc& doc) {
    std::shared_ptr<font::FontManager> current = fonts();
    if (!doc.renderer || doc.fonts != current) {
        doc.fonts = current;
        doc.renderer.reset(new api::DocumentRenderer(doc.document, current));
    }
    return *doc.renderer;
}

// [한글] 쪽 하나의 파일 바이트. 그리기만 문서 잠금 안에서 하고 압축은 밖에서 하므로, 한 문서의 여러 쪽을 여러
// 스레드에서 부르면 압축은 동시에 진행된다.
std::vector<uint8_t> pageBytes(HwpDoc& doc, int32_t page, const api::RenderOptions& o) {
    std::unique_lock<std::mutex> lock(doc.lock);
    if (o.format == api::ImageFormat::Pdf && o.vectorPdf) return rendererOf(doc).renderVectorPdf(page, page, o);
    raster::Bitmap bmp = rendererOf(doc).renderPage(page, o);
    lock.unlock();
    return api::ImageExporter::encode(bmp, o);
}

} // namespace

extern "C" {

// [한글] API 버전 번호 (래퍼가 DLL 과 맞는지 확인).
int32_t HWPIMG_CALL hwpimg_api_version(void) {
    return HWPIMG_API_VERSION;
}

// [한글] 기본 옵션: PNG, 96dpi, JPEG 품질 90, TIFF LZW, 흰 바탕, 쪽 그림 PDF.
void HWPIMG_CALL hwpimg_default_options(HwpRenderOptions* o) {
    if (o == nullptr) return;
    o->structSize = static_cast<int32_t>(sizeof(HwpRenderOptions));
    o->format = HWPIMG_FORMAT_PNG;
    o->dpi = 96;
    o->jpegQuality = 90;
    o->tiffCompression = HWPIMG_TIFF_LZW;
    o->background = 0xFFFFFFFFu;
    o->pdfVector = 0;
}

// [한글] 파일을 연다 (HWP 5.x, HWPX, HWP 3.x 를 내용으로 판별). 실패하면 *outDoc 은 nullptr.
HwpImgResult HWPIMG_CALL hwpimg_open_file(const char16_t* path, HwpDoc** outDoc) {
    return guard([&] {
        require(path != nullptr && outDoc != nullptr, "path and outDoc must not be null");
        *outDoc = nullptr;
        std::unique_ptr<HwpDoc> d(new HwpDoc());
        d->document = std::shared_ptr<model::Document>(api::DocumentLoader::loadFile(pathOf(path)).release());
        *outDoc = d.release();
    });
}

// [한글] 메모리의 문서 바이트를 연다 (데이터는 복사하므로 호출 뒤 버려도 됨).
HwpImgResult HWPIMG_CALL hwpimg_open_memory(const uint8_t* data, int32_t length, HwpDoc** outDoc) {
    return guard([&] {
        require(data != nullptr && length > 0 && outDoc != nullptr, "data, length and outDoc are required");
        *outDoc = nullptr;
        std::vector<uint8_t> bytes(data, data + length);
        std::unique_ptr<HwpDoc> d(new HwpDoc());
        d->document = std::shared_ptr<model::Document>(api::DocumentLoader::load(bytes).release());
        *outDoc = d.release();
    });
}

// [한글] 암호가 걸린 문서를 연다. 암호가 틀리면 암호 오류 코드.
HwpImgResult HWPIMG_CALL hwpimg_open_file_with_password(const char16_t* path, const char16_t* password,
                                                        HwpDoc** outDoc) {
    return guard([&] {
        require(path != nullptr && password != nullptr && outDoc != nullptr, "path, password and outDoc must not be null");
        *outDoc = nullptr;
        std::unique_ptr<HwpDoc> d(new HwpDoc());
        d->document = std::shared_ptr<model::Document>(
            api::DocumentLoader::loadFile(pathOf(path), pathOf(password)).release());
        *outDoc = d.release();
    });
}

// [한글] 메모리의 암호 문서를 연다.
HwpImgResult HWPIMG_CALL hwpimg_open_memory_with_password(const uint8_t* data, int32_t length,
                                                          const char16_t* password, HwpDoc** outDoc) {
    return guard([&] {
        require(data != nullptr && length > 0 && password != nullptr && outDoc != nullptr,
                "data, length, password and outDoc are required");
        *outDoc = nullptr;
        std::vector<uint8_t> bytes(data, data + length);
        std::unique_ptr<HwpDoc> d(new HwpDoc());
        d->document = std::shared_ptr<model::Document>(api::DocumentLoader::load(bytes, pathOf(password)).release());
        *outDoc = d.release();
    });
}

// [한글] 문서 핸들을 닫는다 (nullptr 도 허용).
void HWPIMG_CALL hwpimg_close(HwpDoc* doc) {
    delete doc;
}

// [한글] 추가 글꼴 폴더를 지정한다 (빈 문자열이면 내장 글꼴만). 이후 쪽 수/그리기는 새 글꼴로 다시 배치한다.
// 컴퓨터에 설치된 글꼴은 쓰지 않는다.
HwpImgResult HWPIMG_CALL hwpimg_set_font_dir(const char16_t* dir) {
    return guard([&] {
        require(dir != nullptr, "dir must not be null");
        std::shared_ptr<font::FontManager> manager = std::make_shared<font::FontManager>();
        if (dir[0] != 0) manager->addFontDirectory(pathOf(dir));
        std::lock_guard<std::mutex> lock(g_fontLock);
        g_fonts = manager;
    });
}

// [한글] 쪽 수 (처음 부르면 쪽 배치를 한다).
HwpImgResult HWPIMG_CALL hwpimg_page_count(HwpDoc* doc, int32_t* outCount) {
    return guard([&] {
        require(doc != nullptr && outCount != nullptr, "doc and outCount are required");
        std::lock_guard<std::mutex> lock(doc->lock);
        *outCount = rendererOf(*doc).pageCount();
    });
}

// [한글] 문서의 텍스트 전체 (NUL 로 끝나는 UTF-16, hwpimg_free_buffer 로 해제).
HwpImgResult HWPIMG_CALL hwpimg_extract_text(HwpDoc* doc, char16_t** outText, int32_t* outLength) {
    return guard([&] {
        require(doc != nullptr && outText != nullptr && outLength != nullptr, "doc, outText and outLength are required");
        std::u16string text = api::TextExtractor::extract(*doc->document);
        char16_t* buf = static_cast<char16_t*>(std::malloc((text.size() + 1) * sizeof(char16_t)));
        if (buf == nullptr) throw std::bad_alloc();
        std::memcpy(buf, text.data(), text.size() * sizeof(char16_t));
        buf[text.size()] = 0;
        *outText = buf;
        *outLength = static_cast<int32_t>(text.size());
    });
}

// [한글] 쪽 하나(0부터)를 옵션 형식으로 파일에 저장한다. 벡터 PDF 옵션이면 그 쪽만 담은 벡터 PDF.
HwpImgResult HWPIMG_CALL hwpimg_render_page_to_file(HwpDoc* doc, int32_t page, const HwpRenderOptions* options,
                                                    const char16_t* outPath) {
    return guard([&] {
        require(doc != nullptr && outPath != nullptr, "doc and outPath are required");
        api::RenderOptions o = optionsOf(options);
        io::FileUtil::writeAll(pathOf(outPath), pageBytes(*doc, page, o));
    });
}

// [한글] 쪽 하나를 메모리 버퍼로 (hwpimg_free_buffer 로 해제).
HwpImgResult HWPIMG_CALL hwpimg_render_page_to_buffer(HwpDoc* doc, int32_t page, const HwpRenderOptions* options,
                                                      uint8_t** outBuffer, int32_t* outLength) {
    return guard([&] {
        require(doc != nullptr && outBuffer != nullptr && outLength != nullptr, "doc, outBuffer and outLength are required");
        *outBuffer = nullptr;
        *outLength = 0;
        api::RenderOptions o = optionsOf(options);
        toBuffer(pageBytes(*doc, page, o), outBuffer, outLength);
    });
}

// [한글] 모든 쪽을 여러 쪽 TIFF 나 PDF 파일 하나로 저장한다. PNG/JPEG 는 쪽마다 따로 저장해야 하므로 InvalidArgument.
HwpImgResult HWPIMG_CALL hwpimg_export_all(HwpDoc* doc, const HwpRenderOptions* options, const char16_t* outPath) {
    return guard([&] {
        require(doc != nullptr && outPath != nullptr, "doc and outPath are required");
        api::RenderOptions o = optionsOf(options);
        require(o.format == api::ImageFormat::Tiff || o.format == api::ImageFormat::Pdf,
                "hwpimg_export_all writes TIFF or PDF; render PNG/JPEG pages one by one");
        std::vector<uint8_t> bytes;
        {
            std::lock_guard<std::mutex> lock(doc->lock);
            bytes = api::DocumentExporter::exportAll(rendererOf(*doc), o, g_maxThreads);
        }
        io::FileUtil::writeAll(pathOf(outPath), bytes);
    });
}

// [한글] 모든 쪽을 쪽마다 파일 하나로 저장한다: 접두어 + 쪽 번호(1부터) + 확장자. 압축은 여러 스레드에서 한다.
HwpImgResult HWPIMG_CALL hwpimg_save_pages(HwpDoc* doc, const HwpRenderOptions* options, const char16_t* pathPrefix,
                                           const char16_t* extension) {
    return guard([&] {
        require(doc != nullptr && pathPrefix != nullptr && extension != nullptr,
                "doc, pathPrefix and extension are required");
        api::RenderOptions o = optionsOf(options);
        require(o.format == api::ImageFormat::Png || o.format == api::ImageFormat::Jpeg,
                "hwpimg_save_pages writes PNG or JPEG; use hwpimg_export_all for TIFF and PDF");
        std::lock_guard<std::mutex> lock(doc->lock);
        api::DocumentExporter::savePages(rendererOf(*doc), o, pathOf(pathPrefix), pathOf(extension), g_maxThreads);
    });
}

// [한글] 문서 하나를 저장할 때 쓸 스레드 수 (0: 자동, 1: 한 스레드).
HwpImgResult HWPIMG_CALL hwpimg_set_max_threads(int32_t count) {
    return guard([&] {
        require(count >= 0 && count <= api::DocumentExporter::MAX_THREADS, "count must be 0..64");
        g_maxThreads = count;
    });
}

// [한글] 글꼴 견본: 글자를 지정한 글꼴·크기(pt)·스타일로 그린 그림 (글꼴 확인용).
HwpImgResult HWPIMG_CALL hwpimg_render_text(const char16_t* text, const char16_t* faceName, double sizePt,
                                            int32_t style, const HwpRenderOptions* options,
                                            uint8_t** outBuffer, int32_t* outLength) {
    return guard([&] {
        require(text != nullptr && outBuffer != nullptr && outLength != nullptr, "text, outBuffer and outLength are required");
        *outBuffer = nullptr;
        *outLength = 0;
        api::RenderOptions o = optionsOf(options);
        std::shared_ptr<font::FontManager> manager = fonts();
        raster::Bitmap bmp = api::TextSampleRenderer::render(*manager, stringOf(text), stringOf(faceName), sizePt,
                                                             (style & HWPIMG_STYLE_BOLD) != 0,
                                                             (style & HWPIMG_STYLE_ITALIC) != 0, o);
        toBuffer(api::ImageExporter::encode(bmp, o), outBuffer, outLength);
    });
}

// [한글] API 가 돌려준 버퍼를 해제한다.
void HWPIMG_CALL hwpimg_free_buffer(void* buffer) {
    std::free(buffer);
}

// [한글] 이 스레드의 마지막 오류 메시지 (다음 API 호출까지 유효).
const char16_t* HWPIMG_CALL hwpimg_last_error(void) {
    return g_lastError.c_str();
}

} // extern "C"
