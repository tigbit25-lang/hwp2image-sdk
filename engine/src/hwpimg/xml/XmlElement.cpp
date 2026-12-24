// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/xml/XmlElement.h"

#include "hwpimg/HwpException.h"

#include <cstdlib>

namespace hwpimg {
namespace xml {

// [한글] 작은 XML 파서와 요소 트리 (HWPX 의 XML 을 읽음). 접두어(hp: 등)를 뺀 요소 이름.
std::string XmlElement::localName() const {
    size_t c = name.find(':');
    return c == std::string::npos ? name : name.substr(c + 1);
}

namespace {
// [한글] 'ns:name' 에서 'name'.
std::string localOf(const std::string& q) {
    size_t c = q.find(':');
    return c == std::string::npos ? q : q.substr(c + 1);
}
} // namespace

// [한글] 접두어를 무시하고 속성 값을 찾는다. 없으면 fallback.
std::string XmlElement::attr(const char* local, const std::string& fallback) const {
    for (const auto& a : attributes) {
        if (localOf(a.first) == local) return a.second;
    }
    return fallback;
}

// [한글] 정수 속성 (숫자가 아니면 fallback).
int64_t XmlElement::attrLong(const char* local, int64_t fallback) const {
    std::string v = attr(local);
    if (v.empty()) return fallback;
    char* end = nullptr;
    long long n = std::strtoll(v.c_str(), &end, 10);
    if (end == v.c_str()) return fallback;
    return static_cast<int64_t>(n);
}

int32_t XmlElement::attrInt(const char* local, int32_t fallback) const {
    int64_t v = attrLong(local, fallback);
    // Values like 4294967295 are stored unsigned; wrap them like Java's (int) cast.
    return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(v)));
}

// [한글] 이름이 같은 첫 자식 요소 (없으면 nullptr).
const XmlElement* XmlElement::child(const char* local) const {
    for (const auto& c : children) {
        if (!c->isText() && c->is(local)) return c.get();
    }
    return nullptr;
}

// [한글] 이름이 같은 자식 요소 모두.
std::vector<const XmlElement*> XmlElement::childrenNamed(const char* local) const {
    std::vector<const XmlElement*> out;
    for (const auto& c : children) {
        if (!c->isText() && c->is(local)) out.push_back(c.get());
    }
    return out;
}

// [한글] 자손 중 이름이 같은 첫 요소 (깊이 우선).
const XmlElement* XmlElement::find(const char* local) const {
    for (const auto& c : children) {
        if (c->isText()) continue;
        if (c->is(local)) return c.get();
        const XmlElement* d = c->find(local);
        if (d != nullptr) return d;
    }
    return nullptr;
}

// [한글] 자손의 텍스트를 모두 이은 문자열.
std::string XmlElement::allText() const {
    std::string out;
    for (const auto& c : children) {
        if (c->isText()) out += c->text;
        else out += c->allText();
    }
    return out;
}

// ------------------------------------------------------------------ parser

namespace {

// [한글] UTF-8 XML 파서: 요소, 속성, 텍스트, CDATA, 주석, 처리 명령, DOCTYPE, 엔터티(&amp; &#..;)를 다룬다.
// lenient(복구) 모드에서는 깨진 곳 앞까지 읽은 트리를 돌려주고 damaged 를 켠다.
class Parser {
public:
    Parser(const std::vector<uint8_t>& in, bool lenient) : in_(in), pos_(0), lenient_(lenient) {}

    bool damaged = false;

    std::shared_ptr<XmlElement> run() {
        // Skip a UTF-8 BOM.
        if (in_.size() >= 3 && in_[0] == 0xEF && in_[1] == 0xBB && in_[2] == 0xBF) pos_ = 3;
        std::shared_ptr<XmlElement> root;
        std::vector<std::shared_ptr<XmlElement>> stack;
        if (!lenient_) return walk(root, stack);
        try {
            return walk(root, stack);
        } catch (const HwpException&) {
            // Damaged XML: keep the elements read before the damage.
            if (!root) throw;
            damaged = true;
            return root;
        }
    }

private:
    std::shared_ptr<XmlElement> walk(std::shared_ptr<XmlElement>& root, std::vector<std::shared_ptr<XmlElement>>& stack) {
        while (pos_ < in_.size()) {
            if (in_[pos_] != '<') {
                std::string text = readUntil('<');
                if (!stack.empty()) addText(*stack.back(), decode(text));
                continue;
            }
            if (startsWith("<!--")) {
                skipPast("-->");
            } else if (startsWith("<![CDATA[")) {
                pos_ += 9;
                size_t start = pos_;
                skipPast("]]>");
                if (!stack.empty()) addText(*stack.back(), std::string(in_.begin() + start, in_.begin() + pos_ - 3));
            } else if (startsWith("<?") ) {
                skipPast("?>");
            } else if (startsWith("<!")) {
                skipPast(">"); // DOCTYPE (internal subsets are not supported)
            } else if (startsWith("</")) {
                pos_ += 2;
                std::string name = readName();
                skipSpaces();
                expect('>');
                if (stack.empty() || stack.back()->name != name) {
                    if (!lenient_) fail("Mismatched end tag </" + name + ">");
                    // Close up to the matching element, or ignore a stray end tag.
                    size_t k = stack.size();
                    while (k > 0 && stack[k - 1]->name != name) k--;
                    damaged = true;
                    if (k > 0) stack.resize(k - 1);
                    continue;
                }
                stack.pop_back();
            } else {
                pos_++;
                auto el = std::make_shared<XmlElement>();
                el->name = readName();
                bool selfClosing = false;
                for (;;) {
                    skipSpaces();
                    if (pos_ >= in_.size()) fail("Unterminated start tag");
                    if (in_[pos_] == '/') {
                        pos_++;
                        expect('>');
                        selfClosing = true;
                        break;
                    }
                    if (in_[pos_] == '>') {
                        pos_++;
                        break;
                    }
                    std::string an = readName();
                    skipSpaces();
                    expect('=');
                    skipSpaces();
                    if (pos_ >= in_.size()) fail("Unterminated attribute");
                    char q = static_cast<char>(in_[pos_]);
                    if (q != '"' && q != '\'') fail("Attribute value must be quoted");
                    pos_++;
                    std::string v = readUntil(q);
                    expect(q);
                    el->attributes.push_back(std::make_pair(an, decode(v)));
                }
                if (stack.empty()) {
                    if (root) fail("Multiple root elements");
                    root = el;
                } else {
                    stack.back()->children.push_back(el);
                }
                if (!selfClosing) {
                    if (stack.size() > 512) fail("XML nesting too deep");
                    stack.push_back(el);
                }
            }
        }
        if (!root) fail("Empty XML document");
        if (!stack.empty()) fail("Unclosed element <" + stack.back()->name + ">");
        return root;
    }

