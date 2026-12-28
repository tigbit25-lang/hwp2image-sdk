// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/api/DocumentExporter.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/io/FileUtil.h"

#include <algorithm>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

namespace hwpimg {
namespace api {

namespace {

/// Pixels of pages being worked on at the same time (about 7 bytes of memory per pixel).
// [한글] 동시에 다루는 쪽의 화소 수 상한. 고해상도에서 스레드 수만큼 큰 그림이 쌓여 메모리가 모자라지 않게 한다.
const int64_t MAX_PIXELS_IN_FLIGHT = 40LL * 1000 * 1000;

// [한글] 쪽을 차례로 그려 일꾼 스레드에 나눠 준다. 그리기는 renderLock 을 쥔 스레드 하나만 하고(DocumentRenderer 는
// 한 번에 한 쪽만 그릴 수 있다), 그린 그림은 그 스레드가 이어서 처리(work)한다. 어느 쪽에서든 오류가 나면 남은 쪽을
// 시작하지 않고, 앞쪽의 오류를 다시 던진다.
class PageLoop {
public:
    PageLoop(DocumentRenderer& renderer, const RenderOptions& options, int32_t pages,
             std::function<void(int32_t, const raster::Bitmap&)> work)
        : renderer_(renderer), options_(options), pages_(pages), work_(std::move(work)) {}

    void run(int32_t threads) {
        std::vector<std::thread> helpers;
        try {
            for (int32_t i = 1; i < threads; i++) helpers.emplace_back([this] { loop(); });
        } catch (const std::system_error&) {
            // No more threads to be had: the ones that started and this one do the work.
        }
        loop();
        for (std::thread& t : helpers) t.join();
        if (error_) std::rethrow_exception(error_);
    }

private:
    void loop() {
        for (;;) {
            int32_t page = -1;
            try {
                std::unique_lock<std::mutex> guard(renderLock_);
                if (next_ >= pages_) return;
                page = next_++;
                raster::Bitmap bmp = renderer_.renderPage(page, options_);
                guard.unlock();
                work_(page, bmp);
            } catch (...) {
                fail(page);
                return;
            }
        }
    }

    void fail(int32_t page) {
        std::lock_guard<std::mutex> guard(renderLock_);
        next_ = pages_;
        if (!error_ || page < errorPage_) {
            error_ = std::current_exception();
            errorPage_ = page;
        }
    }

    DocumentRenderer& renderer_;
    const RenderOptions& options_;
    int32_t pages_;
    std::function<void(int32_t, const raster::Bitmap&)> work_;
    std::mutex renderLock_;
    int32_t next_ = 0;
    int32_t errorPage_ = 0;
    std::exception_ptr error_;
};

// [한글] 가장 큰 쪽의 화소 수 (문서 안에서 쪽마다 용지가 다를 수 있음).
int64_t largestPage(DocumentRenderer& renderer, const RenderOptions& options, int32_t pages) {
    int64_t most = 1;
    for (int32_t i = 0; i < pages; i++) {
        int32_t w = 0;
        int32_t h = 0;
        renderer.pageSize(i, options.dpi, w, h);
        most = std::max(most, static_cast<int64_t>(w) * h);
    }
    return most;
}

} // namespace

// [한글] 쓸 스레드 수: 요청이 0이면 CPU 수에 맞추되 AUTO_THREADS 까지. 쪽 수와 메모리 상한을 넘지 않게 줄인다.
int32_t DocumentExporter::threadsFor(int32_t requested, int32_t pages, int64_t pagePixels) {
    int32_t n = requested;
    if (n <= 0) n = std::min(AUTO_THREADS + 0, static_cast<int32_t>(std::thread::hardware_concurrency()));
    n = std::min(n, MAX_THREADS + 0);
    n = std::min(n, pages);
    n = static_cast<int32_t>(std::min<int64_t>(n, MAX_PIXELS_IN_FLIGHT / std::max<int64_t>(1, pagePixels)));
    return std::max(1, n);
}

// [한글] 쪽마다 파일 하나씩 저장한다.
void DocumentExporter::savePages(DocumentRenderer& renderer, const RenderOptions& options, const std::string& prefix,
                                 const std::string& extension, int32_t threads) {
    options.validate();
    int32_t pages = renderer.pageCount();
    PageLoop loop(renderer, options, pages, [&](int32_t page, const raster::Bitmap& bmp) {
        io::FileUtil::writeAll(prefix + std::to_string(page + 1) + extension, ImageExporter::encode(bmp, options));
    });
    loop.run(threadsFor(threads, pages, largestPage(renderer, options, pages)));
}

// [한글] 모든 쪽을 TIFF 나 PDF 하나로. 압축은 끝나는 순서가 뒤바뀔 수 있으므로 앞쪽이 다 붙을 때까지 모아 두었다가 쪽 순서로 붙인다.
std::vector<uint8_t> DocumentExporter::exportAll(DocumentRenderer& renderer, const RenderOptions& options,
                                                 int32_t threads) {
    options.validate();
    int32_t pages = renderer.pageCount();
    if (options.format == ImageFormat::Pdf && options.vectorPdf) return renderer.renderVectorPdf(0, pages - 1, options);
    ImageExporter exporter(options);
    std::mutex appendLock;
    std::map<int32_t, codec::EncodedPage> waiting;
    int32_t appended = 0;
    PageLoop loop(renderer, options, pages, [&](int32_t page, const raster::Bitmap& bmp) {
        codec::EncodedPage encoded = exporter.encodePage(bmp);
        std::lock_guard<std::mutex> guard(appendLock);
        waiting.emplace(page, std::move(encoded));
        for (auto it = waiting.find(appended); it != waiting.end(); it = waiting.find(appended)) {
            exporter.append(it->second);
            waiting.erase(it);
            appended++;
        }
    });
    loop.run(threadsFor(threads, pages, largestPage(renderer, options, pages)));
    return exporter.finish();
}

} // namespace api
} // namespace hwpimg
