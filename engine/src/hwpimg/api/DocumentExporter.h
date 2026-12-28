// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.DocumentExporter
//
// [한글] 문서의 모든 쪽을 파일로 저장한다. 쪽 그리기는 한 번에 하나씩, 압축은 여러 스레드에서 함께 한다.
//
// Saves every page of a document. A document's renderer handles one page at a time, but
// compressing the finished picture takes most of the time and depends on nothing else, so that
// part runs on several threads. The output is the same whatever the number of threads.
#pragma once

#include "hwpimg/api/DocumentRenderer.h"
#include "hwpimg/api/RenderOptions.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace api {

class DocumentExporter {
public:
    /// Most threads used when the caller does not choose.
    static const int32_t AUTO_THREADS = 4;
    static const int32_t MAX_THREADS = 64;

    /// One file per page: `prefix` + page number (from 1) + `extension`. `threads` 0 chooses.
    static void savePages(DocumentRenderer& renderer, const RenderOptions& options, const std::string& prefix,
                          const std::string& extension, int32_t threads);

    /// Every page in one TIFF or PDF. `threads` 0 chooses.
    static std::vector<uint8_t> exportAll(DocumentRenderer& renderer, const RenderOptions& options, int32_t threads);

    /// Threads to use for `pages` pages of `pagePixels` pixels when `requested` were asked for.
    static int32_t threadsFor(int32_t requested, int32_t pages, int64_t pagePixels);
};

} // namespace api
} // namespace hwpimg
