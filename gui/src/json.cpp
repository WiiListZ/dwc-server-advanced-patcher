#include "json.hpp"

#include <cctype>

namespace
{

class Reader
{
public:
    explicit Reader(const std::string& text)
      : m_text(text)
    {
    }

    void skipSpace()
    {
        while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
        }
    }

    bool take(char expected)
    {
        skipSpace();
        if (m_pos >= m_text.size() || m_text[m_pos] != expected) {
            return false;
        }
        ++m_pos;
        return true;
    }

    char peek()
    {
        skipSpace();
        return m_pos < m_text.size() ? m_text[m_pos] : '\0';
    }

    std::optional<std::string> string()
    {
        if (!take('"')) {
            return std::nullopt;
        }
        std::string out;
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos++];
            if (c == '"') {
                return out;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_pos >= m_text.size()) {
                return std::nullopt;
            }
            switch (const char escape = m_text[m_pos++]) {
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'b':
            case 'f':
                out += ' ';
                break;
            case 'u': {
                const auto code = codepoint();
                if (!code) {
                    return std::nullopt;
                }
                appendUtf8(out, *code);
                break;
            }
            case '"':
            case '\\':
            case '/':
                out += escape;
                break;
            default:
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    // skipValue passes over any value. The brackets inside strings do not count.
    bool skipValue()
    {
        const char first = peek();
        if (first == '"') {
            return string().has_value();
        }
        if (first == '{' || first == '[') {
            int depth = 0;
            while (m_pos < m_text.size()) {
                const char c = m_text[m_pos];
                if (c == '"') {
                    if (!string()) {
                        return false;
                    }
                    continue;
                }
                ++m_pos;
                if (c == '{' || c == '[') {
                    ++depth;
                } else if ((c == '}' || c == ']') && --depth == 0) {
                    return true;
                }
            }
            return false;
        }
        const size_t start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != ',' && m_text[m_pos] != '}' && m_text[m_pos] != ']') {
            ++m_pos;
        }
        return m_pos > start;
    }

private:
    std::optional<unsigned int> hex4()
    {
        if (m_pos + 4 > m_text.size()) {
            return std::nullopt;
        }
        unsigned int value = 0;
        for (int i = 0; i < 4; ++i) {
            const unsigned char c = static_cast<unsigned char>(m_text[m_pos++]);
            if (!std::isxdigit(c)) {
                return std::nullopt;
            }
            value = value * 16 + (std::isdigit(c) ? c - '0' : std::tolower(c) - 'a' + 10);
        }
        return value;
    }

    std::optional<unsigned int> codepoint()
    {
        constexpr unsigned int replacement = 0xFFFD;
        const auto first = hex4();
        if (!first) {
            return std::nullopt;
        }
        if (*first >= 0xDC00 && *first <= 0xDFFF) {
            return replacement;
        }
        if (*first < 0xD800 || *first > 0xDBFF) {
            return first;
        }
        if (m_pos + 1 >= m_text.size() || m_text[m_pos] != '\\' || m_text[m_pos + 1] != 'u') {
            return replacement;
        }
        m_pos += 2;
        const auto second = hex4();
        if (!second) {
            return std::nullopt;
        }
        if (*second < 0xDC00 || *second > 0xDFFF) {
            return replacement;
        }
        return 0x10000 + ((*first - 0xD800) << 10) + (*second - 0xDC00);
    }

    static void appendUtf8(std::string& out, unsigned int code)
    {
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    const std::string& m_text;
    size_t m_pos = 0;
};

} // namespace

std::optional<std::map<std::string, std::string>> topLevelStrings(const std::string& json)
{
    Reader reader(json);
    if (!reader.take('{')) {
        return std::nullopt;
    }
    std::map<std::string, std::string> values;
    if (reader.take('}')) {
        return values;
    }
    do {
        const auto name = reader.string();
        if (!name || !reader.take(':')) {
            return std::nullopt;
        }
        if (reader.peek() == '"') {
            auto value = reader.string();
            if (!value) {
                return std::nullopt;
            }
            values.emplace(*name, std::move(*value));
        } else if (!reader.skipValue()) {
            return std::nullopt;
        }
    } while (reader.take(','));
    return reader.take('}') ? std::optional(values) : std::nullopt;
}
