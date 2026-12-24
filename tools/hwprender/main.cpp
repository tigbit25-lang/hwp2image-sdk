// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// [한글] hwprender: 문서의 쪽을 그림 파일로 그린다 (쪽 배치 확인용 도구).
// 사용법: hwprender <문서> <출력 접두어> [dpi] [첫 쪽] [끝 쪽] [--fonts 폴더] [--list] [--password 암호] [--vector-pdf]
// --list 는 그림 대신 쪽마다 어떤 문단·줄·개체가 놓였는지와 본문/용지 아래로 넘친 것을 출력한다.
// 종료 코드: 0 성공, 1 변환 오류, 2 인수 오류.
// hwprender: renders the pages of a document to image files. Used to check the layout.
//   hwprender <file.hwp|file.hwpx> <output-prefix> [dpi] [first-page] [last-page] [--fonts <dir> | --builtin-fonts]
//             [--list] [--password <pw>] [--vector-pdf]
// Writes <output-prefix>-NN.png (1-based page numbers), or with --vector-pdf one <output-prefix>.pdf
// with text and shapes as vectors.
#include "hwpimg/HwpException.h"
#include "hwpimg/api/DocumentLoader.h"
#include "hwpimg/api/DocumentRenderer.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/layout/Paginator.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/TableRenderer.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace hwpimg;

namespace {
/// Text for the listing; with HWPDUMP_NOTEXT set (private files) only its shape is shown.
// [한글] 목록 출력용 문단 텍스트. HWPDUMP_NOTEXT 환경 변수가 있으면(내부 문서) 글자를 # 로 가려 모양만 보인다.
std::string shown(std::u16string t) {
    if (std::getenv("HWPDUMP_NOTEXT") != nullptr) {
        for (char16_t& c : t) {
            if (c > 0x20 && c != 0xFFFC) c = u'#';
        }
    }
    return hwpimg::io::FileUtil::utf16ToUtf8(t);
}
} // namespace

