// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// C API over the engine. This is the only translation unit that knows about DLL
// exports; it contains no Windows API calls.
#include "hwpimg.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/api/DocumentLoader.h"
#include "hwpimg/api/DocumentRenderer.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/api/TextSampleRenderer.h"
#include "hwpimg/api/TextExtractor.h"
#include "hwpimg/font/FontManager.h"
#include "hwpimg/io/FileUtil.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>

using namespace hwpimg;

struct HwpDoc {
    std::shared_ptr<model::Document> document;
    // Layout and render state; rebuilt when the process-wide fonts change.
    std::mutex lock;
    std::shared_ptr<font::FontManager> fonts;
    std::unique_ptr<api::DocumentRenderer> renderer;
};

namespace {

thread_local std::u16string g_lastError;
// Fonts are process-wide: the embedded fonts, plus the folder from hwpimg_set_font_dir when one
// is set. Fonts installed on the computer are never used, so Windows and Linux give the same
// output. (컴퓨터에 설치된 글꼴은 쓰지 않는다: 윈도우와 리눅스에서 결과가 같아야 한다.)
std::mutex g_fontLock;
std::shared_ptr<font::FontManager> g_fonts;

std::shared_ptr<font::FontManager> fonts() {
    std::lock_guard<std::mutex> lock(g_fontLock);
    if (!g_fonts) {
        g_fonts = std::make_shared<font::FontManager>();
    }
    return g_fonts;
}

void setError(const std::string& utf8) {
    g_lastError = io::FileUtil::utf8ToUtf16(utf8);
}

std::string pathOf(const char16_t* p) {
    std::u16string s;
    while (*p != 0) s.push_back(*p++);
    return io::FileUtil::utf16ToUtf8(s);
}

/// Runs `body`, converting exceptions into result codes.
template <typename F>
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

void require(bool cond, const char* message) {
    if (!cond) throw HwpException(ErrorCode::InvalidArgument, message);
}

std::u16string stringOf(const char16_t* p) {
    std::u16string s;
    if (p != nullptr) {
        while (*p != 0) s.push_back(*p++);
    }
    return s;
}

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

void toBuffer(const std::vector<uint8_t>& data, uint8_t** outBuffer, int32_t* outLength) {
    uint8_t* buf = static_cast<uint8_t*>(std::malloc(data.empty() ? 1 : data.size()));
    if (buf == nullptr) throw std::bad_alloc();
    if (!data.empty()) std::memcpy(buf, data.data(), data.size());
    *outBuffer = buf;
    *outLength = static_cast<int32_t>(data.size());
}

/// The document's renderer for the current fonts. Call with doc->lock held.
api::DocumentRenderer& rendererOf(HwpDoc& doc) {
    std::shared_ptr<font::FontManager> current = fonts();
    if (!doc.renderer || doc.fonts != current) {
        doc.fonts = current;
        doc.renderer.reset(new api::DocumentRenderer(doc.document, current));
    }
    return *doc.renderer;
}

} // namespace

