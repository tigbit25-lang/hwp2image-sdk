// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqParser
//
// [한글] 한글 수식 스크립트를 구문 트리로 읽는다.
//
// Builds an EqNode tree from the tokens of an HWP equation script
// (Hancom equation editor syntax: over, sqrt, root of, ^, _, left/right,
// matrix, cases, pile, eqalign, sum/int with from/to, decorations, rm/it/bold).
#pragma once

#include "hwpimg/equation/EqNode.h"
#include "hwpimg/equation/EqToken.h"

#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace equation {

class EqParser {
public:
    static std::shared_ptr<EqNode> parse(const std::u16string& script);

private:
    explicit EqParser(std::vector<EqToken> tokens) : tokens_(std::move(tokens)) {}

    const EqToken& peek() const { return tokens_[pos_]; }
    EqToken next();
    bool atWord(const char16_t* upperName) const;

    /// Parses items until `}`, the end, or (when `cells`) `#`/`&`; RIGHT always stops.
    std::shared_ptr<EqNode> parseRow(bool cells, int32_t depth);
    /// One atom (no scripts); null for tokens that only change state.
    std::shared_ptr<EqNode> parseAtom(int32_t depth);
    /// An argument: an atom, skipping style switches.
    std::shared_ptr<EqNode> parseArgument(int32_t depth);
    std::shared_ptr<EqNode> parseWord(const std::u16string& word, int32_t depth);
    std::shared_ptr<EqNode> parseMatrix(int32_t kind, int32_t depth);
    std::u16string parseDelimiter();
    std::shared_ptr<EqNode> parseColumns(std::shared_ptr<EqNode> matrix, int32_t depth);
    int32_t parseColor();
    /// The argument of a limit typed without braces: "n=1", "N->inf" up to the next space.
    std::shared_ptr<EqNode> parseLimit(int32_t depth);
    /// A denominator: a group, or letters, digits and scripts up to the next space.
    std::shared_ptr<EqNode> parseTerm(int32_t depth);
    static bool isTerm(const EqNode& node);
    void attachScript(std::vector<std::shared_ptr<EqNode>>& items, int32_t slot, int32_t depth);

    std::vector<EqToken> tokens_;
    size_t pos_ = 0;
    int32_t style_ = EqNode::STYLE_ITALIC;
};

} // namespace equation
} // namespace hwpimg