// [한글] 실제 본체 (인수는 UTF-8). 설치된 글꼴은 쓰지 않고 내장 글꼴(+--fonts 폴더)만 쓴다.
int utf8Main(int argc, char** argv) {
    std::vector<const char*> args;
    const char* fontDir = nullptr;
    bool listPages = false;
    bool vectorPdf = false;
    bool builtinFonts = false;
    std::string password;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--fonts") == 0 && i + 1 < argc) fontDir = argv[++i];
        else if (std::strcmp(argv[i], "--list") == 0) listPages = true;
        else if (std::strcmp(argv[i], "--vector-pdf") == 0) vectorPdf = true;
        else if (std::strcmp(argv[i], "--builtin-fonts") == 0) builtinFonts = true;
        else if (std::strcmp(argv[i], "--password") == 0 && i + 1 < argc) password = argv[++i];
        else args.push_back(argv[i]);
    }
    if (args.size() < 2) {
        std::fprintf(stderr, "usage: hwprender <file> <output-prefix> [dpi] [first] [last] [--fonts dir] [--password pw]\n");
        return 2;
    }
    try {
        auto t0 = std::chrono::steady_clock::now();
        std::shared_ptr<const model::Document> doc(api::DocumentLoader::loadFile(args[0], password).release());
        auto fonts = std::make_shared<font::FontManager>();
        // Built-in fonts, plus a folder only when one is named (installed fonts are never used;
        // --builtin-fonts is kept for old scripts and changes nothing).
        if (fontDir != nullptr && !builtinFonts) fonts->addFontDirectory(fontDir);
        if (listPages) {
            // Which paragraphs and segments land on each page.
            render::RenderContext ctx(*doc, *fonts);
            layout::Paginator paginator(ctx);
            std::vector<layout::PageLayout> pages = paginator.paginate();
            if (std::getenv("HWPCHECK") != nullptr) {
                // Lines and objects that run past the body / paper bottom.
                for (size_t i = 0; i < pages.size(); i++) {
                    const layout::PageLayout& pg = pages[i];
                    double bodyBottom = pg.bodyY + pg.bodyHeight;
                    double paper = pg.pageDef.paperHeight();
                    for (const auto& ln : pg.lines) {
                        const auto& segs = ctx.lineSegs(*ln.para, ln.width);
                        if (ln.seg >= static_cast<int32_t>(segs.size())) continue;
                        bool blank = ln.para->text.find_first_not_of(u" \t\r\n") == std::u16string::npos;
                        double bottom = ln.y + segs[static_cast<size_t>(ln.seg)].lineHeight;
                        if (!blank && bottom > bodyBottom + 300 && ln.noteNumber == 0)
                            std::printf("LINE_OVER page %d by %.0f\n", static_cast<int>(i + 1), bottom - bodyBottom);
                    }
                    for (const auto& bl : pg.blocks) {
                        if (bl.control == nullptr) continue;
                        const model::ObjectPlacement* pl = render::LineLayout::placementOf(*bl.control);
                        if (pl == nullptr) continue;
                        double h = pl->height;
                        if (bl.control->kind() == model::ControlKind::Table) {
                            const auto& t = static_cast<const model::TableControl&>(*bl.control);
                            double full = render::TableRenderer::geometry(ctx, t).rowY.back();
                            h = bl.sliceBottom >= 0 ? bl.sliceBottom - bl.sliceTop + bl.headerHeight : full - std::max(0.0, bl.sliceTop);
                        }
                        if (bl.y + h > paper + 300)
                            std::printf("BLOCK_OVER page %d kind %d by %.0f\n", static_cast<int>(i + 1), static_cast<int>(bl.control->kind()), bl.y + h - paper);
                    }
                }
                return 0;
            }
            for (size_t i = 0; i < pages.size(); i++) {
                const layout::PageLayout& pg = pages[i];
                std::printf("page %d (no %d) s%d body %.0f: %d lines, %d blocks", static_cast<int>(i + 1), pg.pageNumber, pg.sectionIndex, pg.bodyHeight,
                            static_cast<int>(pg.lines.size()), static_cast<int>(pg.blocks.size()));
                if (!pg.lines.empty()) {
                    const auto& secParas = doc->sections[static_cast<size_t>(pg.sectionIndex)].paragraphs;
                    long a = pg.lines.front().para - secParas.data();
                    long b = pg.lines.back().para - secParas.data();
                    std::printf(" P%ld.%d y=%.0f .. P%ld.%d y=%.0f", a, pg.lines.front().seg, pg.lines.front().y - pg.bodyY,
                                b, pg.lines.back().seg, pg.lines.back().y - pg.bodyY);
                }
                for (const auto& bl : pg.blocks) {
                    // Owning top-level paragraph, when there is one.
                    long owner = -1;
                    const auto& paras = doc->sections[static_cast<size_t>(pg.sectionIndex)].paragraphs;
                    for (size_t k = 0; k < paras.size() && owner < 0; k++) {
                        for (const auto& c : paras[k].controls) {
                            if (c.get() == bl.control) owner = static_cast<long>(k);
                        }
                    }
                    std::printf(" [blk P%ld %.0f-%.0f x=%.0f y=%.0f]", owner, bl.sliceTop, bl.sliceBottom, bl.x - pg.bodyX, bl.y - pg.bodyY);
                }
                for (const auto& ln : pg.lines) {
                    if (ln.para->text.find_first_not_of(u" \t\uFFFC") == std::u16string::npos) continue;
                    size_t from = 0;
                    if (std::getenv("HWPLIST_LINESTART") != nullptr) {
                        const auto& segs = ctx.lineSegs(*ln.para, ln.width);
                        if (ln.seg < static_cast<int32_t>(segs.size())) from = static_cast<size_t>(segs[static_cast<size_t>(ln.seg)].textStart);
                        if (from > ln.para->text.size()) from = 0;
                    }
                    std::printf(" \"%s\"", shown(ln.para->text.substr(from, 12)).c_str());
                    break;
                }
                std::printf("\n");
                if (std::getenv("HWPLIST_LINES") != nullptr) {
                    const auto& secParas = doc->sections[static_cast<size_t>(pg.sectionIndex)].paragraphs;
                    for (const auto& ln : pg.lines) {
                        long pi = ln.para - secParas.data();
                        const auto& segs = ctx.lineSegs(*ln.para, ln.width);
                        int32_t lh = ln.seg < static_cast<int32_t>(segs.size()) ? segs[static_cast<size_t>(ln.seg)].lineHeight : -1;
                        int32_t ls = ln.seg < static_cast<int32_t>(segs.size()) ? segs[static_cast<size_t>(ln.seg)].lineSpacing : -1;
                        int32_t svp = ln.seg < static_cast<int32_t>(segs.size()) ? segs[static_cast<size_t>(ln.seg)].vertPos : -1;
                        std::printf("    P%ld.%d y=%.0f vp=%d lh=%d ls=%d \"%s\"\n", pi, ln.seg, ln.y - pg.bodyY, svp, lh, ls,
                                    shown(ln.para->text.substr(0, 10)).c_str());
                    }
                }
            }
            return 0;
        }
        api::DocumentRenderer renderer(doc, fonts);
        api::RenderOptions opt;
        opt.dpi = args.size() > 2 ? std::atoi(args[2]) : 96;
        int32_t count = renderer.pageCount();
        int32_t first = args.size() > 3 ? std::atoi(args[3]) : 1;
        int32_t last = args.size() > 4 ? std::atoi(args[4]) : count;
        auto t1 = std::chrono::steady_clock::now();
        std::fprintf(stderr, "%d pages, layout %.0f ms\n", count,
                     std::chrono::duration<double, std::milli>(t1 - t0).count());
        if (vectorPdf) {
            opt.format = api::ImageFormat::Pdf;
            opt.vectorPdf = true;
            if (last > count) last = count;
            io::FileUtil::writeAll(std::string(args[1]) + ".pdf", renderer.renderVectorPdf(first - 1, last - 1, opt));
            last = 0;
        }
        for (int32_t p = first; p <= last && p <= count; p++) {
            raster::Bitmap bmp = renderer.renderPage(p - 1, opt);
            char name[32];
            std::snprintf(name, sizeof(name), "-%02d.png", p);
            io::FileUtil::writeAll(std::string(args[1]) + name, api::ImageExporter::encode(bmp, opt));
        }
        auto t2 = std::chrono::steady_clock::now();
        std::fprintf(stderr, "render %.0f ms\n", std::chrono::duration<double, std::milli>(t2 - t1).count());
        return 0;
    } catch (const HwpException& e) {
        std::fprintf(stderr, "error %d: %s\n", static_cast<int>(e.code()), e.what());
        return 1;
    }
}

// Arguments in UTF-8 on every platform: Windows passes them in the ANSI code page to main(),
// so a path with Korean in it would not open; wmain() gets them as UTF-16.
#ifdef _WIN32
// [한글] 윈도우: 한글 경로를 열 수 있도록 UTF-16 인수를 받아 UTF-8 로 바꿔 넘긴다.
int wmain(int argc, wchar_t** wargv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; i++) {
        std::u16string w;
        for (const wchar_t* p = wargv[i]; *p != 0; p++) w.push_back(static_cast<char16_t>(*p));
        args.push_back(hwpimg::io::FileUtil::utf16ToUtf8(w));
    }
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    return utf8Main(argc, argv.data());
}
#else
int main(int argc, char** argv) { return utf8Main(argc, argv); }
#endif
