#include "markdown.hpp"

#include <iostream>

using namespace markdown;

namespace
{

int failures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        std::cerr << "FAILED: " << what << "\n";
        ++failures;
    }
}

std::string plain(const Spans& spans)
{
    std::string out;
    for (const Span& span : spans) out += span.text;
    return out;
}

} // namespace

int main()
{
    {
        const auto blocks = parse("# Title #\r\n\r\nFirst line\r\nsecond line\r\n\r\n- one\r\n- two\r\n  more of two\r\n    - inside\r\n1. first\r\n2) second\r\n\r\n---\r\nEnd");
        check(blocks.size() == 9, "number of blocks");
        if (blocks.size() == 9) {
            check(blocks[0].type == BlockType::Heading && blocks[0].level == 1 && plain(blocks[0].spans) == "Title", "heading");
            check(blocks[1].type == BlockType::Paragraph && plain(blocks[1].spans) == "First line second line", "lines of a paragraph are joined");
            check(blocks[2].type == BlockType::ListItem && blocks[2].marker.empty() && blocks[2].level == 0, "bullet");
            check(plain(blocks[3].spans) == "two more of two", "text of an item goes on in the next line");
            check(blocks[4].level == 1 && plain(blocks[4].spans) == "inside", "nested item");
            check(blocks[5].marker == "1." && blocks[5].level == 0, "numbered item");
            check(blocks[6].marker == "2.", "number with a parenthesis");
            check(blocks[7].type == BlockType::Rule, "rule");
            check(plain(blocks[8].spans) == "End", "paragraph after a rule");
        }
    }
    {
        const auto spans = parseInline("Use **bold _both_** and *italic*, `a **b**` ~~old~~ [site](https://example.com/a_(b)) end");
        check(plain(spans) == "Use bold both and italic, a **b** old site end", "markers are removed");
        bool bold = false, both = false, italic = false, code = false, strike = false, link = false;
        for (const Span& span : spans) {
            bold |= span.text == "bold " && span.bold && !span.italic;
            both |= span.text == "both" && span.bold && span.italic;
            italic |= span.text == "italic" && span.italic && !span.bold;
            code |= span.text == "a **b**" && span.code;
            strike |= span.text == "old" && span.strike;
            link |= span.text == "site" && span.link == "https://example.com/a_(b)";
        }
        check(bold && both && italic && code && strike && link, "styles of the spans");
    }
    check(plain(parseInline("stage1_v1_file and 2 * 3 * 4")) == "stage1_v1_file and 2 * 3 * 4", "underscores and stars in text");
    check(plain(parseInline("**not closed")) == "**not closed", "unclosed marker stays");
    check(plain(parseInline("\\*star\\* &amp; <b>tag</b><br>next")) == "*star* & tag\nnext", "escapes, entities and tags");
    {
        const auto spans = parseInline("**Full Changelog**: https://github.com/a/b/compare/v1.0.5...v1.0.6.");
        check(spans.size() == 4 && spans[2].link == "https://github.com/a/b/compare/v1.0.5...v1.0.6" && spans[3].text == ".", "bare link");
    }
    {
        const auto spans = parseInline("[run](javascript:alert(1)) [file](file:///etc/passwd) ![](https://example.com/a.png)");
        check(plain(spans) == "run file Image", "labels of links");
        for (const Span& span : spans) check(span.link.empty() || span.link == "https://example.com/a.png", "only web links");
    }
    {
        const auto blocks = parse("| Step | What |\n|---|:--:|\n| **1** | a \\| b |\n| 2 |\n\n> quoted\n> text\n\n```sh\nmake   all\n  # no heading\n```");
        check(blocks.size() == 3, "table, quote and code");
        if (blocks.size() == 3) {
            check(blocks[0].type == BlockType::Table && blocks[0].rows.size() == 3 && blocks[0].rows[1].size() == 2, "table");
            check(plain(blocks[0].rows[1][1]) == "a | b" && blocks[0].rows[1][0][0].bold, "table cells");
            check(blocks[0].rows[2].size() == 2, "short rows are filled");
            check(blocks[1].quote && plain(blocks[1].spans) == "quoted text", "quote");
            check(blocks[2].type == BlockType::Code && blocks[2].code == "make   all\n  # no heading", "code");
        }
    }
    {
        const auto blocks = parse("- [x] done\n- [ ] open\n\n<!-- hidden\nstill hidden -->\nshown");
        check(blocks.size() == 3 && blocks[0].marker == "[x]" && blocks[1].marker == "[ ]" && plain(blocks[2].spans) == "shown", "tasks and comments");
    }
    check(parse("").empty() && parse("\n\n  \n").empty(), "empty text");
    // Broken input must neither hang nor crash.
    for (const char* text : {"[", "![", "[a](", "[a]", "`", "``", "**", "***", "****", "* ", "- ", "#", "|", "|-", "```", "> ", "\\", "<", "<a", "&", "[[[[](((", "_*_*_*"}) {
        parse(text);
    }
    parse(std::string(20000, '['));
    parse(std::string(5000, '*') + "a");
    if (failures == 0) std::cout << "markdown ok\n";
    return failures == 0 ? 0 : 1;
}