extern "C" {

int32_t HWPIMG_CALL hwpimg_api_version(void) {
    return HWPIMG_API_VERSION;
}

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

HwpImgResult HWPIMG_CALL hwpimg_open_file(const char16_t* path, HwpDoc** outDoc) {
    return guard([&] {
        require(path != nullptr && outDoc != nullptr, "path and outDoc must not be null");
        *outDoc = nullptr;
        std::unique_ptr<HwpDoc> d(new HwpDoc());
        d->document = std::shared_ptr<model::Document>(api::DocumentLoader::loadFile(pathOf(path)).release());
        *outDoc = d.release();
    });
}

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

void HWPIMG_CALL hwpimg_close(HwpDoc* doc) {
    delete doc;
}

HwpImgResult HWPIMG_CALL hwpimg_set_font_dir(const char16_t* dir) {
    return guard([&] {
        require(dir != nullptr, "dir must not be null");
        std::shared_ptr<font::FontManager> manager = std::make_shared<font::FontManager>();
        if (dir[0] != 0) manager->addFontDirectory(pathOf(dir));
        std::lock_guard<std::mutex> lock(g_fontLock);
        g_fonts = manager;
    });
}

HwpImgResult HWPIMG_CALL hwpimg_page_count(HwpDoc* doc, int32_t* outCount) {
    return guard([&] {
        require(doc != nullptr && outCount != nullptr, "doc and outCount are required");
        std::lock_guard<std::mutex> lock(doc->lock);
        *outCount = rendererOf(*doc).pageCount();
    });
}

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

HwpImgResult HWPIMG_CALL hwpimg_render_page_to_file(HwpDoc* doc, int32_t page, const HwpRenderOptions* options,
                                                    const char16_t* outPath) {
    return guard([&] {
        require(doc != nullptr && outPath != nullptr, "doc and outPath are required");
        api::RenderOptions o = optionsOf(options);
        std::vector<uint8_t> bytes;
        {
            std::lock_guard<std::mutex> lock(doc->lock);
            if (o.format == api::ImageFormat::Pdf && o.vectorPdf) {
                bytes = rendererOf(*doc).renderVectorPdf(page, page, o);
            } else {
                raster::Bitmap bmp = rendererOf(*doc).renderPage(page, o);
                bytes = api::ImageExporter::encode(bmp, o);
            }
        }
        io::FileUtil::writeAll(pathOf(outPath), bytes);
    });
}

HwpImgResult HWPIMG_CALL hwpimg_render_page_to_buffer(HwpDoc* doc, int32_t page, const HwpRenderOptions* options,
                                                      uint8_t** outBuffer, int32_t* outLength) {
    return guard([&] {
        require(doc != nullptr && outBuffer != nullptr && outLength != nullptr, "doc, outBuffer and outLength are required");
        *outBuffer = nullptr;
        *outLength = 0;
        api::RenderOptions o = optionsOf(options);
        std::lock_guard<std::mutex> lock(doc->lock);
        if (o.format == api::ImageFormat::Pdf && o.vectorPdf) {
            toBuffer(rendererOf(*doc).renderVectorPdf(page, page, o), outBuffer, outLength);
            return;
        }
        raster::Bitmap bmp = rendererOf(*doc).renderPage(page, o);
        toBuffer(api::ImageExporter::encode(bmp, o), outBuffer, outLength);
    });
}

HwpImgResult HWPIMG_CALL hwpimg_export_all(HwpDoc* doc, const HwpRenderOptions* options, const char16_t* outPath) {
    return guard([&] {
        require(doc != nullptr && outPath != nullptr, "doc and outPath are required");
        api::RenderOptions o = optionsOf(options);
        require(o.format == api::ImageFormat::Tiff || o.format == api::ImageFormat::Pdf,
                "hwpimg_export_all writes TIFF or PDF; render PNG/JPEG pages one by one");
        std::vector<uint8_t> bytes;
        {
            std::lock_guard<std::mutex> lock(doc->lock);
            api::DocumentRenderer& r = rendererOf(*doc);
            if (o.format == api::ImageFormat::Pdf && o.vectorPdf) {
                int32_t pages = r.pageCount();
                bytes = r.renderVectorPdf(0, pages - 1, o);
                io::FileUtil::writeAll(pathOf(outPath), bytes);
                return;
            }
            api::ImageExporter exporter(o);
            int32_t count = r.pageCount();
            for (int32_t i = 0; i < count; i++) exporter.addPage(r.renderPage(i, o));
            bytes = exporter.finish();
        }
        io::FileUtil::writeAll(pathOf(outPath), bytes);
    });
}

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

void HWPIMG_CALL hwpimg_free_buffer(void* buffer) {
    std::free(buffer);
}

const char16_t* HWPIMG_CALL hwpimg_last_error(void) {
    return g_lastError.c_str();
}

} // extern "C"
