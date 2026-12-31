#include "markdown_view.hpp"

#include "platform.hpp"
#include "ui.hpp"

#include <algorithm>
#include <cmath>

using markdown::Block;
using markdown::BlockType;
using markdown::Span;
using markdown::Spans;

namespace
{

// A piece of text on one line: a word with the space before it.
struct Piece {
    ImVec2 pos;
    float width = 0;
    std::string text;
    const Span* span = nullptr;
};

struct Layout {
    std::vector<Piece> pieces;
    float width = 0;
    float height = 0;
};

ImFont* fontOf(const Span& span, ImFont* base)
{
    if (span.code) return ui::fonts().mono;
    return span.bold ? ui::fonts().strong : base;
}

float textWidth(ImFont* font, const char* start, const char* end)
{
    return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0, start, end).x;
}

// layout breaks the spans into lines of the given width.
Layout layout(const Spans& spans, float width, ImFont* base)
{
    Layout out;
    const float line = std::round(base->FontSize * 1.45f);
    const float codePadding = ui::px(4);
    float x = 0, y = 0;
    bool space = false;

    auto put = [&](const Span& span, const char* start, const char* end) {
        ImFont* font = fontOf(span, base);
        const float padding = span.code ? codePadding : 0;
        float size = textWidth(font, start, end) + 2 * padding;
        const float spaceWidth = space && x > 0 ? textWidth(base, " ", nullptr) : 0;
        if (x > 0 && x + spaceWidth + size > width) {
            x = 0;
            y += line;
        } else if (spaceWidth > 0) {
            // The space belongs to a link or a code span when both sides do.
            if (!out.pieces.empty() && out.pieces.back().span == &span && !span.code) {
                out.pieces.push_back({ImVec2(x, y), spaceWidth, " ", &span});
            }
            x += spaceWidth;
        }
        // A word that is longer than the line is cut into parts.
        while (size > width && end - start > 1) {
            const char* cut = start;
            const char* fits = start;
            while (cut < end) {
                do ++cut; while (cut < end && (static_cast<unsigned char>(*cut) & 0xC0) == 0x80);
                if (textWidth(font, start, cut) + 2 * padding > width) break;
                fits = cut;
            }
            if (fits == start) fits = cut;
            const float part = textWidth(font, start, fits) + 2 * padding;
            out.pieces.push_back({ImVec2(x, y), part, std::string(start, fits), &span});
            out.width = std::max(out.width, x + part);
            start = fits;
            x = 0;
            y += line;
            size = textWidth(font, start, end) + 2 * padding;
        }
        if (start < end) {
            out.pieces.push_back({ImVec2(x, y), size, std::string(start, end), &span});
            x += size;
            out.width = std::max(out.width, x);
        }
        space = false;
    };

    for (const Span& span : spans) {
        const char* text = span.text.c_str();
        const char* end = text + span.text.size();
        if (span.code) {
            // Short code stays in one piece, long code may break at spaces.
            if (textWidth(ui::fonts().mono, text, end) < width * 0.6f) {
                put(span, text, end);
                continue;
            }
        }
        while (text < end) {
            if (*text == '\n') {
                x = 0;
                y += line;
                space = false;
                ++text;
            } else if (*text == ' ') {
                space = true;
                ++text;
            } else {
                const char* word = text;
                while (text < end && *text != ' ' && *text != '\n') ++text;
                put(span, word, text);
            }
        }
    }
    out.height = y + line;
    return out;
}

