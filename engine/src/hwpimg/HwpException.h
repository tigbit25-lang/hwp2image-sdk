// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// hwpimg - HWP/HWPX image conversion engine
// Java mapping: hwpimg.HwpException extends RuntimeException
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

namespace hwpimg {

/// Error codes shared by the engine, the C API and the C#/Java wrappers.
/// Keep the numeric values stable: they cross the DLL boundary.
enum class ErrorCode : int32_t {
    Ok = 0,
    InvalidArgument = 1,
    IoError = 2,
    UnsupportedFormat = 3,
    CorruptFile = 4,
    Encrypted = 5,
    Unsupported = 6,
    PageOutOfRange = 7,
    WrongPassword = 8,
    Internal = 99
};

class HwpException : public std::runtime_error {
public:
    HwpException(ErrorCode code, const std::string& message)
        : std::runtime_error(message), code_(code) {}

    ErrorCode code() const { return code_; }

private:
    ErrorCode code_;
};

} // namespace hwpimg
