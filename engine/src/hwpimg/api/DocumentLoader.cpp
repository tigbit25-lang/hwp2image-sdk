// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/api/DocumentLoader.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/hwp/HwpParser.h"
#include "hwpimg/hwp3/Hwp3Parser.h"
#include "hwpimg/hwpx/HwpxParser.h"
#include "hwpimg/io/CfbReader.h"
#include "hwpimg/io/FileUtil.h"

#include <algorithm>

namespace hwpimg {
namespace api {

std::unique_ptr<model::Document> DocumentLoader::load(const std::vector<uint8_t>& data, const std::string& password) {
    if (io::CfbReader::isCfb(data)) {
        return hwp::HwpParser::parse(data, password);
    }
    if (hwpx::HwpxParser::isHwpx(data)) {
        return hwpx::HwpxParser::parse(data, password);
    }
    if (hwp3::Hwp3Parser::isHwp3(data)) {
        return hwp3::Hwp3Parser::parse(data, password);
    }
    throw HwpException(ErrorCode::UnsupportedFormat, "Input is not an HWP 5.0, HWPX or HWP 3.x document");
}

std::unique_ptr<model::Document> DocumentLoader::loadFile(const std::string& utf8Path, const std::string& password) {
    return load(io::FileUtil::readAll(utf8Path), password);
}

} // namespace api
} // namespace hwpimg
