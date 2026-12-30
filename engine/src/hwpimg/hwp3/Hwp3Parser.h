// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.hwp3.Hwp3Parser
//
// [한글] HWP 3.x 문서를 읽어 문서 모델로 만든다.
//
// Reads an HWP 3.x document ("HWP Document File V3.00", Hangul 96/97) into the same
// document model as HWP 5.0 and HWPX. Lengths in the file are hunit (1/1800 inch) and
// become HWPUNIT (1/7200 inch) by multiplying by four. Text is 16-bit johab (see Johab).
//
// Layout: 30-byte signature, 128-byte document info, 1008-byte summary, info blocks, then
// the body (raw DEFLATE when compressed): font names, styles, the paragraph list and the
// additional info blocks that carry embedded pictures.
#pragma once

#include "hwpimg/model/Document.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hwpimg {
namespace io {
class ByteReader;
}

namespace hwp3 {

class Hwp3Parser {
public:
    static bool isHwp3(const std::vector<uint8_t>& data);
    /// Password-protected documents throw HwpException(Encrypted) without a password and
    /// HwpException(WrongPassword) when it does not open them.
    static std::unique_ptr<model::Document> parse(const std::vector<uint8_t>& data, const std::string& password = "");

private:
    struct RawCharShape {
        int32_t size = 0;
        int32_t fonts[7] = {0, 0, 0, 0, 0, 0, 0};
        int32_t ratios[7] = {100, 100, 100, 100, 100, 100, 100};
        int32_t spacings[7] = {0, 0, 0, 0, 0, 0, 0};
        int32_t shadeColor = 0;
        int32_t textColor = 0;
        int32_t shadeRatio = 0;
        int32_t attr = 0;
    };

    explicit Hwp3Parser(model::Document& doc) : doc_(doc) {}

    static std::vector<uint8_t> decryptBody(const std::vector<uint8_t>& data, size_t bodyStart, const std::string& password);
    void parseBody(const std::vector<uint8_t>& body, model::Section& section);
    std::vector<model::Paragraph> readParagraphList(io::ByteReader& r, int32_t depth);
    /// Reads one control character's data. Returns false when the data runs out.
    bool readControl(io::ByteReader& r, int32_t ch, int32_t depth, model::Paragraph& para, int32_t& slot);
    std::shared_ptr<model::Control> readBox(io::ByteReader& r, int32_t depth);
    std::shared_ptr<model::Control> readPicture(io::ByteReader& r, int32_t depth);
    /// Drawing objects of a picture of type 3, added to `frame` as group members.
    void readDrawing(const std::vector<uint8_t>& data, int32_t depth, model::GenericControl& frame);
    std::shared_ptr<model::Control> readLine(io::ByteReader& r);

    static RawCharShape readCharShape(io::ByteReader& r);
    int32_t readParaShape(io::ByteReader& r);
    static void readPlacement(const std::vector<uint8_t>& info, bool picture, model::ObjectPlacement& p);

    int32_t internCharShape(const RawCharShape& raw);
    int32_t internParaShape(const model::ParaShape& ps);
    int32_t internBorderFill(const model::BorderFill& bf);
    int32_t internTabDef(const model::TabDef& td);
    int32_t pictureId(const std::u16string& name);

    model::Document& doc_;
    std::map<std::string, int32_t> charShapeIds_;
    std::map<std::string, int32_t> paraShapeIds_;
    std::map<std::string, int32_t> borderFillIds_;
    std::map<std::string, int32_t> tabDefIds_;
    std::map<std::u16string, int32_t> pictureIds_;
    struct Columns {
        int32_t count, gap, line;
    };
    std::map<int32_t, Columns> columnDefs_;  // by para shape id
    int32_t columnWidth_ = 0;
};

} // namespace hwp3
} // namespace hwpimg
