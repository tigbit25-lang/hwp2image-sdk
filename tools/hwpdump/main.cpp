// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// [한글] hwpdump: 문서 정보와 추출 텍스트를 출력한다 (파서 확인용 도구).
// 사용법: hwpdump <문서> [--info | --records <스트림>]. --records 는 HWP 5 스트림의 레코드 트리를 출력한다.
// hwpdump: prints document info and extracted text. Used to check the parsers.
//   hwpdump <file.hwp|file.hwpx> [--info]
#include "hwpimg/HwpException.h"
#include "hwpimg/api/DocumentLoader.h"
#include "hwpimg/api/TextExtractor.h"
#include "hwpimg/hwp/Record.h"
#include "hwpimg/io/CfbReader.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/io/Inflate.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace hwpimg;

namespace {
// [한글] 레코드 트리를 들여쓰기로 출력 (태그, 크기, 컨트롤 ID).
void printRecords(const std::vector<std::shared_ptr<hwp::Record>>& recs, const std::vector<uint8_t>& buf, int depth) {
    for (const auto& r : recs) {
        std::printf("%*s tag=0x%02X size=%d", depth * 2, "", r->tag, r->size);
        if (r->tag == hwp::HwpTag::CTRL_HEADER && r->size >= 4) {
            std::printf(" ctrl='%c%c%c%c'", buf[r->offset + 3], buf[r->offset + 2], buf[r->offset + 1], buf[r->offset]);
        }
        std::printf("\n");
        printRecords(r->children, buf, depth + 1);
    }
}

/// hwpdump <file.hwp> --records <stream>: prints the record tree of a stream (e.g. BodyText/Section0).
// [한글] HWP 5 파일의 스트림 하나를 풀어 레코드를 출력한다.
int dumpRecords(const char* path, const char* stream) {
    io::CfbReader cfb(io::FileUtil::readAll(path));
    std::vector<uint8_t> header = cfb.readStream("FileHeader");
    std::vector<uint8_t> raw = cfb.readStream(stream);
    std::vector<uint8_t> buf = (header[36] & 1) != 0 ? io::Inflate::inflateRaw(raw) : raw;
    printRecords(hwp::Record::readTree(buf), buf, 0);
    return 0;
}
// [한글] 개체 배치·모양 정보 출력.
void dumpGeometry(const model::Control& c, int depth) {
    const model::ShapeGeometry* g = nullptr;
    if (auto* gc = dynamic_cast<const model::GenericControl*>(&c)) g = &gc->geometry;
    else if (auto* pc = dynamic_cast<const model::PictureControl*>(&c)) g = &pc->geometry;
    if (g == nullptr || (c.kind() != model::ControlKind::Shape && c.kind() != model::ControlKind::Picture)) return;
    std::printf("%*s    shape type=%d group=%d org=%dx%d cur=%dx%d m=[%.3f %.3f %.0f; %.3f %.3f %.0f] line=%d/%d/%06x fill=%lld/%06x a=%d pts=%d",
                depth * 2, "", g->type, g->inGroup ? 1 : 0, g->originalWidth, g->originalHeight, g->currentWidth,
                g->currentHeight, g->matrix[0],
                g->matrix[1], g->matrix[2], g->matrix[3], g->matrix[4], g->matrix[5], g->lineType, g->lineWidth,
                g->lineColor & 0xFFFFFF, static_cast<long long>(g->fill.fillType), g->fill.backgroundColor & 0xFFFFFF,
                g->fillAlpha, static_cast<int>(g->points.size() / 2));
    for (size_t k = 0; k + 1 < g->points.size() && k < 12; k += 2) std::printf(" (%d,%d)", g->points[k], g->points[k + 1]);
    std::printf("\n");
    for (const auto& ch : c.children) dumpGeometry(*ch, depth + 1);
}

// [한글] 컨트롤 종류 이름.
const char* kindName(model::ControlKind k) {
    static const char* names[] = {"unknown", "secd", "cold", "tbl", "pic", "shape", "head", "foot",
                                  "fn", "en", "atno", "pgnp", "pghd", "nwno", "eqed", "tcps", "other"};
    return names[static_cast<int>(k)];
}

const model::DocInfo* gInfo = nullptr;

// Symbols (boxes, check marks, arrows, circled numbers, private-use pieces) stay visible in
// structure-only dumps: they carry layout, not content.
// [한글] 출력 시 코드로 보여 줄 기호 글자인지.
bool isSymbol(char16_t c) {
    return (c >= 0x2190 && c <= 0x2BFF) || (c >= 0x3200 && c <= 0x33FF) || (c >= 0xD800 && c <= 0xDFFF) ||
           (c >= 0xE000 && c <= 0xF8FF) || c == model::FIELD_CHAR;
}

// [한글] 문단과 컨트롤(표 칸, 글상자 등 안의 문단 포함)을 들여쓰기로 출력한다.
void dumpParagraphs(const std::vector<model::Paragraph>& paras, int depth) {
    for (size_t pi = 0; pi < paras.size(); pi++) {
        const model::Paragraph& p = paras[pi];
        std::u16string t = p.text.substr(0, 24);
        bool noText = std::getenv("HWPDUMP_NOTEXT") != nullptr;  // structure only, for private files
        for (char16_t& c : t) {
            if (c < 0x20) c = u'^';
            else if (noText && c != model::OBJECT_CHAR && c != u' ' && !isSymbol(c)) c = u'#';
        }
        std::printf("%*sP%d ps=%d bt=%d len=%d \"%s\"\n", depth * 2, "", static_cast<int>(pi), p.paraShapeId,
                    p.breakType, static_cast<int>(p.text.size()), io::FileUtil::utf16ToUtf8(t).c_str());
        if (gInfo != nullptr && p.paraShapeId < static_cast<int>(gInfo->paraShapes.size())) {
            const model::ParaShape& ps = gInfo->paraShapes[static_cast<size_t>(p.paraShapeId)];
            std::printf("%*s  shape ls=%d/%d L=%d R=%d I=%d sb=%d sa=%d align=%d attr1=%llx\n", depth * 2, "", static_cast<int>(ps.lineSpacingType),
                        ps.lineSpacing, ps.leftMargin, ps.rightMargin, ps.indent, ps.spacingBefore, ps.spacingAfter,
                        static_cast<int>(ps.align()), static_cast<unsigned long long>(ps.attr1));
        }
        if (gInfo != nullptr && !p.text.empty()) {
            std::printf("%*s  runs", depth * 2, "");
            for (const model::CharShapeRun& run : p.charShapeRuns) {
                const model::CharShape& cs = gInfo->charShapes[static_cast<size_t>(run.charShapeId)];
                int face = cs.faceIds[0];
                std::string name = face < static_cast<int>(gInfo->faceNames[0].size())
                    ? io::FileUtil::utf16ToUtf8(gInfo->faceNames[0][static_cast<size_t>(face)].name) : "?";
                // The Latin slot's face when it differs from the Hangul one.
                int latin = cs.faceIds[1];
                std::string latinName = latin < static_cast<int>(gInfo->faceNames[1].size())
                    ? io::FileUtil::utf16ToUtf8(gInfo->faceNames[1][static_cast<size_t>(latin)].name) : "";
                if (latinName == name) latinName.clear();
                std::printf(" %d:cs%d(%s%s%s %d%s r%d s%d%s)", run.start, run.charShapeId, name.c_str(),
                            latinName.empty() ? "" : "/", latinName.c_str(), cs.baseSize, cs.bold() ? " b" : "",
                            cs.ratios[0], cs.spacings[0], cs.italic() ? " i" : "");
                // Latin slot ratio, spacing, relative size and offset when they differ.
                if (cs.ratios[1] != cs.ratios[0] || cs.spacings[1] != cs.spacings[0] ||
                    cs.relSizes[1] != cs.relSizes[0] || cs.offsets[1] != cs.offsets[0]) {
                    std::printf("[latin r%d s%d z%d o%d]", cs.ratios[1], cs.spacings[1], cs.relSizes[1], cs.offsets[1]);
                }
            }
            std::printf("\n");
        }
        for (const model::LineSeg& l : p.lineSegs) {
            std::printf("%*s  seg ts=%d vp=%d lh=%d th=%d bg=%d ls=%d cs=%d sw=%d f=%llx\n", depth * 2, "",
                        l.textStart, l.vertPos, l.lineHeight, l.textHeight, l.baselineGap, l.lineSpacing,
                        l.columnStart, l.segmentWidth, static_cast<unsigned long long>(l.flags));
        }
        for (const auto& c : p.controls) {
            std::printf("%*s  ctrl %s", depth * 2, "", kindName(c->kind()));
            const model::ObjectPlacement* pl = nullptr;
            if (c->kind() == model::ControlKind::ColumnDef) {
                if (const auto* cd = dynamic_cast<const model::GenericControl*>(c.get())) {
                    std::printf(" n=%d type=%d gap=%d", cd->columnCount, cd->columnType, cd->columnGap);
                    for (size_t k = 0; k < cd->columnWidths.size(); k++) std::printf(" w%d=%d/%d", static_cast<int>(k), cd->columnWidths[k], cd->columnGaps[k]);
                }
            }
            if (c->kind() == model::ControlKind::Compose) {
                if (const auto* cp = dynamic_cast<const model::GenericControl*>(c.get())) {
                    std::printf(" frame=%d", cp->composeFrame);
                    for (char16_t ch : cp->composeText) std::printf(" U+%04X", static_cast<unsigned>(ch));
                }
            }
            if (c->kind() == model::ControlKind::Table) {
                auto* t = static_cast<const model::TableControl*>(c.get());
                pl = &t->placement;
                std::printf(" %dx%d cells=%d pad=%d,%d,%d,%d pb=%d", t->rows, t->cols, static_cast<int>(t->cells.size()),
                            t->padding[0], t->padding[1], t->padding[2], t->padding[3], t->pageBreak);
                for (const model::TableControl::Zone& z : t->zones) {
                    std::printf(" zone r%d-%d c%d-%d bf=%d", z.row0, z.row1, z.col0, z.col1, z.borderFillId);
                }
                if (std::getenv("HWPDUMP_CELLS") != nullptr) {
                    for (const model::TableCell& tc : t->cells) {
                        std::printf("\n%*s    cell r%d c%d span%dx%d %dx%d pad=%d,%d,%d,%d bf=%d va=%d", depth * 2, "", tc.row,
                                    tc.col, tc.rowSpan, tc.colSpan, tc.width, tc.height, tc.padding[0], tc.padding[1],
                                    tc.padding[2], tc.padding[3], tc.borderFillId, tc.vertAlign);
                        if (gInfo != nullptr && tc.borderFillId > 0 &&
                            tc.borderFillId <= static_cast<int>(gInfo->borderFills.size())) {
                            const model::BorderFill& bf = gInfo->borderFills[static_cast<size_t>(tc.borderFillId) - 1];
                            std::printf(" fill=%llx bg=%08x pat=%d/%08x img=%d grad=%d",
                                        static_cast<unsigned long long>(bf.fillType), static_cast<unsigned>(bf.backgroundColor),
                                        bf.patternType, static_cast<unsigned>(bf.patternColor), bf.imageBinDataId,
                                        static_cast<int>(bf.gradientColors.size()));
                        }
                    }
                }
            } else if (c->kind() == model::ControlKind::Picture) {
                const auto* pc = static_cast<const model::PictureControl*>(c.get());
                pl = &pc->placement;
                if (pc->brightness != 0 || pc->contrast != 0 || pc->effect != 0) {
                    std::printf(" adj=b%d/c%d/e%d", pc->brightness, pc->contrast, pc->effect);
                }
            } else if (auto* g = dynamic_cast<const model::GenericControl*>(c.get())) {
                if (g->hasPlacement) pl = &g->placement;
            }
            if (pl != nullptr) {
                std::printf(" asChar=%d wrap=%d vrel=%d valign=%d hrel=%d halign=%d off=%d,%d size=%dx%d z=%d m=%d,%d,%d,%d",
                            pl->treatAsChar(), pl->textWrap(), pl->vertRelTo(), pl->vertAlign(), pl->horzRelTo(),
                            pl->horzAlign(), pl->horzOffset, pl->vertOffset, pl->width, pl->height, pl->zOrder,
                            pl->outerMargin[0], pl->outerMargin[1], pl->outerMargin[2], pl->outerMargin[3]);
            }
            if (auto* eq = dynamic_cast<const model::EquationControl*>(c.get())) {
                std::printf(" eq size=%d base=%d \"%s\"", eq->fontSize, eq->baseline,
                            std::getenv("HWPDUMP_NOTEXT") != nullptr ? "-" : io::FileUtil::utf16ToUtf8(eq->script).c_str());
            }
            std::printf("\n");
            dumpGeometry(*c, depth);
            if (depth < 8) {
                for (const auto& list : c->lists) {
                    std::printf("%*s    list\n", depth * 2, "");
                    dumpParagraphs(list, depth + 3);
                }
            }
        }
    }
}
} // namespace