void drawLayout(const Layout& layout, const ImVec2& origin, ImFont* base, const ImVec4& ink)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float line = std::round(base->FontSize * 1.45f);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool active = ImGui::IsWindowHovered();
    const Span* hovered = nullptr;
    if (active) {
        for (const Piece& piece : layout.pieces) {
            const ImVec2 min(origin.x + piece.pos.x, origin.y + piece.pos.y);
            if (!piece.span->link.empty() && mouse.x >= min.x && mouse.x < min.x + piece.width && mouse.y >= min.y && mouse.y < min.y + line) {
                hovered = piece.span;
            }
        }
    }
    for (const Piece& piece : layout.pieces) {
        const Span& span = *piece.span;
        ImFont* font = fontOf(span, base);
        const ImVec2 min(origin.x + piece.pos.x, origin.y + piece.pos.y);
        const float textY = std::round(min.y + (line - font->FontSize) / 2);
        ImVec4 color = span.bold || span.italic ? ui::kText : ink;
        if (!span.link.empty()) color = &span == hovered ? ui::kText : ui::kBlue;
        const ImU32 packed = ImGui::GetColorU32(color);
        if (span.code) {
            draw->AddRectFilled(ImVec2(min.x, min.y + ui::px(1)), ImVec2(min.x + piece.width, min.y + line - ui::px(1)),
                                ImGui::GetColorU32(ImVec4(1, 1, 1, 0.09f)), ui::px(4));
        }
        draw->AddText(font, font->FontSize, ImVec2(min.x + (span.code ? ui::px(4) : 0), textY), packed, piece.text.c_str());
        if (!span.link.empty()) {
            const float underline = std::round(textY + font->FontSize + ui::px(1));
            draw->AddLine(ImVec2(min.x, underline), ImVec2(min.x + piece.width, underline), packed, 1.0f);
        }
        if (span.strike) {
            const float middle = std::round(textY + font->FontSize * 0.56f);
            draw->AddLine(ImVec2(min.x, middle), ImVec2(min.x + piece.width, middle), packed, 1.0f);
        }
    }
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s", hovered->link.c_str());
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) openUrl(hovered->link);
    }
}

void drawSpans(const Spans& spans, float width, ImFont* base, const ImVec4& ink)
{
    const Layout result = layout(spans, width, base);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(std::min(width, result.width), result.height));
    drawLayout(result, origin, base, ink);
}

void drawTable(const Block& block, float width)
{
    if (block.rows.empty() || block.rows.front().empty()) return;
    const size_t columns = block.rows.front().size();
    const ui::Fonts& fonts = ui::fonts();
    const float padding = ui::px(10);

    // Columns get the width they want, scaled down when the page is narrower.
    std::vector<float> widths(columns, 0);
    for (const auto& row : block.rows) {
        for (size_t c = 0; c < columns; ++c) {
            widths[c] = std::max(widths[c], layout(row[c], FLT_MAX, fonts.body).width + 2 * padding);
        }
    }
    float total = 0;
    for (float w : widths) total += w;
    if (total > width) {
        const float fair = width / static_cast<float>(columns);
        float small = 0, large = 0;
        for (float w : widths) (w <= fair ? small : large) += w;
        for (float& w : widths) {
            if (w > fair) w *= (width - small) / large;
        }
        total = width;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 border = ImGui::GetColorU32(ui::kBorder);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    float y = 0;
    for (size_t r = 0; r < block.rows.size(); ++r) {
        ImFont* font = r == 0 ? fonts.strong : fonts.body;
        std::vector<Layout> cells;
        float height = 0;
        for (size_t c = 0; c < columns; ++c) {
            cells.push_back(layout(block.rows[r][c], std::max(ui::px(30), widths[c] - 2 * padding), font));
            height = std::max(height, cells.back().height);
        }
        height += ui::px(12);
        if (r == 0) {
            draw->AddRectFilled(ImVec2(start.x, start.y + y), ImVec2(start.x + total, start.y + y + height),
                                ImGui::GetColorU32(ImVec4(1, 1, 1, 0.04f)));
        } else {
            draw->AddLine(ImVec2(start.x, start.y + y), ImVec2(start.x + total, start.y + y), border);
        }
        float x = 0;
        for (size_t c = 0; c < columns; ++c) {
            drawLayout(cells[c], ImVec2(start.x + x + padding, start.y + y + ui::px(6)), font, r == 0 ? ui::kText : ui::kMuted);
            x += widths[c];
        }
        y += height;
    }
    draw->AddRect(start, ImVec2(start.x + total, start.y + y), border, ui::px(6));
    ImGui::Dummy(ImVec2(total, y));
}

} // namespace

