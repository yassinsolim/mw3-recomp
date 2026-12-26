#pragma once
// JSON as the friends server speaks it (social_client.h): what comes in is
// parsed whole and bounded, because it comes from a network; what goes out is
// written field by field with Quote. Numbers are kept as their text.
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace online::json
{
    // The deepest answer of the server's nests six levels.
    constexpr int kDeepest = 16;

    struct Value
    {
        enum class Kind : uint8_t { Null, False, True, Number, Text, List, Object } kind = Kind::Null;
        std::string text;                                   // Number and Text
        std::vector<Value> list;                            // List
        std::vector<std::pair<std::string, Value>> fields;  // Object, in the order they came

        // The field, or a null value when there is none: a chain of them ends in null.
        const Value& operator[](std::string_view name) const
        {
            static const Value none;
            for (const auto& [key, value] : fields)
                if (key == name) return value;
            return none;
        }
        bool Is() const { return kind == Kind::True; }
        explicit operator bool() const { return kind != Kind::Null; }
        std::string_view Text() const { return kind == Kind::Text ? std::string_view(text) : std::string_view(); }
        int64_t Number() const { return kind == Kind::Number ? std::strtoll(text.c_str(), nullptr, 10) : 0; }
    };

    class Parser
    {
    public:
        explicit Parser(std::string_view in) : in_(in) {}

        // The whole text is one value and nothing else.
        bool Parse(Value& out)
        {
            if (!Any(out, 0)) return false;
            Space();
            return at_ == in_.size();
        }

    private:
        void Space()
        {
            while (at_ < in_.size() && (in_[at_] == ' ' || in_[at_] == '\t' || in_[at_] == '\r' || in_[at_] == '\n')) at_++;
        }
        bool Take(char c)
        {
            Space();
            if (at_ >= in_.size() || in_[at_] != c) return false;
            at_++;
            return true;
        }
        bool Word(std::string_view word)
        {
            if (in_.substr(at_, word.size()) != word) return false;
            at_ += word.size();
            return true;
        }

        bool Any(Value& out, int depth)
        {
            if (depth > kDeepest) return false;
            Space();
            if (at_ >= in_.size()) return false;
            switch (in_[at_])
            {
            case '{':
                at_++;
                out.kind = Value::Kind::Object;
                if (Take('}')) return true;
                do
                {
                    auto& field = out.fields.emplace_back();
                    if (!String(field.first) || !Take(':') || !Any(field.second, depth + 1)) return false;
                } while (Take(','));
                return Take('}');
            case '[':
                at_++;
                out.kind = Value::Kind::List;
                if (Take(']')) return true;
                do
                    if (!Any(out.list.emplace_back(), depth + 1)) return false;
                while (Take(','));
                return Take(']');
            case '"': out.kind = Value::Kind::Text; return String(out.text);
            case 't': out.kind = Value::Kind::True; return Word("true");
            case 'f': out.kind = Value::Kind::False; return Word("false");
            case 'n': out.kind = Value::Kind::Null; return Word("null");
            default: break;
            }
            const size_t from = at_;
            while (at_ < in_.size() && std::string_view("+-.0123456789eE").find(in_[at_]) != std::string_view::npos) at_++;
            out.kind = Value::Kind::Number;
            out.text = in_.substr(from, at_ - from);
            return at_ > from;
        }

        bool Hex4(uint32_t& code)
        {
            if (in_.size() - at_ < 4) return false;
            code = 0;
            for (int i = 0; i < 4; i++)
            {
                const char c = in_[at_++];
                const int digit = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
                if (digit < 0) return false;
                code = code << 4 | uint32_t(digit);
            }
            return true;
        }

        bool String(std::string& out)
        {
            if (!Take('"')) return false;
            while (at_ < in_.size())
            {
                const char c = in_[at_++];
                if (c == '"') return true;
                if (uint8_t(c) < ' ') return false;
                if (c != '\\') { out += c; continue; }
                if (at_ >= in_.size()) return false;
                switch (const char escaped = in_[at_++])
                {
                case '"': case '\\': case '/': out += escaped; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u':
                {
                    uint32_t code = 0, low = 0;
                    if (!Hex4(code)) return false;
                    if (code >= 0xD800 && code < 0xDC00)
                    {
                        if (!Word("\\u") || !Hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    }
                    else if (code >= 0xDC00 && code < 0xE000)
                        return false;
                    if (code < 0x80) out += char(code);
                    else if (code < 0x800) { out += char(0xC0 | code >> 6); out += char(0x80 | (code & 0x3F)); }
                    else if (code < 0x10000)
                    {
                        out += char(0xE0 | code >> 12);
                        out += char(0x80 | (code >> 6 & 0x3F));
                        out += char(0x80 | (code & 0x3F));
                    }
                    else
                    {
                        out += char(0xF0 | code >> 18);
                        out += char(0x80 | (code >> 12 & 0x3F));
                        out += char(0x80 | (code >> 6 & 0x3F));
                        out += char(0x80 | (code & 0x3F));
                    }
                    break;
                }
                default: return false;
                }
            }
            return false;
        }

        std::string_view in_;
        size_t at_ = 0;
    };

    inline void Quote(std::string& out, std::string_view text)
    {
        constexpr char kDigits[] = "0123456789abcdef";
        out += '"';
        for (const char c : text)
        {
            if (c == '"' || c == '\\') { out += '\\'; out += c; }
            else if (uint8_t(c) < ' ') { out += "\\u00"; out += kDigits[uint8_t(c) >> 4]; out += kDigits[c & 15]; }
            else out += c;
        }
        out += '"';
    }
}
