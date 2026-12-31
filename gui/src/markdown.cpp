#include "markdown.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string_view>

namespace markdown
{

namespace
{

bool isSpace(char c)
{
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool isAlnum(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

std::string trim(const std::string& text)
{
    size_t start = 0;
    size_t end = text.size();
    while (start < end && isSpace(text[start])) ++start;
    while (end > start && isSpace(text[end - 1])) --end;
    return text.substr(start, end - start);
}

bool startsWith(const std::string& text, size_t pos, std::string_view prefix)
{
    return text.compare(pos, prefix.size(), prefix) == 0;
}

bool isWebLink(const std::string& url)
{
    return startsWith(url, 0, "https://") || startsWith(url, 0, "http://");
}

struct Style {
    bool bold = false;
    bool italic = false;
    bool strike = false;
    std::string link;
};

void append(Spans& spans, const std::string& text, const Style& style, bool code = false)
{
    if (text.empty()) {
        return;
    }
    if (!spans.empty()) {
        Span& last = spans.back();
        if (last.bold == style.bold && last.italic == style.italic && last.strike == style.strike &&
            last.code == code && last.link == style.link) {
            last.text += text;
            return;
        }
    }
    spans.push_back({text, style.bold, style.italic, style.strike, code, style.link});
}

// decodeEntity reads one of the HTML entities people write by hand.
bool decodeEntity(const std::string& text, size_t pos, std::string& out, size_t& length)
{
    static const std::pair<std::string_view, std::string_view> entities[] = {
        {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&nbsp;", " "},
    };
    for (const auto& [name, value] : entities) {
        if (startsWith(text, pos, name)) {
            out = value;
            length = name.size();
            return true;
        }
    }
    return false;
}

// closing finds the end of an emphasis that starts at pos with marker.
size_t closing(const std::string& text, size_t pos, std::string_view marker)
{
    size_t start = pos + marker.size();
    if (start >= text.size() || isSpace(text[start])) {
        return std::string::npos;
    }
    const char c = marker.front();
    // Underscores inside words (stage1_v1) are not emphasis.
    if (c == '_' && pos > 0 && isAlnum(text[pos - 1])) {
        return std::string::npos;
    }
    for (size_t i = start; i < text.size(); ++i) {
        if (text[i] == '\\') {
            ++i;
        } else if (text[i] == '`') {
            const size_t end = text.find('`', i + 1);
            if (end == std::string::npos) continue;
            i = end;
        } else if (startsWith(text, i, marker) && !isSpace(text[i - 1]) && i > start) {
            const size_t after = i + marker.size();
            if (marker.size() == 1 && after < text.size() && text[after] == c) {
                ++i; // a double marker inside a single one
                continue;
            }
            if (c == '_' && after < text.size() && isAlnum(text[after])) {
                continue;
            }
            return i;
        }
    }
    return std::string::npos;
}

void inlineInto(Spans& spans, const std::string& text, const Style& style, int depth);

// linkAt reads [text](url) or ![text](url) at pos.
bool linkAt(Spans& spans, const std::string& text, size_t& pos, const Style& style, int depth)
{
    const bool image = text[pos] == '!';
    const size_t open = image ? pos + 1 : pos;
    int nested = 0;
    size_t end = std::string::npos;
    for (size_t i = open; i < text.size(); ++i) {
        if (text[i] == '\\') {
            ++i;
        } else if (text[i] == '[') {
            ++nested;
        } else if (text[i] == ']' && --nested == 0) {
            end = i;
            break;
        }
    }
    if (end == std::string::npos || end + 1 >= text.size() || text[end + 1] != '(') {
        return false;
    }
    size_t close = end + 2;
    int parentheses = 1;
    for (; close < text.size(); ++close) {
        if (text[close] == '(') {
            ++parentheses;
        } else if (text[close] == ')' && --parentheses == 0) {
            break;
        }
    }
    if (close >= text.size()) {
        return false;
    }
    std::string url = trim(text.substr(end + 2, close - end - 2));
    url = url.substr(0, url.find_first_of(" \t")); // without the optional title
    std::string label = text.substr(open + 1, end - open - 1);
    if (image && label.empty()) {
        label = "Image";
    }
    Style inner = style;
    if (isWebLink(url)) {
        inner.link = url;
    }
    inlineInto(spans, label, inner, depth + 1);
    pos = close + 1;
    return true;
}

void inlineInto(Spans& spans, const std::string& text, const Style& style, int depth)
{
    std::string plain;
    auto flush = [&] {
        append(spans, plain, style);
        plain.clear();
    };
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\' && i + 1 < text.size() && std::ispunct(static_cast<unsigned char>(text[i + 1]))) {
            plain += text[i + 1];
            i += 2;
            continue;
        }
        if (c == '`') {
            size_t ticks = 1;
            while (i + ticks < text.size() && text[i + ticks] == '`') ++ticks;
            const std::string fence(ticks, '`');
            const size_t end = text.find(fence, i + ticks);
            if (end != std::string::npos) {
                flush();
                std::string code = text.substr(i + ticks, end - i - ticks);
                if (ticks > 1) code = trim(code);
                append(spans, code, style, true);
                i = end + ticks;
                continue;
            }
        }
        if (depth < 8) {
            if ((c == '[' || (c == '!' && i + 1 < text.size() && text[i + 1] == '[')) && style.link.empty()) {
                size_t next = i;
                Spans linked;
                if (linkAt(linked, text, next, style, depth)) {
                    flush();
                    for (Span& span : linked) spans.push_back(std::move(span));
                    i = next;
                    continue;
                }
            }
            bool matched = false;
            for (std::string_view marker : {"**", "__", "~~", "*", "_"}) {
                if (!startsWith(text, i, marker)) continue;
                const size_t end = closing(text, i, marker);
                if (end == std::string::npos) continue;
                flush();
                Style inner = style;
                if (marker == "~~") inner.strike = true;
                else if (marker.size() == 2) inner.bold = true;
                else inner.italic = true;
                inlineInto(spans, text.substr(i + marker.size(), end - i - marker.size()), inner, depth + 1);
                i = end + marker.size();
                matched = true;
                break;
            }
            if (matched) continue;
        }
        if (c == '<') {
            const size_t end = text.find('>', i + 1);
            if (end != std::string::npos) {
                const std::string inside = text.substr(i + 1, end - i - 1);
                if (isWebLink(inside)) {
                    flush();
                    Style linked = style;
                    linked.link = inside;
                    append(spans, inside, linked);
                    i = end + 1;
                    continue;
                }
                // Hide HTML tags; <br> becomes a line break.
                if (!inside.empty() && (std::isalpha(static_cast<unsigned char>(inside[0])) || inside[0] == '/' || inside[0] == '!')) {
                    if (startsWith(inside, 0, "br")) plain += '\n';
                    i = end + 1;
                    continue;
                }
            }
        }
        if (c == '&') {
            std::string decoded;
            size_t length = 0;
            if (decodeEntity(text, i, decoded, length)) {
                plain += decoded;
                i += length;
                continue;
            }
        }
        if (c == 'h' && style.link.empty() && (i == 0 || !isAlnum(text[i - 1])) &&
            (startsWith(text, i, "https://") || startsWith(text, i, "http://"))) {
            size_t end = i;
            while (end < text.size() && !isSpace(text[end]) && text[end] != '<' && text[end] != '|') ++end;
            while (end > i && std::string_view(".,;:!?)'\"*_").find(text[end - 1]) != std::string_view::npos) --end;
            flush();
            Style linked = style;
            linked.link = text.substr(i, end - i);
            append(spans, linked.link, linked);
            i = end;
            continue;
        }
        plain += c;
        ++i;
    }
    flush();
}

struct ListMarker {
    size_t indent = 0;
    size_t content = 0; // where the text of the item starts
    std::string marker;
};

bool listMarker(const std::string& line, ListMarker& out)
{
    size_t i = 0;
    while (i < line.size() && line[i] == ' ') ++i;
    out.indent = i;
    out.marker.clear();
    if (i >= line.size()) return false;
    if (line[i] == '-' || line[i] == '*' || line[i] == '+') {
        ++i;
    } else {
        const size_t digits = i;
        while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i]))) ++i;
        if (i == digits || i - digits > 9 || i >= line.size() || (line[i] != '.' && line[i] != ')')) return false;
        out.marker = line.substr(digits, i - digits) + ".";
        ++i;
    }
    if (i < line.size() && line[i] != ' ') return false;
    while (i < line.size() && line[i] == ' ') ++i;
    if (startsWith(line, i, "[ ] ")) {
        out.marker = "[ ]";
        i += 4;
    } else if (startsWith(line, i, "[x] ") || startsWith(line, i, "[X] ")) {
        out.marker = "[x]";
        i += 4;
    }
    out.content = i;
    return i < line.size();
}

