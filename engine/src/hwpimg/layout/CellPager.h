// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.layout.CellPager
//
// [한글] 여러 쪽짜리 칸 속 표가 나란한 칸에 들어 있는 표(신구조문 대비표 등)를 칸마다 따로 쪽으로 나눈다.
//
// 보통 표는 표 전체를 한 높이에서 잘라 다음 쪽으로 잇는다. 그런데 나란한 칸이 저마다 여러 쪽짜리 표를 품으면 한 높이에서
// 자를 때 어느 한쪽은 행 가운데가 잘린다. 한컴 2024는 이런 칸을 칸마다 따로 나눈다 (pps_design_eval_guideline_comparison
// 의 한컴 2024 PDF 39쪽에서 확인):
//   - 조각은 늘 쪽 끝까지 쓰고, 행 높이는 저장된 값을 지킨다.
//   - 칸의 글은 저장된 줄 위치가 처음으로 되돌아간 줄부터 다음 쪽 맨 위에 온다. 줄 위치는 그 쪽 조각 위에서 잰 값이다.
//   - 칸 속 표는 행 경계에서 나뉘고, 남은 행은 다음 쪽 조각 맨 위에서 이어진다.
//   - 행의 첫 쪽 내용이 남은 자리에 들어가지 않으면 그 행은 다음 쪽에서 시작한다.
//
// 칸 속 표가 없어도, 칸에 저장된 줄 위치가 칸마다 다른 곳에서 처음으로 되돌아가는 표는 한컴이 칸마다 나눠 저장한 표다
// (savedByCells, m008의 한컴 2024 PDF 3~23쪽). 이런 표는
//   - 다음 행의 첫 쪽 내용이 남은 자리에 들어가지 않으면 앞 행이 쪽 끝까지 늘어난다.
//   - 가운데·아래로 정렬한 칸은 조각마다 그 조각 안에서 정렬한다.
//
// Splits a table whose side-by-side cells each hold a table several pages long, cell by cell: every cell
// starts its next lines, or its nested table's next rows, at the top of the next part. The stored line
// positions say where each cell went on to the next page.
#pragma once

#include <map>
#include <vector>

#include "hwpimg/model/Document.h"
#include "hwpimg/render/RenderContext.h"

namespace hwpimg {
namespace layout {

class CellPager {
public:
    /// [한글] 표를 칸마다 나눈다. firstRoom 은 첫 쪽에, laterRoom 은 다음 쪽부터 조각이 쓸 수 있는 높이 (반복 제목 행 제외).
    /// 이 방식에 맞지 않는 표이면 아무것도 바꾸지 않고 false. 맞으면 줄 자리, 칸 속 표 조각, 행 높이, 조각 끝을 ctx 에 적는다.
    /// Plans the parts of the table; false (nothing changed) when the table is not of this kind.
    static bool plan(render::RenderContext& ctx, const model::TableControl& table, double firstRoom, double laterRoom);

    /// [한글] plan 으로 나눈 표에서 from 에서 시작하는 조각의 끝. 나누지 않은 표이면 -1.
    /// Where the part starting at `from` ends in a table split by plan(); -1 for other tables.
    static double partEnd(render::RenderContext& ctx, const model::TableControl& table, double from);

private:
    /// [한글] 한 칸을 어디까지 놓았는지. / How far a cell has been laid out.
    struct Progress {
        size_t para = 0;
        size_t line = 0;
        const model::TableControl* inner = nullptr;  // 나뉘어 이어지는 칸 속 표
        std::vector<double> carry;  // 다음 조각으로 넘어가는 그 표의 줄 (TableRenderer::carryCrossing)
        double innerFrom = 0;                        // 그 표에서 다음에 놓을 자리
        double innerY = 0;                           // 그 표가 그려질 위치 (표 좌표)
        double bottom = 0;                           // 놓은 내용의 아래 끝 (표 좌표)
        std::vector<std::vector<double>> tops;       // 놓은 줄의 위 (표 좌표)
        std::vector<std::vector<model::LineSeg>> segs;  // 문단마다 저장된 줄 (linesOf)
        bool byLines = false;                        // 저장된 줄이 되돌아간 곳에서 나누는 표 (savedByCells)
    };
    typedef std::map<const model::TableControl*, std::vector<render::RenderContext::NestedPart>> PartMap;

    static bool lostLine(const model::Paragraph& p);
    static std::vector<std::vector<model::LineSeg>> linesOf(render::RenderContext& ctx, const std::vector<model::Paragraph>& list, double width);
    static bool savedByCells(render::RenderContext& ctx, const model::TableControl& table, double laterRoom);
    static void alignParts(render::RenderContext& ctx, const model::TableControl& table, const std::vector<double>& rowY,
                           const std::vector<double>& ends, std::vector<Progress>& state, PartMap& parts);
    static bool applies(render::RenderContext& ctx, const model::TableControl& table, double laterRoom);
    static std::vector<double> storedRows(const model::TableControl& table, bool withSpans);
    static bool layPage(render::RenderContext& ctx, const std::vector<model::Paragraph>& list, double width, double cellTop,
                        double partTop, double partEnd, double padBottom, Progress& at, PartMap& parts);
    static bool layInner(render::RenderContext& ctx, double top, double partTop, double partEnd, double padBottom, Progress& at,
                         PartMap& parts, double& stored);
    static bool finished(const std::vector<model::Paragraph>& list, const Progress& at);
};

} // namespace layout
} // namespace hwpimg
