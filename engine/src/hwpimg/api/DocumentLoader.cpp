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
#include <chrono>
#include <string>
#include <thread>

namespace hwpimg {
namespace api {

namespace {
// [한글] 손상된 문서(읽을 수 있는 부분만 남기고 나머지를 건너뛴 문서)는 변환하지 않고 손상 오류를 낸다.
// Damaged documents are reported, not converted.
std::unique_ptr<model::Document> rejectDamaged(std::unique_ptr<model::Document> doc) {
    if (doc && doc->damaged) throw HwpException(ErrorCode::CorruptFile, "The document is damaged");
    return doc;
}

// [한글] 문단 모양의 "문단 앞에서 항상 쪽 나눔"(속성 19번 비트, HWPX pageBreakBefore)이 켜진 본문 문단은 쪽 나누기를
// 넣은 문단과 같이 새 쪽에서 시작한다. 표 칸이나 글상자 안의 문단에는 쓰지 않는다 (37787 문서의 한컴 2024 PDF).
// Body paragraphs whose shape asks for a page break before them start a page like a paragraph with a page break.
std::unique_ptr<model::Document> applyBreakBefore(std::unique_ptr<model::Document> doc) {
    if (!doc) return doc;
    const std::vector<model::ParaShape>& shapes = doc->docInfo.paraShapes;
    for (model::Section& section : doc->sections) {
        for (model::Paragraph& para : section.paragraphs) {
            if (para.paraShapeId < 0 || para.paraShapeId >= static_cast<int32_t>(shapes.size())) continue;
            if ((shapes[static_cast<size_t>(para.paraShapeId)].attr1 & (1LL << 19)) != 0) para.breakType |= 4;
        }
    }
    return doc;
}
} // namespace

std::unique_ptr<model::Document> DocumentLoader::load(const std::vector<uint8_t>& data, const std::string& password) {
    // [한글] 암호가 걸린 문서는 암호를 받아도 풀지 않는다: 암호 오류(Encrypted)만 낸다. password 는 API 호환을
    // 위해 남긴 인수로 쓰지 않는다. 배포용 문서(암호 없이 한글에서 열리는 문서)는 그대로 읽는다.
    // Password-protected documents are never decrypted: they always report Encrypted.
    (void)password;
    const std::string none;
    if (io::CfbReader::isCfb(data)) {
        return applyBreakBefore(rejectDamaged(hwp::HwpParser::parse(data, none)));
    }
    if (hwpx::HwpxParser::isHwpx(data)) {
        return applyBreakBefore(rejectDamaged(hwpx::HwpxParser::parse(data, none)));
    }
    if (hwp3::Hwp3Parser::isHwp3(data)) {
        return applyBreakBefore(rejectDamaged(hwp3::Hwp3Parser::parse(data, none)));
    }
    // [한글] 어떤 형식에도 맞지 않으면, 실제로 읽은 크기와 앞 8바이트를 오류에 함께 적는다.
    // 정상 파일이 가끔 이 오류를 낸다는 보고가 있어, 그때 무엇을 읽었는지 알 수 있게 한다.
    // Java mapping: String.format("%02X") 로 같은 문구를 만든다.
    static const char HEX[] = "0123456789ABCDEF";
    std::string head;
    for (size_t i = 0; i < data.size() && i < 8; ++i) {
        if (i > 0) head.push_back(' ');
        head.push_back(HEX[data[i] >> 4]);
        head.push_back(HEX[data[i] & 0xF]);
    }
    throw HwpException(ErrorCode::UnsupportedFormat, "Input is not an HWP 5.0, HWPX or HWP 3.x document (read " +
                                                         std::to_string(data.size()) + " bytes, starting " +
                                                         (head.empty() ? std::string("-") : head) + ")");
}

namespace {
// 읽은 내용이 비었거나 앞부분이 전부 0이면 파일을 아직 제대로 읽지 못한 것으로 본다
// (백신 검사·복사 중·클라우드 파일 내려받기 중 등).
bool looksUnread(const std::vector<uint8_t>& data) {
    size_t n = std::min<size_t>(data.size(), 4096);
    for (size_t i = 0; i < n; ++i) {
        if (data[i] != 0) return false;
    }
    return true;
}
} // namespace

std::unique_ptr<model::Document> DocumentLoader::loadFile(const std::string& utf8Path, const std::string& password) {
    // 처음 여는 순간 다른 프로그램(백신 검사 등)이 파일을 붙잡고 있으면 내용이 덜 읽혀
    // "지원하지 않는 형식"으로 잘못 보고될 수 있다. 형식·손상 오류가 나면 잠깐 기다렸다
    // 다시 읽어 보고, 내용이 바뀌었으면 한 번 더 해석한다. 내용이 그대로면 원래 오류를 낸다.
    // Java mapping: Thread.sleep 으로 같은 재시도를 한다.
    std::vector<uint8_t> data = io::FileUtil::readAll(utf8Path);
    for (int attempt = 0;; ++attempt) {
        try {
            if (looksUnread(data)) {
                throw HwpException(ErrorCode::IoError, "File content could not be read yet: " + utf8Path);
            }
            return load(data, password);
        } catch (const HwpException& e) {
            bool retryable = e.code() == ErrorCode::UnsupportedFormat || e.code() == ErrorCode::CorruptFile ||
                             e.code() == ErrorCode::IoError;
            if (!retryable || attempt >= 2) throw;
            std::this_thread::sleep_for(std::chrono::milliseconds(200 * (attempt + 1)));
            std::vector<uint8_t> again = io::FileUtil::readAll(utf8Path);
            if (again == data && !looksUnread(data)) throw;
            data.swap(again);
        }
    }
}

} // namespace api
} // namespace hwpimg
