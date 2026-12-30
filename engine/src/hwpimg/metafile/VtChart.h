// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.VtChart
//
// [한글] 차트 자료를 읽어 그림(WMF)으로 그린다.
//
// 미리보기 그림이 없는 옛 차트 개체(OLE 안의 "Contents" 스트림, VtChart 직렬화 형식)를
// 읽어 간단한 차트 그림(WMF)을 만든다.
//  - 한글 예전 버전이 넣은 차트에는 \x02OlePres000 미리보기가 없는 경우가 있다.
//    그대로 두면 차트 자리가 빈칸으로 나와 내용이 빠진다.
//  - 형식은 한컴의 "한글문서파일형식 차트 revision 1.2"에 공개되어 있다. 지금은 그 가운데 저장된 값의 배열(데이터 표),
//    차트 종류 번호, 제목만 읽는다.
//  - 그림은 막대(세로/가로), 꺾은선, 영역, 원형, 막대+꺾은선 혼합만 그리고,
//    나머지 종류는 세로 막대로 대신 그린다. 축 눈금, 범례, 항목 이름을 함께 그린다.
//  - 만든 WMF는 기존 WmfPlayer로 재생되므로 이미지와 벡터 PDF 모두 같은 경로로 나온다.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace metafile {

class VtChart {
public:
    /// 차트 종류 번호 (저장된 값 그대로).
    static constexpr int32_t BAR_3D = 0;
    static constexpr int32_t BAR = 1;
    static constexpr int32_t LINE_3D = 2;
    static constexpr int32_t LINE = 3;
    static constexpr int32_t AREA_3D = 4;
    static constexpr int32_t AREA = 5;
    static constexpr int32_t COMBINATION_3D = 8;
    static constexpr int32_t COMBINATION = 9;
    static constexpr int32_t HBAR_3D = 10;
    static constexpr int32_t HBAR = 11;
    static constexpr int32_t BAR_3D_CLUSTERED = 12;
    static constexpr int32_t PIE_3D = 13;
    static constexpr int32_t PIE = 14;

    /// 데이터 표 크기 한도 (손상된 파일 방어).
    static constexpr int32_t MAX_CELLS = 200000;
    /// 그릴 계열 수 한도.
    static constexpr int32_t MAX_SERIES = 64;

    /// 읽어 낸 차트. 문자열은 CP949 바이트 그대로 둔다 (WMF 글자 출력에 그대로 쓴다).
    struct Data {
        int32_t type = BAR;
        std::string title;
        std::vector<std::string> categories;        // 항목 이름 (가로축)
        std::vector<std::string> series;            // 계열 이름 (범례)
        std::vector<std::vector<double>> values;    // [계열][항목], 값이 없으면 NaN
    };

    /// OLE 개체 바이트(앞 4바이트 길이가 붙어 있어도 됨)에서 차트를 읽는다. 차트가 아니면 false.
    static bool parse(const std::vector<uint8_t>& oleData, Data& out);
    /// HWPX 의 OOXML 차트 부분(c:chartSpace)에서 차트를 읽는다. 그릴 값이 없으면 false.
    static bool parseOoxml(const std::vector<uint8_t>& xml, Data& out);
    /// `width` x `height` (HWPUNIT) 상자에 맞춘 차트 WMF. 그릴 값이 없으면 빈 벡터.
    static std::vector<uint8_t> toWmf(const Data& data, double width, double height);
    /// parse + toWmf. 차트가 아니면 빈 벡터.
    static std::vector<uint8_t> render(const std::vector<uint8_t>& oleData, double width, double height);
};

} // namespace metafile
} // namespace hwpimg