// [한글] 본체 (인수는 UTF-8). 종료 코드: 0 성공, 1 오류, 2 인수 오류.
int utf8Main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: hwpdump <file.hwp|file.hwpx> [--info | --records <stream>]\n");
        return 2;
    }
    if (argc > 3 && std::strcmp(argv[2], "--records") == 0) {
        try {
            return dumpRecords(argv[1], argv[3]);
        } catch (const HwpException& e) {
            std::fprintf(stderr, "error: %s\n", e.what());
            return 1;
        }
    }
    if (argc > 2 && std::strcmp(argv[2], "--layout") == 0) {
        std::unique_ptr<model::Document> doc = api::DocumentLoader::loadFile(argv[1], std::getenv("HWPDUMP_PASSWORD") != nullptr ? std::getenv("HWPDUMP_PASSWORD") : "");
        gInfo = &doc->docInfo;
        // Numbering formats (no document text) and each section's outline numbering.
        for (size_t n = 0; n < doc->docInfo.numberings.size(); n++) {
            std::printf("numbering %d:", static_cast<int>(n + 1));
            for (int32_t l = 0; l < model::Numbering::LEVELS; l++) {
                const model::ParaHead& h = doc->docInfo.numberings[n].levels[l];
                std::printf(" [%s|f%d|s%d]", io::FileUtil::utf16ToUtf8(h.format).c_str(), h.numberFormat, h.start);
            }
            std::printf("\n");
        }
        for (size_t i = 0; i < doc->sections.size(); i++) {
            const model::Section& sec = doc->sections[i];
            const model::PageDef& pd = sec.pageDef;
            std::printf("section %d outline=%d paper=%dx%d margins L%d R%d T%d B%d H%d F%d\n", static_cast<int>(i),
                        sec.outlineNumberingId, pd.paperWidth(), pd.paperHeight(), pd.marginLeft, pd.marginRight,
                        pd.marginTop, pd.marginBottom, pd.marginHeader, pd.marginFooter);
            const model::PageBorder& pb = sec.pageBorder;
            if (pb.borderFillId != 0) {
                std::printf("  pageborder bf=%d paper=%d headerIn=%d footerIn=%d off=%d,%d,%d,%d\n", pb.borderFillId,
                            pb.paper ? 1 : 0, pb.headerInside ? 1 : 0, pb.footerInside ? 1 : 0, pb.offset[0],
                            pb.offset[1], pb.offset[2], pb.offset[3]);
            }
        }
        for (const model::Section& sec : doc->sections) dumpParagraphs(sec.paragraphs, 0);
        return 0;
    }
    bool infoOnly = argc > 2 && std::strcmp(argv[2], "--info") == 0;
    try {
        std::unique_ptr<model::Document> doc = api::DocumentLoader::loadFile(argv[1], std::getenv("HWPDUMP_PASSWORD") != nullptr ? std::getenv("HWPDUMP_PASSWORD") : "");
        const model::DocInfo& di = doc->docInfo;
        std::fprintf(stderr, "format=%s version=%s sections=%d charShapes=%d paraShapes=%d borderFills=%d binData=%d\n",
                     doc->format == model::SourceFormat::Hwp5 ? "HWP5" : (doc->format == model::SourceFormat::Hwp3 ? "HWP3" : "HWPX"),
                     doc->version.c_str(),
                     static_cast<int>(doc->sections.size()), static_cast<int>(di.charShapes.size()),
                     static_cast<int>(di.paraShapes.size()), static_cast<int>(di.borderFills.size()),
                     static_cast<int>(di.binData.size()));
        for (size_t i = 0; i < doc->sections.size(); i++) {
            const model::PageDef& p = doc->sections[i].pageDef;
            std::fprintf(stderr, "section %d: paper %dx%d HWPUNIT, paragraphs=%d\n", static_cast<int>(i),
                         p.paperWidth(), p.paperHeight(), static_cast<int>(doc->sections[i].paragraphs.size()));
        }
        if (infoOnly) {
            for (int32_t lang = 0; lang < model::LANG_COUNT; lang++) {
                for (size_t k = 0; k < di.faceNames[lang].size(); k++) {
                    std::fprintf(stderr, "face %d.%d %s\n", lang, static_cast<int>(k),
                                 io::FileUtil::utf16ToUtf8(di.faceNames[lang][k].name).c_str());
                }
            }
        } else {
            std::string text = io::FileUtil::utf16ToUtf8(api::TextExtractor::extract(*doc));
            std::fwrite(text.data(), 1, text.size(), stdout);
        }
        return 0;
    } catch (const HwpException& e) {
        std::fprintf(stderr, "error %d: %s\n", static_cast<int>(e.code()), e.what());
        return 1;
    }
}

// Arguments in UTF-8 on every platform: Windows passes them in the ANSI code page to main(),
// so a path with Korean in it would not open; wmain() gets them as UTF-16.
#ifdef _WIN32
// [한글] 윈도우: UTF-16 인수를 UTF-8 로 바꿔 넘긴다.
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
