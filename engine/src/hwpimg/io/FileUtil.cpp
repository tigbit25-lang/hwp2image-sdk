// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/FileUtil.h"

#include "hwpimg/HwpException.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>

namespace hwpimg {
namespace io {

namespace {
// std::fstream on MSVC interprets narrow paths in the ANSI code page, so on Windows
// we go through std::filesystem::path built from UTF-8 (standard C++17, no Win32 API).
#ifdef _WIN32
// [한글] 파일 입출력 도우미. UTF-8 경로를 OS 경로로 (윈도우는 UTF-16 경로로 바꿔 한글 경로를 열 수 있게).
std::filesystem::path toPath(const std::string& utf8) {
    return std::filesystem::u8path(utf8);
}
#else
const std::string& toPath(const std::string& utf8) {
    return utf8;
}
#endif
} // namespace

namespace {
// [한글] 파일 전체를 한 번 읽는다. 열기/크기/읽기 실패는 IoError.
std::vector<uint8_t> readOnce(const std::string& path) {
    std::ifstream in(toPath(path), std::ios::binary);
    if (!in) {
        throw HwpException(ErrorCode::IoError, "Cannot open file: " + path);
    }
    in.seekg(0, std::ios::end);
    std::streamoff size = in.tellg();
    if (size < 0 || size > 512LL * 1024 * 1024) {
        throw HwpException(ErrorCode::IoError, "File too large or unreadable: " + path);
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (size > 0 && !in.read(reinterpret_cast<char*>(data.data()), size)) {
        throw HwpException(ErrorCode::IoError, "Cannot read file: " + path);
    }
    return data;
}
} // namespace

// [한글] 파일 전체 읽기 (공유 위반 대비 재시도는 아래 설명).
std::vector<uint8_t> FileUtil::readAll(const std::string& path) {
    // 다른 프로그램이 잠깐 파일을 잠그고 있으면(공유 위반) 열기/읽기가 실패할 수 있어
    // 짧게 기다리며 두 번 더 시도한다. 파일이 없으면 기다려도 소용없으므로 바로 실패한다.
    for (int attempt = 0;; ++attempt) {
        try {
            return readOnce(path);
        } catch (const HwpException&) {
            std::error_code ec;
            if (attempt >= 2 || !std::filesystem::exists(toPath(path), ec)) throw;
            std::this_thread::sleep_for(std::chrono::milliseconds(200 * (attempt + 1)));
        }
    }
}

// [한글] 파일을 새로 만들어 쓴다. 실패하면 IoError.
void FileUtil::writeAll(const std::string& path, const std::vector<uint8_t>& data) {
    std::ofstream out(toPath(path), std::ios::binary | std::ios::trunc);
    if (!out) {
        throw HwpException(ErrorCode::IoError, "Cannot create file: " + path);
    }
    if (!data.empty()) {
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    if (!out) {
        throw HwpException(ErrorCode::IoError, "Cannot write file: " + path);
    }
}

// [한글] 폴더 안 파일 경로들 (하위 폴더 제외, 이름 순). 폴더가 없으면 빈 목록.
std::vector<std::string> FileUtil::listFiles(const std::string& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    std::filesystem::directory_iterator it(std::filesystem::u8path(dir), ec);
    if (ec) return out;
    for (; it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (ec) break;
        std::error_code fileEc;
        if (!it->is_regular_file(fileEc)) continue;
        std::string p = it->path().u8string();
        out.push_back(p);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// [한글] UTF-16 → UTF-8 (짝 없는 서로게이트는 U+FFFD).
std::string FileUtil::utf16ToUtf8(const std::u16string& s) {
    std::string out;
    out.reserve(s.size() * 3);
    for (size_t i = 0; i < s.size(); i++) {
        int32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        } else if (c >= 0xD800 && c <= 0xDFFF) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (c >> 6)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (c >> 12)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (c >> 18)));
            out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

// [한글] UTF-8 → UTF-16 (잘못된 바이트는 U+FFFD).
std::u16string FileUtil::utf8ToUtf16(const std::string& s) {
    std::u16string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        int32_t b = s[i] & 0xFF;
        int32_t c;
        int32_t extra;
        if (b < 0x80) { c = b; extra = 0; }
        else if ((b & 0xE0) == 0xC0) { c = b & 0x1F; extra = 1; }
        else if ((b & 0xF0) == 0xE0) { c = b & 0x0F; extra = 2; }
        else if ((b & 0xF8) == 0xF0) { c = b & 0x07; extra = 3; }
        else { c = 0xFFFD; extra = 0; }
        i++;
        for (int32_t k = 0; k < extra; k++) {
            if (i >= s.size() || (s[i] & 0xC0) != 0x80) { c = 0xFFFD; break; }
            c = (c << 6) | (s[i] & 0x3F);
            i++;
        }
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (c & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(c));
        }
    }
    return out;
}

} // namespace io
} // namespace hwpimg