void drawMarkdown(const std::vector<Block>& blocks)
{
    const ui::Fonts& fonts = ui::fonts();
    const ImVec4 ink{0.80f, 0.80f, 0.80f, 1.0f};
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    for (size_t i = 0; i < blocks.size(); ++i) {
        const Block& block = blocks[i];
        const Block* previous = i > 0 ? &blocks[i - 1] : nullptr;
        if (previous) {
            float space = 10;
            if (block.type == BlockType::Heading) space = block.level <= 2 ? 22.0f : 16.0f;
            else if (block.type == BlockType::ListItem && previous->type == BlockType::ListItem) space = 4;
            else if (previous->type == BlockType::Heading) space = 8;
            ui::gap(space);
        }
        const float quoteIndent = block.quote ? ui::px(14) : 0;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        if (quoteIndent > 0) ImGui::Indent(quoteIndent);
        const float width = std::max(ui::px(40), ImGui::GetContentRegionAvail().x);

        switch (block.type) {
        case BlockType::Heading:
            drawSpans(block.spans, width, block.level == 1 ? fonts.title : fonts.strong, ui::kText);
            if (block.level == 2) {
                ui::gap(4);
                ui::divider();
            }
            break;
        case BlockType::Paragraph:
            drawSpans(block.spans, width, fonts.body, block.quote ? ui::kMuted : ink);
            break;
        case BlockType::ListItem: {
            const float indent = ui::px(20) * static_cast<float>(block.level);
            const float markerWidth = ui::px(20) + (block.marker.size() > 2 && block.marker[0] != '[' ? ui::px(8) : 0);
            const ImVec2 start(top.x + quoteIndent + indent, top.y);
            const float line = std::round(fonts.body->FontSize * 1.45f);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (block.marker.empty()) {
                draw->AddCircleFilled(ImVec2(start.x + ui::px(8), start.y + line / 2), ui::px(2.2f), ImGui::GetColorU32(ui::kMuted));
            } else if (block.marker[0] == '[') {
                ui::stateIconAt(draw, block.marker == "[x]" ? ui::State::Ok : ui::State::Idle, ImVec2(start.x + ui::px(8), start.y + line / 2));
            } else {
                draw->AddText(fonts.body, fonts.body->FontSize, ImVec2(start.x, std::round(start.y + (line - fonts.body->FontSize) / 2)),
                              ImGui::GetColorU32(ui::kMuted), block.marker.c_str());
            }
            ImGui::Indent(indent + markerWidth);
            drawSpans(block.spans, std::max(ui::px(40), width - indent - markerWidth), fonts.body, ink);
            ImGui::Unindent(indent + markerWidth);
            break;
        }
        case BlockType::Code: {
            const float padding = ui::px(12);
            ImFont* font = fonts.mono;
            const ImVec2 size = font->CalcTextSizeA(font->FontSize, FLT_MAX, width - 2 * padding, block.code.c_str());
            const ImVec2 min = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(width, size.y + 2 * padding));
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 max(min.x + width, min.y + size.y + 2 * padding);
            draw->AddRectFilled(min, max, ImGui::GetColorU32(ImVec4(1, 1, 1, 0.05f)), ui::px(7));
            draw->AddRect(min, max, ImGui::GetColorU32(ui::kBorder), ui::px(7));
            draw->AddText(font, font->FontSize, ImVec2(min.x + padding, min.y + padding), ImGui::GetColorU32(ui::kText),
                          block.code.c_str(), nullptr, width - 2 * padding);
            break;
        }
        case BlockType::Rule:
            ui::gap(4);
            ui::divider();
            ui::gap(4);
            break;
        case BlockType::Table:
            drawTable(block, width);
            break;
        }

        if (quoteIndent > 0) {
            ImGui::Unindent(quoteIndent);
            const float bottom = ImGui::GetCursorScreenPos().y;
            ImGui::GetWindowDrawList()->AddRectFilled(top, ImVec2(top.x + ui::px(3), bottom), ImGui::GetColorU32(ui::kInputBorder), ui::px(2));
        }
    }
    ImGui::PopStyleVar();
}
