// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.OlePreview
#include "hwpimg/metafile/OlePreview.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/CfbReader.h"
#include "hwpimg/metafile/EmfPlayer.h"
#include "hwpimg/metafile/WmfPlayer.h"
#include "hwpimg/metafile/WmfWriter.h"

#include <cmath>
#include <string>

namespace hwpimg {
namespace metafile {

namespace {

// [한글] OLE 개체에서 미리보기 그림 꺼내기 (그림을 그릴 수 없는 OLE 개체를 미리보기로 대신 그림).
uint32_t le32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return static_cast<uint32_t>(d[o]) | (static_cast<uint32_t>(d[o + 1]) << 8) | (static_cast<uint32_t>(d[o + 2]) << 16)
        | (static_cast<uint32_t>(d[o + 3]) << 24);
}

// [한글] HWP 의 OLE 데이터는 앞에 4바이트 길이가 붙기도 한다: CFB 서명이 나오는 곳부터 돌려준다. 없으면 빈 벡터.
std::vector<uint8_t> unwrap(const std::vector<uint8_t>& data) {
    if (io::CfbReader::isCfb(data)) return data;
    if (data.size() > 8) {
        std::vector<uint8_t> rest(data.begin() + 4, data.end());
        if (io::CfbReader::isCfb(rest)) return rest;
    }
    return std::vector<uint8_t>();
}

// [한글] from 부터 끝까지.
std::vector<uint8_t> tail(const std::vector<uint8_t>& d, size_t from) {
    if (from >= d.size()) return std::vector<uint8_t>();
    return std::vector<uint8_t>(d.begin() + static_cast<std::ptrdiff_t>(from), d.end());
}

// Presentation stream: clipboard format, target device, aspect, lindex, advf, reserved, width, height, size, data.
// [한글] \x02OlePres 스트림에서 그림 데이터를 꺼낸다 (WMF/EMF, DIB, 또는 등록 이름의 PNG/JPEG/GIF).
std::vector<uint8_t> presentation(const std::vector<uint8_t>& s) {
    if (s.size() < 40) return std::vector<uint8_t>();
    size_t o = 0;
    uint32_t marker = le32(s, 0);
    uint32_t format = 0;
    if (marker == 0xFFFFFFFFu || marker == 0xFFFFFFFEu) {
        format = le32(s, 4);
        o = 8;
    } else {
        // Registered format name of `marker` bytes.
        if (marker > 256) return std::vector<uint8_t>();
        o = 4 + marker;
    }
    uint32_t td = le32(s, o);
    if (td < 4 || td > s.size()) return std::vector<uint8_t>();
    o += td;          // target device (its size counts itself)
    o += 4 * 4;       // aspect, lindex, advf, reserved
    o += 8;           // width, height (HIMETRIC)
    uint32_t size = le32(s, o);
    o += 4;
    if (o >= s.size()) return std::vector<uint8_t>();
    std::vector<uint8_t> data = tail(s, o);
    if (size > 0 && size < data.size()) data.resize(size);
    // 등록 이름 형식("PNG" 등)으로 저장된 그림 파일 미리보기 (새 버전 한글의 차트 등).
    if (data.size() > 8) {
        bool png = data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G';
        bool jpg = data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF;
        bool gif = data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8';
        if (png || jpg || gif) return data;
    }
    if (format == 3 || format == 14 || format == 8 || format == 2 || format == 0) {
        if (WmfPlayer::isWmf(data) || EmfPlayer::isEmf(data)) return data;
        if (format == 8 && data.size() > 40 && le32(data, 0) >= 12 && le32(data, 0) <= 124) return data;
    }
    return std::vector<uint8_t>();
}

// Image file signatures inside a native data stream.
// [한글] 원본 데이터 스트림 안에 그림 파일 서명(PNG/JPEG/GIF)이 있으면 그 위치부터.
std::vector<uint8_t> embeddedImage(const std::vector<uint8_t>& s) {
    for (size_t i = 0; i + 8 < s.size() && i < 4096; i++) {
        bool png = s[i] == 0x89 && s[i + 1] == 'P' && s[i + 2] == 'N' && s[i + 3] == 'G';
        bool jpg = s[i] == 0xFF && s[i + 1] == 0xD8 && s[i + 2] == 0xFF;
        bool gif = s[i] == 'G' && s[i + 1] == 'I' && s[i + 2] == 'F' && s[i + 3] == '8';
        if (png || jpg || gif) return tail(s, i);
    }
    return std::vector<uint8_t>();
}

// [한글] 꾸러미(Package) 개체의 원본 데이터 스트림에서 이름표(보통 파일 이름, CP949)를 꺼낸다.
// 형식: [u32 크기][u16 2][이름표 \0][원래 경로 \0]... 이름표가 없거나 이상하면 빈 문자열.
// The label of a packaged file in an "\x01Ole10Native" stream: [u32 size][u16 2][label\0]...
std::string packageLabel(const std::vector<uint8_t>& s) {
    if (s.size() < 8 || s[4] != 2 || s[5] != 0) return std::string();
    std::string label;
    for (size_t i = 6; i < s.size() && i < 6 + 260; i++) {
        if (s[i] == 0) return label;
        if (s[i] < 0x20) return std::string();
        label.push_back(static_cast<char>(s[i]));
    }
    return std::string();
}

// [한글] 미리보기가 없는 꾸러미 개체(첨부 PDF 등)를 한컴처럼 아이콘 자리 아래 이름표로 그리는 WMF.
// 단위는 1/1440 인치. 아이콘(32 화소 = 480)은 흰 자리로 두고, 그 아래 9pt 글자로 이름표를 가운데에 쓴다.
// 폭은 이름표 폭(한글 등 2바이트 글자는 글자 크기, 1바이트 글자는 그 절반으로 어림)에 양옆 여백을 더한다.
// A WMF showing a package without a preview as Hancom does: a blank icon area with the label below.
std::vector<uint8_t> labelPicture(const std::string& label) {
    const double size = 180;    // 9pt
    const double icon = 480;    // 32 px at 96 dpi
    const double margin = 360;
    double width = 0;
    for (size_t i = 0; i < label.size(); i++) {
        if (static_cast<uint8_t>(label[i]) >= 0x80 && i + 1 < label.size()) {
            width += size;
            i++;
        } else {
            width += size * 0.5;
        }
    }
    double w = width + 2 * margin;
    double h = icon + size * 1.8;
    WmfWriter wmf(static_cast<int32_t>(std::lround(w)), static_cast<int32_t>(std::lround(h)));
    wmf.text(w / 2, icon + size * 0.9, label, size, 0, 1, false);
    return wmf.finish();
}

} // namespace

// [한글] OLE(복합 문서) 데이터인지.
bool OlePreview::isOle(const std::vector<uint8_t>& data) {
    return !unwrap(data).empty();
}

// [한글] 미리보기 그림 바이트 (프레젠테이션 스트림 → 내장 그림 순). 없으면 빈 벡터.
std::vector<uint8_t> OlePreview::extract(const std::vector<uint8_t>& data) {
    std::vector<uint8_t> cfbData = unwrap(data);
    if (cfbData.empty()) return std::vector<uint8_t>();
    try {
        io::CfbReader cfb(cfbData);
        std::vector<std::string> paths = cfb.streamPaths();
        // Presentation streams, lowest number first.
        for (int32_t i = 0; i < 1000; i++) {
            std::string name = std::string("\x02OlePres") + (i < 10 ? "00" : (i < 100 ? "0" : "")) + std::to_string(i);
            if (!cfb.hasStream(name)) {
                if (i > 2) break;
                continue;
            }
            std::vector<uint8_t> pic = presentation(cfb.readStream(name));
            if (!pic.empty()) return pic;
        }
        if (cfb.hasStream("\x01Ole10Native")) {
            std::vector<uint8_t> native = cfb.readStream("\x01Ole10Native");
            std::vector<uint8_t> img = embeddedImage(native);
            if (!img.empty()) return img;
            // 그림이 아닌 파일을 담은 꾸러미: 이름표 그림.
            std::string label = packageLabel(native);
            if (!label.empty()) return labelPicture(label);
        }
        // Some writers store the metafile itself as a stream.
        for (const std::string& p : paths) {
            std::vector<uint8_t> s = cfb.readStream(p);
            if (EmfPlayer::isEmf(s) || WmfPlayer::isWmf(s)) return s;
        }
    } catch (const HwpException&) {
        return std::vector<uint8_t>();
    }
    return std::vector<uint8_t>();
}

} // namespace metafile
} // namespace hwpimg
