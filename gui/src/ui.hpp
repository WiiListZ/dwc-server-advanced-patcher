#pragma once

#include "icons.hpp"

#include "imgui.h"

#include <initializer_list>
#include <string>

// The look of the program: the colors, fonts and icons of the server panel
// (the neutral dark theme of shadcn/ui, Geist and Lucide) and the few widgets
// the pages are made of.
namespace ui
{

inline constexpr ImVec4 kBackground{0.039f, 0.039f, 0.039f, 1.0f};
inline constexpr ImVec4 kCard{0.090f, 0.090f, 0.090f, 1.0f};
inline constexpr ImVec4 kAccent{0.149f, 0.149f, 0.149f, 1.0f};
inline constexpr ImVec4 kText{0.980f, 0.980f, 0.980f, 1.0f};
inline constexpr ImVec4 kMuted{0.640f, 0.640f, 0.640f, 1.0f};
inline constexpr ImVec4 kPrimary{0.898f, 0.898f, 0.898f, 1.0f};
inline constexpr ImVec4 kPrimaryText{0.090f, 0.090f, 0.090f, 1.0f};
inline constexpr ImVec4 kBorder{1.0f, 1.0f, 1.0f, 0.10f};
inline constexpr ImVec4 kInputBorder{1.0f, 1.0f, 1.0f, 0.16f};
inline constexpr ImVec4 kInput{1.0f, 1.0f, 1.0f, 0.045f};
inline constexpr ImVec4 kOk{0.290f, 0.870f, 0.500f, 1.0f};
inline constexpr ImVec4 kWarn{0.980f, 0.750f, 0.240f, 1.0f};
inline constexpr ImVec4 kBad{0.990f, 0.480f, 0.470f, 1.0f};
inline constexpr ImVec4 kBlue{0.220f, 0.690f, 0.950f, 1.0f}; // the blue of the logo

struct Fonts {
    ImFont* body = nullptr;
    ImFont* strong = nullptr;
    ImFont* small = nullptr;
    ImFont* title = nullptr;
    ImFont* mono = nullptr;
    ImFont* icon = nullptr;
};

// setup loads the fonts and the style. scale enlarges everything (1.5 on a
// 150 % display), density is the number of pixels per window unit (2 on a Mac
// with a Retina display).
void setup(float scale, float density);
const Fonts& fonts();

// px converts a size of the design to the size on this display.
float px(float size);

enum class State {
    Ok,
    Info,
    Warning,
    Error,
    Busy,
    Idle,
};

ImVec4 stateColor(State state);

enum class ButtonStyle {
    Primary,
    Outline,
    Ghost,
    Destructive,
};

// ----- Text -----

void text(const std::string& value, const ImVec4& color = kText, ImFont* font = nullptr);
void wrapped(const std::string& value, const ImVec4& color = kText, ImFont* font = nullptr);
void muted(const std::string& value); // small, gray and wrapped
void gap(float height);

// ----- Icons -----

// iconAt draws a 16 px icon with its center at the given point.
void iconAt(ImDrawList* draw, const char* icon, const ImVec2& center, const ImVec4& color);
void spinnerAt(ImDrawList* draw, const ImVec2& center, float radius, const ImVec4& color);
void stateIconAt(ImDrawList* draw, State state, const ImVec2& center);

// ----- Controls -----

bool button(const char* label, const char* icon = nullptr, ButtonStyle style = ButtonStyle::Outline, bool enabled = true);
float buttonWidth(const char* label, const char* icon = nullptr);
bool iconButton(const char* id, const char* icon, const char* tooltip, bool enabled = true);
bool link(const char* label, const char* icon = nullptr);

// checkbox with a description under its label.
bool checkbox(const char* label, const char* description, bool& value, bool enabled = true);

struct Option {
    const char* label;
    const char* icon = nullptr;
};

// segmented shows all choices next to each other. Returns true on a change.
bool segmented(const char* id, std::initializer_list<Option> options, int& value);

void progress(float fraction);
void badge(const char* label, const ImVec4& color = kMuted);

// ----- Layout -----

// contentWidth is the width of the cards: the page, up to a readable limit.
float contentWidth();

// beginCard starts a box with a title and an optional button in its corner.
// Returns true when that button is clicked.
bool beginCard(const char* id, const char* title = nullptr, const char* description = nullptr, const char* action = nullptr,
               const char* actionIcon = nullptr, bool actionEnabled = true);
void endCard();
void divider(); // a line between the rows of a card

// alignRight moves the cursor so that a control of the given width ends at
// the right edge.
void alignRight(float width);

// row shows the result of a check, with an optional button on the right.
// Returns true when the button is clicked.
bool row(State state, const char* title, const std::string& detail, const char* action = nullptr,
         const char* actionIcon = nullptr, bool actionEnabled = true);

// notice is a box that needs attention: an icon, a title and a text.
void notice(State state, const std::string& title, const std::string& detail = {});

} // namespace ui