bool isRule(const std::string& line)
{
    const std::string text = trim(line);
    int count = 0;
    for (char c : text) {
        if (c == text[0]) ++count;
        else if (c != ' ') return false;
    }
    return count >= 3 && (text[0] == '-' || text[0] == '*' || text[0] == '_');
}

std::vector<std::string> cells(const std::string& line)
{
    std::string text = trim(line);
    if (!text.empty() && text.front() == '|') text.erase(0, 1);
    if (!text.empty() && text.back() == '|' && (text.size() < 2 || text[text.size() - 2] != '\\')) text.pop_back();
    std::vector<std::string> out;
    std::string cell;
    bool code = false;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '|') {
            cell += '|';
            ++i;
        } else if (text[i] == '|' && !code) {
            out.push_back(trim(cell));
            cell.clear();
        } else {
            if (text[i] == '`') code = !code;
            cell += text[i];
        }
    }
    out.push_back(trim(cell));
    return out;
}

bool isTableDivider(const std::string& line)
{
    if (line.find('-') == std::string::npos || line.find('|') == std::string::npos) return false;
    return std::all_of(line.begin(), line.end(), [](char c) { return c == '|' || c == '-' || c == ':' || c == ' '; });
}

} // namespace

Spans parseInline(const std::string& text)
{
    Spans spans;
    inlineInto(spans, text, {}, 0);
    return spans;
}