    [[noreturn]] void fail(const std::string& msg) { throw HwpException(ErrorCode::CorruptFile, "XML: " + msg); }

    bool startsWith(const char* s) const {
        size_t i = 0;
        for (; s[i] != 0; i++) {
            if (pos_ + i >= in_.size() || in_[pos_ + i] != static_cast<uint8_t>(s[i])) return false;
        }
        return true;
    }

    void skipPast(const char* s) {
        while (pos_ < in_.size()) {
            if (startsWith(s)) {
                size_t n = 0;
                while (s[n] != 0) n++;
                pos_ += n;
                return;
            }
            pos_++;
        }
        fail(std::string("Missing ") + s);
    }

    void skipSpaces() {
        while (pos_ < in_.size() && (in_[pos_] == ' ' || in_[pos_] == '\t' || in_[pos_] == '\r' || in_[pos_] == '\n')) {
            pos_++;
        }
    }

    void expect(char c) {
        if (pos_ >= in_.size() || in_[pos_] != static_cast<uint8_t>(c)) fail(std::string("Expected '") + c + "'");
        pos_++;
    }

    std::string readName() {
        size_t start = pos_;
        while (pos_ < in_.size()) {
            uint8_t c = in_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '/' || c == '>' || c == '=') break;
            pos_++;
        }
        if (pos_ == start) fail("Empty name");
        return std::string(in_.begin() + start, in_.begin() + pos_);
    }

    std::string readUntil(char c) {
        size_t start = pos_;
        while (pos_ < in_.size() && in_[pos_] != static_cast<uint8_t>(c)) pos_++;
        return std::string(in_.begin() + start, in_.begin() + pos_);
    }

    static void appendUtf8(std::string& out, int32_t cp) {
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    static std::string decode(const std::string& s) {
        if (s.find('&') == std::string::npos) return s;
        std::string out;
        size_t i = 0;
        while (i < s.size()) {
            if (s[i] != '&') {
                out.push_back(s[i++]);
                continue;
            }
            size_t semi = s.find(';', i);
            if (semi == std::string::npos || semi - i > 10) {
                out.push_back(s[i++]);
                continue;
            }
            std::string ent = s.substr(i + 1, semi - i - 1);
            if (ent == "lt") out.push_back('<');
            else if (ent == "gt") out.push_back('>');
            else if (ent == "amp") out.push_back('&');
            else if (ent == "quot") out.push_back('"');
            else if (ent == "apos") out.push_back('\'');
            else if (!ent.empty() && ent[0] == '#') {
                long cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::strtol(ent.c_str() + 2, nullptr, 16)
                                                                             : std::strtol(ent.c_str() + 1, nullptr, 10);
                if (cp <= 0 || cp > 0x10FFFF) cp = 0xFFFD;
                appendUtf8(out, static_cast<int32_t>(cp));
            } else {
                out += s.substr(i, semi - i + 1);
            }
            i = semi + 1;
        }
        return out;
    }

    static void addText(XmlElement& parent, const std::string& text) {
        if (text.empty()) return;
        auto t = std::make_shared<XmlElement>();
        t->text = text;
        parent.children.push_back(t);
    }

    const std::vector<uint8_t>& in_;
    size_t pos_;
    bool lenient_;
};

} // namespace

// [한글] 엄격한 파싱: 문법 오류면 CorruptFile.
std::shared_ptr<XmlElement> XmlParser::parse(const std::vector<uint8_t>& utf8) {
    Parser p(utf8, false);
    return p.run();
}

// [한글] 복구 파싱: 깨진 XML 에서도 읽은 데까지 돌려준다 (루트조차 없으면 CorruptFile). damaged 에 손상 여부.
std::shared_ptr<XmlElement> XmlParser::parseSalvage(const std::vector<uint8_t>& utf8, bool& damaged) {
    Parser p(utf8, true);
    std::shared_ptr<XmlElement> root = p.run();
    damaged = p.damaged;
    return root;
}

} // namespace xml
} // namespace hwpimg
