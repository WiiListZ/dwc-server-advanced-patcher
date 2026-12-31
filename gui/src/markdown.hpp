#pragma once

#include <string>
#include <vector>

// The part of Markdown that release notes use: headings, paragraphs, lists,
// quotes, code, tables, rules, bold, italic, strikethrough and links.
namespace markdown
{

struct Span {
    std::string text;
    bool bold = false;
    bool italic = false;
    bool strike = false;
    bool code = false;
    std::string link; // only http and https
};

using Spans = std::vector<Span>;

enum class BlockType {
    Paragraph,
    Heading,
    ListItem,
    Code,
    Rule,
    Table,
};

struct Block {
    BlockType type = BlockType::Paragraph;
    int level = 0;       // heading level (1-6) or list depth (0 = outermost)
    std::string marker;  // list items: "1.", "[x]", "[ ]" or empty for a bullet
    bool quote = false;
    Spans spans;
    std::string code;
    std::vector<std::vector<Spans>> rows; // tables; the first row is the header
};

std::vector<Block> parse(const std::string& text);
Spans parseInline(const std::string& text);

} // namespace markdown