std::vector<Block> parse(const std::string& text)
{
    std::vector<std::string> lines;
    {
        std::istringstream stream(text);
        std::string line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string expanded;
            for (char c : line) {
                if (c == '\t') expanded += "    ";
                else expanded += c;
            }
            lines.push_back(std::move(expanded));
        }
    }

    std::vector<Block> blocks;
    std::string paragraph;
    Block pending;
    bool open = false;
    std::vector<size_t> listIndents; // indents of the lists around the current item

    auto flush = [&] {
        if (open && !trim(paragraph).empty()) {
            pending.spans = parseInline(trim(paragraph));
            blocks.push_back(pending);
        }
        paragraph.clear();
        open = false;
    };

    bool comment = false;
    for (size_t n = 0; n < lines.size(); ++n) {
        std::string line = lines[n];
        if (comment || startsWith(trim(line), 0, "<!--")) {
            flush();
            comment = line.find("-->") == std::string::npos;
            continue;
        }

        bool quote = false;
        size_t first = line.find_first_not_of(' ');
        while (first != std::string::npos && line[first] == '>') {
            quote = true;
            line.erase(0, first + 1);
            if (!line.empty() && line[0] == ' ') line.erase(0, 1);
            first = line.find_first_not_of(' ');
        }
        if (open && pending.quote != quote) {
            flush();
        }
        if (first == std::string::npos) {
            flush();
            continue;
        }

        if (startsWith(line, first, "```") || startsWith(line, first, "~~~")) {
            flush();
            const std::string fence = line.substr(first, 3);
            Block block;
            block.type = BlockType::Code;
            block.quote = quote;
            for (++n; n < lines.size() && !startsWith(trim(lines[n]), 0, fence); ++n) {
                const std::string& code = lines[n];
                const size_t skip = std::min(first, code.find_first_not_of(' ') == std::string::npos ? code.size() : code.find_first_not_of(' '));
                block.code += code.substr(skip) + "\n";
            }
            if (!block.code.empty()) block.code.pop_back();
            blocks.push_back(std::move(block));
            continue;
        }

        size_t hashes = 0;
        while (first + hashes < line.size() && line[first + hashes] == '#') ++hashes;
        if (hashes >= 1 && hashes <= 6 && first + hashes < line.size() && line[first + hashes] == ' ') {
            flush();
            listIndents.clear();
            std::string title = trim(line.substr(first + hashes));
            while (!title.empty() && title.back() == '#') title.pop_back();
            Block block;
            block.type = BlockType::Heading;
            block.level = static_cast<int>(hashes);
            block.quote = quote;
            block.spans = parseInline(trim(title));
            blocks.push_back(std::move(block));
            continue;
        }

        if (isRule(line)) {
            flush();
            listIndents.clear();
            Block block;
            block.type = BlockType::Rule;
            blocks.push_back(std::move(block));
            continue;
        }

        if (line.find('|') != std::string::npos && n + 1 < lines.size() && isTableDivider(lines[n + 1])) {
            flush();
            Block block;
            block.type = BlockType::Table;
            auto addRow = [&](const std::string& row) {
                std::vector<Spans> parsed;
                for (const std::string& cell : cells(row)) parsed.push_back(parseInline(cell));
                if (!block.rows.empty()) parsed.resize(block.rows.front().size());
                block.rows.push_back(std::move(parsed));
            };
            addRow(line);
            for (n += 2; n < lines.size() && lines[n].find('|') != std::string::npos; ++n) addRow(lines[n]);
            --n;
            blocks.push_back(std::move(block));
            continue;
        }

        ListMarker marker;
        if (listMarker(line, marker)) {
            flush();
            while (!listIndents.empty() && marker.indent < listIndents.back()) listIndents.pop_back();
            if (listIndents.empty() || marker.indent >= listIndents.back() + 2) listIndents.push_back(marker.indent);
            pending = {};
            pending.type = BlockType::ListItem;
            pending.level = static_cast<int>(std::min<size_t>(listIndents.size() - 1, 5));
            pending.marker = marker.marker;
            pending.quote = quote;
            paragraph = line.substr(marker.content);
            open = true;
            continue;
        }

        if (!open) {
            pending = {};
            pending.quote = quote;
            if (first == 0) listIndents.clear();
            open = true;
        } else {
            // Two spaces or a backslash at the end of a line force a break.
            const std::string& before = lines[n - 1];
            const bool hardBreak = before.size() >= 2 && (before.back() == '\\' || before.compare(before.size() - 2, 2, "  ") == 0);
            if (!paragraph.empty() && paragraph.back() == '\\') paragraph.pop_back();
            paragraph = trim(paragraph) + (hardBreak ? "\n" : " ");
        }
        paragraph += line.substr(first);
    }
    flush();
    return blocks;
}

} // namespace markdown
