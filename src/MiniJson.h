#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ambs::json {

struct Value;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

struct Value {
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data{nullptr};

    bool IsObject() const noexcept { return std::holds_alternative<Object>(data); }
    bool IsArray() const noexcept { return std::holds_alternative<Array>(data); }
    bool IsString() const noexcept { return std::holds_alternative<std::string>(data); }
    bool IsNumber() const noexcept { return std::holds_alternative<double>(data); }

    const Value* Get(const std::string& key) const noexcept {
        if (!IsObject()) return nullptr;
        const auto& obj = std::get<Object>(data);
        const auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }

    std::string AsString() const {
        return IsString() ? std::get<std::string>(data) : std::string{};
    }

    std::int64_t AsInt64(std::int64_t fallback = 0) const noexcept {
        return IsNumber() ? static_cast<std::int64_t>(std::get<double>(data)) : fallback;
    }
};

namespace detail {

inline void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class Parser final {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    bool Parse(Value& out) {
        SkipWs();
        if (!ParseValue(out, 0)) return false;
        SkipWs();
        return pos_ == src_.size();
    }

private:
    void SkipWs() {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool ParseHex4(std::uint32_t& value) {
        if (pos_ + 4 > src_.size()) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src_[pos_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(10 + c - 'A');
            else return false;
        }
        return true;
    }

    bool ParseString(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                const char esc = src_[pos_++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!ParseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            std::uint32_t low = 0;
                            if (!ParseHex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        } else {
                            return false;
                        }
                    }
                    AppendUtf8(out, cp);
                    break;
                }
                default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseNumber(double& out) {
        const std::size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) return false;
        while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        try {
            std::size_t consumed = 0;
            const std::string token(src_.substr(start, pos_ - start));
            out = std::stod(token, &consumed);
            return consumed == token.size();
        } catch (...) {
            return false;
        }
    }

    bool ParseValue(Value& out, int depth) {
        if (depth > 32 || pos_ >= src_.size()) return false;
        const char c = src_[pos_];
        if (c == '"') {
            std::string s;
            if (!ParseString(s)) return false;
            out.data = std::move(s);
            return true;
        }
        if (c == '{') {
            ++pos_;
            Object obj;
            SkipWs();
            if (pos_ < src_.size() && src_[pos_] == '}') { ++pos_; out.data = std::move(obj); return true; }
            for (;;) {
                SkipWs();
                std::string key;
                if (!ParseString(key)) return false;
                SkipWs();
                if (pos_ >= src_.size() || src_[pos_] != ':') return false;
                ++pos_;
                SkipWs();
                Value val;
                if (!ParseValue(val, depth + 1)) return false;
                obj[std::move(key)] = std::move(val);
                SkipWs();
                if (pos_ >= src_.size()) return false;
                if (src_[pos_] == '}') { ++pos_; out.data = std::move(obj); return true; }
                if (src_[pos_] != ',') return false;
                ++pos_;
            }
        }
        if (c == '[') {
            ++pos_;
            Array arr;
            SkipWs();
            if (pos_ < src_.size() && src_[pos_] == ']') { ++pos_; out.data = std::move(arr); return true; }
            for (;;) {
                SkipWs();
                Value val;
                if (!ParseValue(val, depth + 1)) return false;
                arr.push_back(std::move(val));
                SkipWs();
                if (pos_ >= src_.size()) return false;
                if (src_[pos_] == ']') { ++pos_; out.data = std::move(arr); return true; }
                if (src_[pos_] != ',') return false;
                ++pos_;
            }
        }
        if (src_.substr(pos_, 4) == "true") { pos_ += 4; out.data = true; return true; }
        if (src_.substr(pos_, 5) == "false") { pos_ += 5; out.data = false; return true; }
        if (src_.substr(pos_, 4) == "null") { pos_ += 4; out.data = nullptr; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            double num = 0;
            if (!ParseNumber(num)) return false;
            out.data = num;
            return true;
        }
        return false;
    }

    std::string_view src_;
    std::size_t pos_{};
};

} // namespace detail

inline bool Parse(std::string_view input, Value& out) {
    detail::Parser p(input);
    return p.Parse(out);
}

inline std::string EscapeString(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(kHex[(c >> 4) & 0xF]);
                out.push_back(kHex[c & 0xF]);
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

} // namespace ambs::json
