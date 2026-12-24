// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// [한글] hwprender: 문서의 쪽을 그림 파일로 그린다 (쪽 배치 확인용 도구).
// 사용법: hwprender <문서> <출력 접두어> [dpi] [첫 쪽] [끝 쪽] [--fonts 폴더] [--list] [--password 암호] [--vector-pdf]
// --audit 는 그림 대신 쪽마다 칸 밖으로 잘린 글자, 겹쳐 찍힌 글자 수와 파일 글자 중 안 그려진 수를 출력한다.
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
#include "hwpimg/render/Device.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/TableRenderer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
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

/// Counts the visible characters of a paragraph list and of everything nested in it
/// (cells, text boxes, headers, footnotes, grouped shapes).
// [한글] 문단 목록과 그 안에 든 모든 것(칸, 글상자, 머리말, 각주, 묶음 개체)의 보이는 글자 수를 센다.
void countText(const std::vector<model::Paragraph>& paras, std::map<int32_t, int64_t>& out);
void countControl(const model::Control& c, std::map<int32_t, int64_t>& out) {
    for (const auto& list : c.lists) countText(list, out);
    for (const auto& ch : c.children) {
        if (ch) countControl(*ch, out);
    }
}
void countText(const std::vector<model::Paragraph>& paras, std::map<int32_t, int64_t>& out) {
    for (const model::Paragraph& p : paras) {
        for (char16_t c : p.text) {
            // [한글] 제어용 글자(U+FFF0 이상)와 '-'(줄 끝 하이픈도 '-' 로 저장됨)는 세지 않는다.
            if (c > 0x20 && c < 0xFFF0 && c != u'-' && c != 0x00A0 && c != 0x2007 && !(c >= 0xD800 && c <= 0xDFFF)) out[c]++;
        }
        for (const auto& c : p.controls) {
            if (c) countControl(*c, out);
        }
    }
}

/// --audit: renders every page with the glyph audit on and reports, per page, characters the
/// clip hid and characters drawn over other characters; then compares the characters drawn
/// with the characters in the file (those never drawn are lost content).
// [한글] --audit: 모든 쪽을 글자 기록을 켜고 그려서, 쪽마다 자르기로 가려진 글자와 다른 글자 위에 겹쳐
// 찍힌 글자를 알린다. 끝으로 그린 글자와 파일의 글자를 글자별로 비교해 한 번도 안 그린 글자 수를 낸다
// (머리말처럼 쪽마다 되풀이되는 글자는 더해지기만 하므로, 모자란 수는 빠진 내용을 뜻한다).
int audit(const model::Document& doc, api::DocumentRenderer& renderer, api::RenderOptions opt) {
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    std::map<int32_t, int64_t> drawn;
    int64_t clippedAll = 0, overlapAll = 0, cutAll = 0;
    int32_t count = renderer.pageCount();
    for (int32_t p = 0; p < count; p++) {
        a.boxes.clear();
        renderer.renderPage(p, opt);
        int64_t clipped = 0, overlap = 0, cut = 0;
        std::vector<const render::Device::GlyphAudit::Box*> vis;
        for (const auto& b : a.boxes) {
            if (b.cut) cut++;
            if (b.clipped) clipped++;
            else {
                drawn[b.codePoint]++;
                vis.push_back(&b);
            }
        }
        // [한글] 겹침: 두 글자 상자가 작은 쪽 넓이의 절반 넘게 겹치고, 같은 자리에 다시 찍은 것(위치가
        // 거의 같음)은 아닐 때. 줄 단위로 정렬해 가까운 것끼리만 비교한다.
        std::sort(vis.begin(), vis.end(), [](const auto* l, const auto* r) { return l->y0 < r->y0; });
        for (size_t i = 0; i < vis.size(); i++) {
            const auto& u = *vis[i];
            double hu = u.y1 - u.y0;
            for (size_t j = i + 1; j < vis.size() && vis[j]->y0 < u.y1; j++) {
                const auto& v = *vis[j];
                double ix = std::min(u.x1, v.x1) - std::max(u.x0, v.x0);
                double iy = std::min(u.y1, v.y1) - std::max(u.y0, v.y0);
                if (ix <= 0 || iy <= 0) continue;
                double small = std::min((u.x1 - u.x0) * hu, (v.x1 - v.x0) * double(v.y1 - v.y0));
                bool same = std::abs(u.x0 - v.x0) < hu * 0.15 && std::abs(u.y0 - v.y0) < hu * 0.15;
                if (!same && ix * iy > small * 0.5) {
                    overlap++;
                    break;
                }
            }
        }
        clippedAll += clipped;
        overlapAll += overlap;
        cutAll += cut;
        if (clipped > 0 || overlap > 0 || cut > 0)
            std::printf("page %d clipped %lld overlap %lld cut %lld\n", p + 1, (long long)clipped, (long long)overlap, (long long)cut);
    }
    a.enabled = false;
    std::map<int32_t, int64_t> inFile;
    for (const model::Section& s : doc.sections) countText(s.paragraphs, inFile);
    int64_t total = 0, missing = 0;
    for (const auto& kv : inFile) {
        total += kv.second;
        auto it = drawn.find(kv.first);
        int64_t d = it == drawn.end() ? 0 : it->second;
        if (d < kv.second) {
            missing += kv.second - d;
            // [한글] HWPAUDIT_DETAIL 이 있으면 모자란 글자를 하나씩 보인다.
            if (std::getenv("HWPAUDIT_DETAIL") != nullptr) std::printf("missing U+%04X %lld\n", kv.first, (long long)(kv.second - d));
        }
    }
    // [한글] 같은 글자가 파일보다 많이 찍힌 수(머리말·쪽 번호처럼 되풀이되는 글자도 들어간다)와
    // 쪽이나 단 끝에서 가로질러 잘린 글자 수(나뉜 줄이 양쪽에 걸쳐 찍힌 경우)를 함께 보인다.
    int64_t extra = 0;
    for (const auto& kv : drawn) {
        auto it = inFile.find(kv.first);
        int64_t f = it == inFile.end() ? 0 : it->second;
        if (kv.second > f) extra += kv.second - f;
    }
    std::printf("audit pages %d chars %lld missing %lld clipped %lld overlap %lld cut %lld extra %lld\n", count,
                (long long)total, (long long)missing, (long long)clippedAll, (long long)overlapAll, (long long)cutAll,
                (long long)extra);
    return 0;
}
} // namespace

// [한글] 실제 본체 (인수는 UTF-8). 설치된 글꼴은 쓰지 않고 내장 글꼴(+--fonts 폴더)만 쓴다.
int utf8Main(int argc, char** argv) {
    std::vector<const char*> args;
    const char* fontDir = nullptr;
    bool listPages = false;
    bool vectorPdf = false;
    bool auditPages = false;
    bool builtinFonts = false;
    std::string password;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--fonts") == 0 && i + 1 < argc) fontDir = argv[++i];
        else if (std::strcmp(argv[i], "--list") == 0) listPages = true;
        else if (std::strcmp(argv[i], "--vector-pdf") == 0) vectorPdf = true;
        else if (std::strcmp(argv[i], "--audit") == 0) auditPages = true;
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
        if (auditPages) return audit(*doc, renderer, opt);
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
