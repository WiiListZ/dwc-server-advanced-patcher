// Everything the user sees. The first six pages are the steps of the setup,
// in order; the button at the bottom right is always the next thing to do.

#include "app.hpp"
#include "build_domain.hpp"
#include "markdown_view.hpp"
#include "version.hpp"

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace fs = std::filesystem;
using ui::ButtonStyle;
using ui::px;
using ui::State;

namespace
{

constexpr Page kSteps[] = {Page::Requirements, Page::Server, Page::Keys, Page::Build, Page::Install, Page::Gecko};
constexpr int kStepCount = 6;

std::string duration(double seconds)
{
    const int total = static_cast<int>(seconds);
    if (total < 60) return std::to_string(total) + " s";
    return std::to_string(total / 60) + " min " + std::to_string(total % 60) + " s";
}

std::string count(int number, const char* one, const char* many)
{
    return std::to_string(number) + " " + (number == 1 ? one : many);
}

// The hosts lines a computer needs to reach its own server as "localhost".
constexpr char kLocalHosts[] =
    "127.0.0.1 nas.localhost naswii.localhost gs.localhost\n"
    "127.0.0.1 gpcm.gs.localhost gpsp.gs.localhost gamestats.gs.localhost gamestats2.gs.localhost\n"
    "127.0.0.1 mariokartwii.available.gs.localhost mariokartwii.master.gs.localhost mariokartwii.ms19.gs.localhost\n"
    "127.0.0.1 mariokartwii.gamestats.gs.localhost mariokartwii.gamestats2.gs.localhost mariokartwii.sake.gs.localhost\n"
    "127.0.0.1 mariokartwii.natneg1.gs.localhost mariokartwii.natneg2.gs.localhost mariokartwii.natneg3.gs.localhost\n";

void drawLogo(ImDrawList* draw, const ImVec2& top, float size)
{
    const float unit = size / 32;
    auto point = [&](float x, float y) { return ImVec2(top.x + x * unit, top.y + y * unit); };
    draw->AddCircleFilled(point(16, 16), 16 * unit, IM_COL32(166, 224, 248, 255));
    draw->AddCircleFilled(point(16, 16), 13 * unit, IM_COL32(0, 160, 230, 255));
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    for (float radius : {4.0f, 7.2f, 10.4f}) {
        draw->PathClear();
        draw->PathArcTo(point(11, 16), radius * unit, -3.14159265f / 4, 3.14159265f / 4);
        draw->PathStroke(white, 0, 2.2f * unit);
        const float diagonal = radius * 0.70710678f;
        draw->AddCircleFilled(point(11 + diagonal, 16 - diagonal), 1.1f * unit, white);
        draw->AddCircleFilled(point(11 + diagonal, 16 + diagonal), 1.1f * unit, white);
    }
    draw->AddCircleFilled(point(11, 16), 1.9f * unit, white);
}

// clipped shortens text to a width with an ellipsis at the end.
std::string clipped(const std::string& value, ImFont* font, float width)
{
    if (font->CalcTextSizeA(font->FontSize, FLT_MAX, 0, value.c_str()).x <= width) return value;
    std::string out = value;
    while (!out.empty()) {
        do out.pop_back(); while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0xC0 - 0x40);
        const std::string shown = out + "\xe2\x80\xa6";
        if (font->CalcTextSizeA(font->FontSize, FLT_MAX, 0, shown.c_str()).x <= width) return shown;
    }
    return out;
}

// horizontalDivider and verticalDivider are the lines between panels that can
// be dragged. They return the distance they were moved.
float horizontalDivider(const char* id, float width)
{
    ImGui::InvisibleButton(id, ImVec2(width, px(9)));
    const bool active = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const ImVec2 min = ImGui::GetItemRectMin();
    const float y = min.y + px(4);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(min.x - px(9), y), ImVec2(min.x + width, y),
                                        ImGui::GetColorU32(active ? ui::kMuted : ui::kBorder), active ? px(2) : 1.0f);
    if (active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    return ImGui::IsItemActive() ? ImGui::GetIO().MouseDelta.y : 0.0f;
}

float verticalDivider(const char* id, float height)
{
    ImGui::InvisibleButton(id, ImVec2(px(9), height));
    const bool active = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const ImVec2 min = ImGui::GetItemRectMin();
    if (active) {
        const float x = min.x + px(4);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(x, min.y), ImVec2(x, min.y + height), ImGui::GetColorU32(ui::kMuted), px(2));
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    return ImGui::IsItemActive() ? ImGui::GetIO().MouseDelta.x : 0.0f;
}

// folderField is a path with a button to choose it. Returns true on a change.
bool folderField(const char* id, const char* pickerTitle, std::string& value, bool enabled = true)
{
    bool changed = false;
    ImGui::PushID(id);
    ImGui::BeginDisabled(!enabled);
    const bool browse = hasFolderPicker();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x -
                            (browse ? ui::buttonWidth("Browse", icons::kFolder) + ImGui::GetStyle().ItemSpacing.x : 0));
    changed |= ImGui::InputTextWithHint("##path", browse ? "Choose a folder" : "Type the path of the folder", &value);
    if (browse) {
        ImGui::SameLine();
        if (ui::button("Browse", icons::kFolder)) {
            if (auto chosen = pickFolder(pickerTitle, pathFromUtf8(value))) {
                value = pathToUtf8(*chosen);
                changed = true;
            }
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    return changed;
}

} // namespace

// ----- Window -----------------------------------------------------------------

void App::openPage(Page page)
{
    m_page = page;
    m_scrollToTop = true;
    changed();
}

void App::openAdjacentPage(int direction)
{
    for (int i = 0; i < kStepCount; ++i) {
        if (kSteps[i] == m_page && i + direction >= 0 && i + direction < kStepCount) {
            openPage(kSteps[i + direction]);
            return;
        }
    }
}

void App::copyText(const std::string& value)
{
    ImGui::SetClipboardText(value.c_str());
    m_copiedAt = std::chrono::steady_clock::now();
}

bool App::justCopied() const
{
    return std::chrono::steady_clock::now() - m_copiedAt < std::chrono::seconds(3);
}

void App::frame()
{
    pollCheck();
    pollSourceInstall();
    pollServerTest();
    pollUpdateCheck();
    pollProgramUpdate();
    pollTask();
    refreshStatus();
    if (!m_updateChecking && std::chrono::steady_clock::now() - m_lastUpdateCheck >= std::chrono::hours(6)) {
        startUpdateCheck();
    }
    if (m_pendingAction && !m_checking && !m_task && !m_serverTesting && (m_page != Page::Updates || !m_updateChecking)) {
        m_pendingAction = false;
        if (m_page == Page::Build && buildBlocker().empty()) {
            startBuild();
        } else if (m_page == Page::Server && domainValid()) {
            startServerTest();
        } else if (m_page == Page::Install && !m_settings.serverRemote) {
            installNow();
        } else if (m_page == Page::Updates) {
            startProgramUpdate();
        }
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::Begin("Patcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    m_sidebarWidth = std::clamp(m_sidebarWidth, 210.0f, std::max(210.0f, (available.x - px(480)) / px(1)));
    const float sidebar = px(m_sidebarWidth);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(12), px(16)));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::kCard);
    ImGui::BeginChild("sidebar", ImVec2(sidebar, available.y), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    drawSidebar();
    ImGui::EndChild();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(origin.x + sidebar, origin.y), ImVec2(origin.x + sidebar, origin.y + available.y), ImGui::GetColorU32(ui::kBorder));
    ImGui::SameLine();
    m_sidebarWidth += verticalDivider("##sidebar-divider", available.y) / px(1);
    ImGui::SameLine();

    ImGui::BeginGroup();
    const float width = available.x - sidebar - px(9);
    const bool keysTask = (m_task ? m_taskKind : m_lastTask) == TaskKind::Keys;
    const bool showOutput = m_page == (keysTask ? Page::Keys : Page::Build) && m_logOpen && !m_log.empty();
    const float footer = px(68);
    float output = 0;
    if (showOutput) {
        m_logHeight = std::clamp(m_logHeight, 120.0f, std::max(120.0f, (available.y - footer - px(200)) / px(1)));
        output = px(m_logHeight);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(19), px(24)));
    ImGui::BeginChild("page", ImVec2(width, available.y - footer - output - (showOutput ? px(9) : 0)), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(3);
    drawPage();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::EndChild();

    if (showOutput) {
        m_logHeight -= horizontalDivider("##output-divider", width) / px(1);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(19), px(4)));
        ImGui::BeginChild("output", ImVec2(width, output), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar(2);
        drawOutput(output);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::EndChild();
    }
    const ImVec2 footerTop = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(footerTop.x - px(9), footerTop.y), ImVec2(footerTop.x + width, footerTop.y), ImGui::GetColorU32(ui::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(19), px(16)));
    ImGui::BeginChild("footer", ImVec2(width, footer), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    drawFooter();
    ImGui::EndChild();
    ImGui::EndGroup();
    ImGui::End();

    if (m_settingsDirty) {
        m_settings.save(m_settingsFile);
        m_settingsDirty = false;
    }
}

void App::drawSidebar()
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ui::Fonts& fonts = ui::fonts();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, px(4)));

    const ImVec2 top = ImGui::GetCursorScreenPos();
    drawLogo(draw, ImVec2(top.x + px(6), top.y), px(34));
    draw->AddText(fonts.strong, fonts.strong->FontSize, ImVec2(top.x + px(52), top.y), ImGui::GetColorU32(ui::kText), "DWC Server Advanced");
    draw->AddText(fonts.small, fonts.small->FontSize, ImVec2(top.x + px(52), top.y + px(19)), ImGui::GetColorU32(ui::kMuted), "Client patcher");
    ImGui::Dummy(ImVec2(0, px(48)));

    struct Item {
        Page page;
        const char* label;
        std::string detail;
        State state; // Idle: not done yet
    };
    const bool building = m_task != nullptr;
    const State requirementsState = m_checking || m_sourceInstalling ? State::Busy
                                    : !m_status.repoValid || !m_requirements.checked ? State::Idle
                                    : !requirementsDone() || m_status.sourceOutdated ? State::Warning : State::Ok;
    std::string requirementsDetail = "Everything is ready";
    if (m_sourceInstalling) requirementsDetail = m_sourceUpdating ? "Updating files..." : "Downloading files...";
    else if (m_checking) requirementsDetail = "Checking...";
    else if (!m_status.repoValid) requirementsDetail = "Patcher files missing";
    else if (!requirementsDone()) requirementsDetail = "Something is missing";
    else if (m_status.sourceOutdated) requirementsDetail = "Files can be updated";

    std::string buildDetail = "Not built yet";
    State buildState = State::Idle;
    if (building) {
        char percent[32];
        std::snprintf(percent, sizeof(percent), " %d %%", static_cast<int>(progressFraction() * 100));
        buildDetail = m_taskTitle + (m_stages.empty() ? "..." : percent);
        buildState = State::Busy;
    } else if (m_lastTask == TaskKind::Build && m_lastExitCode != 0) {
        buildDetail = m_taskCancelled ? "Cancelled" : "The last build failed";
        buildState = m_taskCancelled ? State::Warning : State::Error;
    } else if (buildDone()) {
        buildDetail = count(m_status.output.payloads, "game version", "game versions");
        buildState = State::Ok;
    } else if (m_status.output.payloads > 0) {
        buildDetail = "Build again";
        buildState = State::Warning;
    }

    const bool installed = m_status.installed || (m_settings.serverRemote && m_installOk);
    const bool ready = !installed && buildDone() && (m_settings.serverRemote || m_status.serverFolder);
    const char* installDetail = m_settings.serverRemote ? installed ? "Files saved" : ready ? "Ready to save" : "Not saved yet"
                                                        : installed ? "On the server" : ready ? "Ready to install" : "Not installed yet";
    const Item items[kStepCount] = {
        {Page::Requirements, "Requirements", requirementsDetail, requirementsState},
        {Page::Server, "Server", domainValid() ? m_settings.domain : "No domain yet", domainValid() ? State::Ok : State::Idle},
        {Page::Keys, "Signing key", m_status.keys.privateKey ? "Key ready" : "Made by the first build", m_status.keys.privateKey ? State::Ok : State::Idle},
        {Page::Build, "Build", buildDetail, buildState},
        {Page::Install, "Install", installDetail, installed ? State::Ok : State::Idle},
        {Page::Gecko, "Gecko codes", m_geckoFiles.empty() ? "Made by the build" : count(static_cast<int>(m_geckoFiles.size()), "code", "codes"), !m_geckoFiles.empty() && m_status.domainProblem.empty() ? State::Ok : State::Idle},
    };

    // One button per step, with its number or the result of the step.
    auto entry = [&](const Item& item, int number, const char* icon) {
        const float height = px(54);
        const float width = ImGui::GetContentRegionAvail().x;
        const bool selected = m_page == item.page;
        ImGui::PushID(item.label);
        ImGui::PushStyleColor(ImGuiCol_Button, selected ? ui::kAccent : ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, selected ? ui::kAccent : ImVec4(1, 1, 1, 0.05f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ui::kAccent);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, px(9));
        if (ImGui::Button("##step", ImVec2(width, height))) openPage(item.page);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 center(min.x + px(24), min.y + height / 2);
        if (selected) {
            draw->AddRectFilled(ImVec2(min.x, min.y + px(15)), ImVec2(min.x + px(3), min.y + height - px(15)), ImGui::GetColorU32(ui::kBlue), px(2));
        }
        const float radius = px(13);
        if (item.state == State::Busy) {
            ui::spinnerAt(draw, center, px(9), ui::kBlue);
        } else if (item.state != State::Idle) {
            ImVec4 fill = ui::stateColor(item.state);
            draw->AddCircleFilled(center, radius, ImGui::GetColorU32(ImVec4(fill.x, fill.y, fill.z, 0.16f)));
            if (item.state == State::Ok && !icon) ui::iconAt(draw, icons::kCheck, center, fill);
            else if (icon) ui::iconAt(draw, icon, center, fill);
            else {
                const ImVec2 size = fonts.strong->CalcTextSizeA(fonts.strong->FontSize, FLT_MAX, 0, "!");
                draw->AddText(fonts.strong, fonts.strong->FontSize, ImVec2(std::round(center.x - size.x / 2), std::round(center.y - size.y / 2)), ImGui::GetColorU32(fill), "!");
            }
        } else if (icon) {
            ui::iconAt(draw, icon, center, selected ? ui::kText : ui::kMuted);
        } else {
            draw->AddCircle(center, radius, ImGui::GetColorU32(ImVec4(1, 1, 1, selected ? 0.45f : 0.22f)), 0, px(1.3f));
            const std::string digit = std::to_string(number);
            const ImVec2 size = fonts.small->CalcTextSizeA(fonts.small->FontSize, FLT_MAX, 0, digit.c_str());
            draw->AddText(fonts.small, fonts.small->FontSize, ImVec2(std::round(center.x - size.x / 2), std::round(center.y - size.y / 2)),
                          ImGui::GetColorU32(selected ? ui::kText : ui::kMuted), digit.c_str());
        }
        const float textX = min.x + px(48);
        ImFont* font = selected ? fonts.strong : fonts.body;
        draw->AddText(font, font->FontSize, ImVec2(textX, min.y + px(9)), ImGui::GetColorU32(ui::kText), item.label);
        const std::string detail = clipped(item.detail, fonts.small, width - px(56));
        const bool problem = item.state == State::Warning || item.state == State::Error;
        draw->AddText(fonts.small, fonts.small->FontSize, ImVec2(textX, min.y + px(29)), ImGui::GetColorU32(problem ? ui::stateColor(item.state) : ui::kMuted), detail.c_str());
        ImGui::PopID();
    };
    for (int i = 0; i < kStepCount; ++i) entry(items[i], i + 1, nullptr);

    // Updates are not a step, so they are at the bottom.
    const float bottom = ImGui::GetWindowHeight() - px(54) - px(16);
    ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY() + px(12), bottom));
    Item updates{Page::Updates, "Updates", std::string("Version ") + kPatcherVersion, State::Idle};
    if (m_programUpdating) {
        updates.detail = "Downloading...";
        updates.state = State::Busy;
    } else if (m_programOk) {
        updates.detail = "Restart to finish";
        updates.state = State::Info;
    } else if (m_update.available) {
        updates.detail = "Version " + m_update.release.version.substr(1) + " available";
        updates.state = State::Info;
    }
    entry(updates, 0, m_programOk ? icons::kRotateCw : m_update.available ? icons::kDownload : icons::kRefreshCw);
    ImGui::PopStyleVar();
}

void App::drawPage()
{
    if (m_scrollToTop) {
        ImGui::SetScrollY(0);
        m_scrollToTop = false;
    }
    const char* title = "";
    const char* description = "";
    switch (m_page) {
    case Page::Requirements:
        title = "Requirements";
        description = "What this computer needs to make the patches. Nothing here changes your games or your server.";
        break;
    case Page::Server:
        title = "Server";
        description = "Where your players connect. The address is written into the patches, so set it before you build.";
        break;
    case Page::Keys:
        title = "Signing key";
        description = "Your server signs the patches with this key, and games only accept patches signed with it. The first build makes it for you.";
        break;
    case Page::Build:
        title = "Build";
        description = "Makes the patches for your server. The first build of all games can take a few minutes.";
        break;
    case Page::Install:
        title = "Install";
        description = "Puts the patches on your server, where the games download them.";
        break;
    case Page::Gecko:
        title = "Gecko codes";
        description = "The last step, for you and your players: a game with this code connects to your server.";
        break;
    case Page::Updates:
        title = "Updates";
        description = "New versions of this program and of the patcher files, from GitHub.";
        break;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(10), px(4)));
    ui::text(title, ui::kText, ui::fonts().title);
    ui::wrapped(description, ui::kMuted);
    ImGui::PopStyleVar();
    ui::gap(10);

    switch (m_page) {
    case Page::Requirements:
        drawRequirements();
        break;
    case Page::Server:
        drawServer();
        break;
    case Page::Keys:
        drawKeys();
        break;
    case Page::Build:
        drawBuild();
        break;
    case Page::Install:
        drawInstall();
        break;
    case Page::Gecko:
        drawGecko();
        break;
    case Page::Updates:
        drawUpdates();
        break;
    }
}

// drawFooter has "Back" on the left and the next thing to do on the right. In
// between it says what is missing when that button cannot be used yet.
void App::drawFooter()
{
    struct Action {
        const char* label = "Continue";
        const char* icon = icons::kArrowRight;
        bool enabled = true;
        std::string hint;
        void (App::*run)() = nullptr; // empty: open the next page
    } action;
    const char* second = nullptr; // a less important button beside it
    const char* secondIcon = nullptr;
    void (App::*runSecond)() = nullptr;

    switch (m_page) {
    case Page::Requirements:
        if (m_sourceInstalling) {
            action = {"Continue", icons::kArrowRight, false, "Please wait..."};
        } else if (!m_status.repoValid) {
            action = {"Download patcher files", icons::kDownload, !m_settings.repo.empty() && !m_checking, "", nullptr};
        } else if (!requirementsDone()) {
            action = {"Continue", icons::kArrowRight, false, m_checking ? "Checking..." : "Fix what is missing above, then check again."};
        }
        break;
    case Page::Server:
        if (!domainValid()) action = {"Continue", icons::kArrowRight, false, m_settings.domain.empty() ? "Enter your domain to continue." : "The domain is not valid."};
        break;
    case Page::Keys:
        break;
    case Page::Build:
        if (m_task) {
            action = {"Cancel", icons::kCircleStop, true, "You can open other pages while this runs."};
        } else {
            const std::string blocker = buildBlocker();
            const bool failed = m_lastTask == TaskKind::Build && m_lastExitCode != 0;
            if (buildDone() && !failed) {
                second = "Build again";
                secondIcon = icons::kHammer;
                runSecond = &App::startBuild;
            } else {
                action = {"Build", icons::kHammer, blocker.empty(), blocker, &App::startBuild};
            }
        }
        break;
    case Page::Install: {
        const std::string blocker = installBlocker();
        const bool done = m_status.installed || m_installOk;
        const char* label = m_settings.serverRemote ? "Save files" : "Install";
        const char* icon = m_settings.serverRemote ? icons::kFolderOpen : icons::kHardDriveDownload;
        if (done && blocker.empty()) {
            second = m_settings.serverRemote ? "Save again" : "Install again";
            secondIcon = icon;
            runSecond = &App::installNow;
        } else {
            const bool folder = m_settings.serverRemote || !m_settings.serverDir.empty();
            action = {label, icon, blocker.empty() && folder, !blocker.empty() ? blocker : folder ? "" : "Choose the server folder.", &App::installNow};
        }
        break;
    }
    case Page::Gecko: {
        const bool matches = !m_geckoSelected.empty() && asciiLower(geckoServerDomain(m_geckoContent)) == asciiLower(m_settings.domain);
        action = {justCopied() ? "Copied" : "Copy code", justCopied() ? icons::kCheck : icons::kCopy, matches,
                  m_geckoFiles.empty() ? "" : m_geckoSelected.empty() ? "Choose a game in the list." : matches ? "" : "This code is for another domain. Build again."};
        break;
    }
    case Page::Updates:
        if (m_programOk) {
            action = {"Restart now", icons::kRotateCw, m_task == nullptr && !m_sourceInstalling, m_task ? "Wait until the build is done." : ""};
        } else if (m_programUpdating) {
            action = {"Update now", icons::kDownload, false, "Downloading the new version..."};
        } else if (m_update.available) {
            if (releaseAssetName().empty()) action = {"Open on GitHub", icons::kExternalLink, true, "There is no ready-made program for this system."};
            else action = {"Update now", icons::kDownload, m_task == nullptr && !m_sourceInstalling, m_task ? "Wait until the build is done." : "", &App::startProgramUpdate};
        } else if (m_status.repoValid && m_status.sourceOutdated) {
            action = {"Update files", icons::kDownload, !m_sourceInstalling && !m_checking && m_task == nullptr,
                      m_task ? "Wait until the build is done." : m_sourceInstalling ? "Updating the patcher files..." : "", &App::updateSource};
            second = "Check for updates";
            secondIcon = icons::kRefreshCw;
            runSecond = &App::startUpdateCheck;
        } else if (m_status.repoValid && m_settings.rebuild && !m_task) {
            action = {"Continue to Build", icons::kArrowRight, true, ""};
            second = "Check for updates";
            secondIcon = icons::kRefreshCw;
            runSecond = &App::startUpdateCheck;
        } else {
            action = {"Check for updates", icons::kRefreshCw, !m_updateChecking, m_updateChecking ? "Checking..." : "", &App::startUpdateCheck};
        }
        break;
    }

    const ImVec2 start = ImGui::GetCursorPos();
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    const bool step = m_page != Page::Updates;
    if (step && m_page != Page::Requirements) {
        if (ui::button("Back", icons::kArrowLeft, ButtonStyle::Ghost)) {
            openAdjacentPage(-1);
            return;
        }
        ImGui::SameLine();
    }
    const float hintX = ImGui::GetCursorPosX();
    const float actionWidth = ui::buttonWidth(action.label, action.icon);
    const float secondWidth = second ? ui::buttonWidth(second, secondIcon) + ImGui::GetStyle().ItemSpacing.x : 0;
    const float actionX = right - actionWidth;
    if (!action.hint.empty()) {
        const ui::Fonts& fonts = ui::fonts();
        const float space = actionX - secondWidth - hintX - px(14);
        const std::string hint = clipped(action.hint, fonts.small, space);
        const float hintWidth = fonts.small->CalcTextSizeA(fonts.small->FontSize, FLT_MAX, 0, hint.c_str()).x;
        const ImVec2 origin = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddText(fonts.small, fonts.small->FontSize,
                                            ImVec2(std::round(origin.x + actionX - secondWidth - hintWidth - px(14)),
                                                   std::round(origin.y + start.y + (px(36) - fonts.small->FontSize) / 2)),
                                            ImGui::GetColorU32(ui::kMuted), hint.c_str());
    }
    if (second) {
        ImGui::SetCursorPos(ImVec2(actionX - secondWidth, start.y));
        const bool enabled = m_page == Page::Build ? buildBlocker().empty() : m_page != Page::Updates || !m_updateChecking;
        if (ui::button(second, secondIcon, ButtonStyle::Outline, enabled)) {
            (this->*runSecond)();
        }
    }
    ImGui::SetCursorPos(ImVec2(actionX, start.y));
    const ButtonStyle look = m_page == Page::Build && m_task ? ButtonStyle::Destructive : ButtonStyle::Primary;
    if (!ui::button(action.label, action.icon, look, action.enabled)) {
        return;
    }
    if (action.run) {
        (this->*action.run)();
    } else if (m_page == Page::Requirements && !m_status.repoValid) {
        startSourceInstall(false);
    } else if (m_page == Page::Build && m_task) {
        m_taskCancelled = true;
        m_task->kill();
    } else if (m_page == Page::Gecko) {
        copyText(geckoCode());
    } else if (m_page == Page::Updates && m_programOk) {
        m_restartRequested = true;
    } else if (m_page == Page::Updates && m_update.available) {
        openUrl(m_update.release.url);
    } else if (m_page == Page::Updates) {
        openPage(Page::Build);
    } else {
        openAdjacentPage(1);
    }
}

// ----- 1. Requirements ----------------------------------------------------------

void App::drawRequirements()
{
    if (!m_sourceInstalling && !m_sourceMessage.empty()) {
        ui::notice(m_sourceOk ? State::Ok : State::Error, m_sourceOk ? "Patcher files ready" : "The patcher files could not be installed", m_sourceMessage);
    }

    ui::beginCard("folder", "Patcher files", "The folder with the source of the patches. An empty folder is fine: the files are downloaded into it.");
    if (folderField("repo", "Choose the patcher folder", m_settings.repo, !m_sourceInstalling && !m_task)) {
        m_titles.clear();
        m_sourceMessage.clear();
        markDirty();
        changed();
        if (repoValid()) startCheck();
    }
    if (m_sourceInstalling) {
        ui::row(State::Busy, m_sourceUpdating ? "Updating the patcher files..." : "Downloading the patcher files...", "This takes a few seconds.");
    } else if (!m_status.repoValid) {
        if (ui::row(State::Idle, "No patcher files here yet", "Download them with the button below, or choose the folder that has them.",
                    "Use program folder", icons::kFolder, !m_checking && !m_task)) {
            m_settings.repo = pathToUtf8(executableDir());
            markDirty();
            changed();
        }
    } else if (m_status.sourceOutdated) {
        const std::string version = m_status.sourceVersion.empty() ? "an older version" : "version " + m_status.sourceVersion;
        if (ui::row(State::Warning, "Patcher files can be updated",
                    "They are " + version + ", this program is " + kPatcherVersion + ". Your signing key and settings stay.",
                    m_status.gitClone ? "Git pull" : "Update files", m_status.gitClone ? icons::kGitBranch : icons::kDownload, !m_task && !m_checking)) {
            updateSource();
        }
    } else {
        ui::row(State::Ok, "Patcher files found", "Version " + m_status.sourceVersion + (m_status.gitClone ? ", a git clone" : ""));
    }
    if (m_status.crlf) {
        ui::divider();
        if (ui::row(State::Error, "make.sh has Windows line endings", "Git changed the file while cloning, and bash cannot run it like this.", "Fix it", icons::kWrench)) {
            fixMakeScript();
            startCheck();
        }
    }
    ui::endCard();

    if (ui::beginCard("tools", "Tools", "The programs that make the patches.", "Check again", icons::kRefreshCw, !m_checking && !m_task)) {
        startCheck();
    }

    if (m_shells.size() > 1 && m_shells.size() <= 2) {
        int selected = currentShell() == &m_shells[1] ? 1 : 0;
        if (ui::segmented("shell", {{m_shells[0].label.c_str(), icons::kSquareTerminal}, {m_shells[1].label.c_str(), icons::kSquareTerminal}}, selected)) {
            m_settings.shell = m_shells[static_cast<size_t>(selected)].label;
            m_shellsToTry = -1; // the user chose
            markDirty();
            startCheck();
        }
    }
    const Requirements& r = m_requirements;
    if (m_checking || !r.checked) {
        ui::row(State::Busy, "Checking the tools...", "");
    } else if (!r.shellOk) {
        const Shell* shell = currentShell();
        if (shell && shell->kind == ShellKind::WSL) {
            if (ui::row(State::Error, "WSL has no Linux with bash", "Install Ubuntu with the command \"wsl --install -d Ubuntu\", start it once, then check again.", "Copy command", icons::kCopy)) {
                copyText("wsl --install -d Ubuntu");
            }
        } else {
            ui::row(State::Error, "Shell", r.shellError);
        }
    } else {
        const Shell* shell = currentShell();
        const bool native = !shell || shell->kind != ShellKind::MSYS2;
        ui::row(State::Ok, "Shell", shell ? shell->label : "bash");
        ui::divider();
        if (r.devkitPPC.empty()) {
            if (ui::row(State::Error, "devkitPPC", "The compiler for Wii code is missing. Install devkitPPC from devkitPro, then check again.", "Open guide", icons::kExternalLink)) {
                openUrl("https://devkitpro.org/wiki/Getting_Started");
            }
        } else {
            ui::row(State::Ok, "devkitPPC", "The compiler for Wii code: " + r.gcc);
        }
        ui::divider();
        if (r.pythonOk) {
            ui::row(State::Ok, "Python 3.11 or newer", r.python);
        } else if (ui::row(State::Error, "Python 3.11 or newer", r.python.empty() ? "Python is missing." : "Found " + r.python + ", which is too old.", "Copy command", icons::kCopy)) {
            copyText(native ? "sudo apt install python3" : "pacman -S python");
        }
        ui::divider();
        if (!r.cryptography.empty()) {
            ui::row(State::Ok, "Python module \"cryptography\"", "Version " + r.cryptography + ", makes the signing key");
        } else if (ui::row(State::Error, "Python module \"cryptography\"", "The module is missing. It makes the signing key.", "Copy command", icons::kCopy)) {
            copyText(native ? "sudo apt install python3-cryptography" : "pacman -S python-cryptography");
        }
    }
    if (justCopied()) ui::text("Copied. Paste it into the shell, then check again.", ui::kOk, ui::fonts().small);
    ui::endCard();
}

// ----- 2. Server ----------------------------------------------------------------

void App::drawServer()
{
    ui::beginCard("address", "Domain", "The name of your server, without http://. Its DNS records have to point to the server.");
    const float testWidth = ui::buttonWidth("Test connection", icons::kNetwork);
    ImGui::BeginDisabled(m_serverTesting);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - testWidth - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::InputTextWithHint("##domain", "wfc.example.com", &m_settings.domain, ImGuiInputTextFlags_CharsNoBlank)) {
        markDirty();
        changed();
        m_serverTest.clear();
        m_installOk = false;
        m_installMessage.clear();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ui::button("Test connection", icons::kNetwork, ButtonStyle::Outline, domainValid() && !m_task && !m_serverTesting)) {
        startServerTest();
    }
    const std::string& domain = m_settings.domain;
    const bool address = domainValid() && std::all_of(domain.begin(), domain.end(), [](unsigned char c) { return std::isdigit(c) || c == '.'; });
    if (!domain.empty() && !domainValid()) {
        ui::wrapped("Use only letters, digits, dots and hyphens.", ui::kBad, ui::fonts().small);
    } else if (domainValid()) {
        ui::muted("Games will connect to nas." + domain + ", gpcm.gs." + domain + " and other names under it.");
    }
    if (address) {
        ui::divider();
        ui::row(State::Warning, "This is an IP address", "The games would look for nas." + domain + ", which does not exist. Use a name that points to the IP instead.");
    } else if (domain == "localhost") {
        ui::divider();
        if (ui::row(State::Warning, "Only for this computer", "Games on other devices cannot reach \"localhost\". On this one, paste these entries into the hosts file with administrator rights.",
                    justCopied() ? "Copied" : "Copy hosts entries", icons::kCopy)) {
            copyText(kLocalHosts);
        }
    }
    if (m_serverTesting) {
        ui::divider();
        ui::row(State::Busy, "Testing the connection...", "");
    }
    for (const Check& check : m_serverTest) {
        ui::divider();
        ui::row(check.state, check.title.c_str(), check.detail);
    }
    ui::endCard();

    ui::beginCard("location", "Where does the server run?");
    int remote = m_settings.serverRemote ? 1 : 0;
    if (ui::segmented("remote", {{"This computer", icons::kLaptop}, {"Another computer", icons::kGlobe}}, remote)) {
        m_settings.serverRemote = remote == 1;
        m_installOk = false;
        m_installMessage.clear();
        markDirty();
        changed();
    }
    if (m_settings.serverRemote) {
        ui::muted("The Install step saves a folder with the finished files. You upload it in the panel of your server, under Server > Files.");
    } else {
        ui::muted("The folder of the server, with config.yml in it. The Install step copies the patches into it.");
        if (folderField("server", "Choose the server folder", m_settings.serverDir)) {
            markDirty();
            changed();
        }
        if (!m_settings.serverDir.empty()) {
            if (m_status.serverFolder) ui::row(State::Ok, "Server folder found", "config.yml is there");
            else ui::row(State::Warning, "No config.yml in this folder", "Is it the right folder? The panel shows it under Server > Files.");
        }
    }
    ui::endCard();
    ui::muted("HTTPS certificates are made by the server itself: Panel > Server > Settings > HTTPS.");
}

// ----- 3. Signing key -----------------------------------------------------------

void App::drawKeys()
{
    const KeyStatus& keys = m_status.keys;
    if (keys.privateKey) {
        ui::notice(State::Warning, "Keep this key to yourself",
                   "Anyone who has misc/private-key-OUT.pem or dist/private-key.pem can run code on the consoles of your players. Make a backup, but never publish them. Git ignores both files.");
    }
    ui::beginCard("status", "Status");
    if (m_task && m_taskKind == TaskKind::Keys) {
        ui::row(State::Busy, "Making the key...", "");
    } else if (!keys.privateKey) {
        if (ui::row(State::Idle, "No key yet", "You do not have to do anything: the first build makes one. You can also make it now.",
                    "Make it now", icons::kKeyRound, m_task == nullptr && requirementsDone())) {
            if (startTask(TaskKind::Keys, "Making the key", "bash ./make.sh --keys")) m_logOpen = false;
        }
    } else {
        ui::row(State::Ok, "Private key", "misc/private-key-OUT.pem");
        ui::divider();
        if (keys.publicKeyMatches) {
            ui::row(State::Ok, "Public key in the patches", "It belongs to the private key.");
        } else {
            ui::row(State::Error, "Public key in the patches", "include/wwfcPayloadPublicKey.hpp is from another key, so games would refuse the patches. Copy misc/wwfcPayloadPublicKey-OUT.hpp there, or make a new key.");
        }
        if (keys.distKey) {
            ui::divider();
            if (keys.distMatches && m_settings.rebuild) ui::row(State::Warning, "Key of the last build", "The key or the patcher files changed. Build again before you install.");
            else if (keys.distMatches) ui::row(State::Ok, "Key of the last build", "It is the same key.");
            else ui::row(State::Error, "Key of the last build", "The last build used another key. Build again before you install.");
        }
    }
    ui::endCard();

    if (keys.privateKey) {
        ui::beginCard("replace", "Replace the key", "Only needed when someone else got hold of it. Everything has to be built and installed again.");
        if (ui::button("Make a new key...", icons::kRotateCw, ButtonStyle::Destructive, m_task == nullptr && requirementsDone())) {
            m_confirmKeys = true;
            ImGui::OpenPopup("Replace the key?");
        }
        if (!requirementsDone()) ui::muted("The tools of the Requirements step are needed for this.");
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(px(460), 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(10));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        const bool confirming = ImGui::BeginPopupModal("Replace the key?", &m_confirmKeys, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
        ImGui::PopStyleVar(2);
        if (confirming) {
            ui::text("Replace the key?", ui::kText, ui::fonts().strong);
            ui::wrapped("The patches on your server stop working until you build and install them again. The old key is deleted.", ui::kMuted);
            ui::gap(4);
            ui::alignRight(ui::buttonWidth("Cancel") + ui::buttonWidth("Replace the key", icons::kRotateCw) + ImGui::GetStyle().ItemSpacing.x);
            if (ui::button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                m_confirmKeys = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ui::button("Replace the key", icons::kRotateCw, ButtonStyle::Destructive)) {
                if (startTask(TaskKind::Keys, "Making the key", "bash ./make.sh --keys")) {
                    m_logOpen = false;
                    if (m_status.output.payloads > 0) {
                        m_settings.rebuild = true;
                        markDirty();
                    }
                }
                m_confirmKeys = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ui::endCard();
    }
    if (m_lastTask == TaskKind::Keys && !m_task && m_lastExitCode != 0) {
        ui::notice(State::Error, "The key could not be made", "The output below shows the reason.");
    }
}

// ----- 4. Build -----------------------------------------------------------------

void App::drawBuildProgress()
{
    const float fraction = progressFraction();
    ui::beginCard("progress", (m_taskTitle + "...").c_str());
    ImGui::SameLine();
    const std::string time = (m_stages.empty() ? "" : std::to_string(static_cast<int>(fraction * 100)) + " %   ") + duration(m_taskSeconds);
    ui::alignRight(ImGui::CalcTextSize(time.c_str()).x);
    ui::text(time, ui::kMuted);
    if (!m_stages.empty()) ui::progress(fraction);
    ui::gap(2);
    for (size_t i = 0; i < m_stages.size(); ++i) {
        const Stage& stage = m_stages[i];
        const int index = static_cast<int>(i);
        const State state = index < m_stage ? State::Ok : index == m_stage ? State::Busy : State::Idle;
        std::string detail;
        if (stage.total > 0 && index <= m_stage) {
            detail = std::to_string(index < m_stage ? stage.total : stage.done) + " of " + std::to_string(stage.total);
        }
        if (i > 0) ui::divider();
        ui::row(state, stage.title.c_str(), detail);
    }
    if (m_stages.empty()) ui::row(State::Busy, m_taskTitle.c_str(), "");
    if (!m_logOpen && ui::link("Show output", icons::kSquareTerminal)) m_logOpen = true;
    ui::endCard();
}

void App::drawBuild()
{
    if (m_task) {
        drawBuildProgress();
        return;
    }
    if (m_lastTask == TaskKind::Build) {
        if (m_lastExitCode == 0) {
            ui::notice(State::Ok, "The build is finished",
                       "It took " + duration(m_taskSeconds) + ". Continue to put the patches on your server.");
        } else if (m_taskCancelled) {
            ui::notice(State::Warning, "The build was cancelled", "Start it again when you are ready.");
        } else {
            ui::notice(State::Error, "The build failed",
                       m_firstError.empty() ? "The output shows the reason, mostly in the last red lines." : m_firstError);
        }
    } else if (!m_status.domainProblem.empty()) {
        ui::notice(State::Warning, "The domain changed", m_status.domainProblem + " The next build starts from scratch and keeps your signing key.");
    } else if (m_settings.rebuild) {
        ui::notice(State::Warning, "Build again", "The patcher files or the key changed after the last build. The next build starts from scratch.");
    } else if (buildDone()) {
        ui::notice(State::Ok, "The patches are built", count(m_status.output.payloads, "game version", "game versions") + " for " + m_settings.domain +
                                                           ". Build again only when you change something.");
    }
    if (!m_logOpen && !m_log.empty() && ui::link("Show output", icons::kSquareTerminal)) m_logOpen = true;

    bool settingsChanged = false;
    ui::beginCard("games", "Games");
    int games = m_customGames ? 2 : m_settings.gameFilter == "RMC" ? 1 : 0;
    if (ui::segmented("games", {{"All games", icons::kGamepad2}, {"Mario Kart Wii"}, {"Other..."}}, games)) {
        m_customGames = games == 2;
        m_settings.gameFilter = games == 1 ? "RMC" : "";
        settingsChanged = true;
    }
    if (m_customGames) {
        ImGui::SetNextItemWidth(px(260));
        settingsChanged |= ImGui::InputTextWithHint("##filter", "First letters of the ID, e.g. RSB", &m_settings.gameFilter,
                                                    ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
    }
    const int matching = matchingTitles();
    if (matching > 0) ui::muted(count(matching, "game version", "game versions") + ", counting every region and revision");
    else if (!m_titles.empty()) ui::wrapped("No game ID starts with these letters.", ui::kWarn, ui::fonts().small);
    ui::endCard();

    ui::beginCard("parts", "What to build", "Keep everything selected if you are not sure.");
    settingsChanged |= ui::checkbox("Game payloads", "The changes for each game, which it downloads from your server (stage 2)", m_settings.buildPayload);
    settingsChanged |= ui::checkbox("Loader", "The small program that downloads and checks the payload (stage 1)", m_settings.buildStage1);
    settingsChanged |= ui::checkbox("Gecko codes", "The codes you and your players add to the games (stage 0)", m_settings.buildPatch);
    settingsChanged |= ui::checkbox("Mario Kart Wii SBCM", "Optional: only for patching Mario Kart Wii during matchmaking", m_settings.buildExploit);
    ui::endCard();

    ui::beginCard("options", "Options");
    settingsChanged |= ui::checkbox("Start from scratch", "Deletes the old build first. Only needed when something looks wrong", m_settings.clean);
    ImGui::AlignTextToFramePadding();
    ui::text("Parallel jobs");
    ImGui::SameLine(px(140));
    ImGui::SetNextItemWidth(px(240));
    settingsChanged |= ImGui::SliderInt("##jobs", &m_settings.jobs, 1, 32);
    ui::muted("More jobs build faster and use more of the processor.");
    ui::divider();
    const std::string command = buildCommand();
    ui::text("Command", ui::kMuted, ui::fonts().small);
    ImGui::SameLine();
    ui::alignRight(px(30));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - px(6));
    if (ui::iconButton("command", justCopied() ? icons::kCheck : icons::kCopy, "Copy the command")) copyText(command);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - px(8));
    ui::wrapped(command, ui::kMuted, ui::fonts().mono);
    if (m_status.output.payloads > 0 || m_status.output.stage1) {
        ui::divider();
        if (ui::row(State::Idle, "Delete the build", "Removes the files made by the last build. The signing key stays.", "Delete", icons::kTrash2, requirementsDone())) {
            if (startTask(TaskKind::Clean, "Deleting the build", "bash ./make.sh --clean")) m_logOpen = false;
        }
    }
    ui::endCard();
    if (settingsChanged) {
        markDirty();
        changed();
    }
}

// ----- 5. Install ---------------------------------------------------------------

void App::drawInstall()
{
    const BuildOutput& output = m_status.output;
    const KeyStatus& keys = m_status.keys;
    if (!m_installMessage.empty()) {
        if (!m_installOk) {
            ui::notice(State::Error, "The patches were not installed", m_installMessage);
        } else if (m_settings.serverRemote) {
            ui::notice(State::Ok, "The files are ready to upload",
                       m_installMessage + " In the panel of your server, open Server > Files and upload the content of this folder into payload/. Delete your copy afterwards: it contains the signing key.");
        } else {
            ui::notice(State::Ok, "The patches are on your server", m_installMessage + " The server does not need a restart.");
        }
    } else if (m_status.installed && installBlocker().empty()) {
        ui::notice(State::Ok, "The patches are on your server", "The server already has this build.");
    }

    ui::beginCard("ready", m_status.installed ? "What is installed" : "What will be installed");
    auto check = [](bool ok, const char* title, const std::string& good, const std::string& bad) {
        ui::row(ok ? State::Ok : State::Error, title, ok ? good : bad);
    };
    check(output.stage1, "Loader", "dist/stage1.bin", "Missing: build it first.");
    ui::divider();
    check(output.payloads > 0, "Game payloads", count(output.payloads, "game version", "game versions"), "Missing: build them first.");
    ui::divider();
    check(output.key && keys.distMatches, "Signing key", "The server signs the payloads with it.", "Missing or from another build: build again.");
    ui::divider();
    check(m_status.domainProblem.empty() && domainValid(), "Domain", m_settings.domain,
          domainValid() ? m_status.domainProblem + " Build again." : "Enter it in the Server step.");
    ui::divider();
    ui::row(output.sbcm > 0 ? State::Ok : State::Idle, "Mario Kart Wii SBCM", output.sbcm > 0 ? count(output.sbcm, "file", "files") : "Optional, not built");
    ui::endCard();

    if (m_settings.serverRemote) {
        ui::beginCard("destination", "Destination");
        if (m_installOk) {
            if (ui::row(State::Ok, "Saved, ready to upload", pathToUtf8(m_uploadFolder / "payload"), "Open", icons::kFolderOpen)) {
                openInFileManager(m_uploadFolder / "payload");
            }
        } else {
            ui::row(State::Info, "The server runs on another computer",
                    "\"Save files\" makes a folder named payload with everything the server needs. Upload its content in the panel, under Server > Files, into payload/.");
        }
        ui::endCard();
    } else {
        ui::beginCard("destination", "Destination", m_settings.serverDir.empty() ? "Choose the folder of your server, the one with config.yml. If it runs on another computer, change that in the Server step." : nullptr);
        if (m_settings.serverDir.empty()) {
            if (folderField("server", "Choose the server folder", m_settings.serverDir)) {
                markDirty();
                changed();
            }
        } else {
            const fs::path payload = pathFromUtf8(m_settings.serverDir) / "payload";
            std::error_code error;
            const bool exists = fs::is_directory(payload, error);
            if (ui::row(m_status.serverFolder ? State::Ok : State::Warning,
                        m_status.serverFolder ? "The payload folder of your server" : "There is no config.yml in the server folder. Is it the right one?",
                        pathToUtf8(payload),
                        exists ? "Open" : nullptr, icons::kFolderOpen)) {
                openInFileManager(payload);
            }
        }
        ui::endCard();
    }
    ui::muted("In the panel, leave Server > Settings > Network > payloadServerAddress empty. Then your server gives out these files itself.");
}

// ----- 6. Gecko codes -----------------------------------------------------------

std::string App::geckoCode() const
{
    return m_geckoContent;
}

void App::selectGecko(const std::string& name)
{
    m_geckoSelected = name;
    m_geckoContent = readFile(repoPath() / "patch" / "build" / pathFromUtf8(name + ".txt")).value_or("");
}

void App::drawGecko()
{
    const ui::Fonts& fonts = ui::fonts();
    if (m_geckoFiles.empty()) {
        ui::notice(State::Idle, "No codes yet", "The Build step makes them. Keep \"Gecko codes\" selected there.");
        return;
    }
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float height = std::max(px(220), available.y);
    m_geckoWidth = std::clamp(m_geckoWidth, 210.0f, std::max(210.0f, (available.x - px(300)) / px(1)));
    const float listWidth = px(m_geckoWidth);

    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(listWidth);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(36), px(9)));
    ImGui::InputTextWithHint("##geckofilter", "Search a game, region or ID", &m_geckoFilter);
    ImGui::PopStyleVar();
    const ImVec2 field = ImGui::GetItemRectMin();
    ui::iconAt(ImGui::GetWindowDrawList(), icons::kSearch, ImVec2(field.x + px(18), (field.y + ImGui::GetItemRectMax().y) / 2), ui::kMuted);

    std::vector<const std::string*> shown;
    const std::string filter = asciiLower(m_geckoFilter);
    for (const std::string& name : m_geckoFiles) {
        if (filter.empty() || asciiLower(gameTitle(name) + " " + name + " " + regionName(name)).find(filter) != std::string::npos) {
            shown.push_back(&name);
        }
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::kCard);
    ImGui::BeginChild("geckolist", ImVec2(listWidth, height - (ImGui::GetCursorScreenPos().y - field.y)), ImGuiChildFlags_Borders);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, px(2)));
    if (shown.empty()) {
        ui::gap(4);
        ui::muted("No game matches your search.");
    }
    const float rowHeight = px(50);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(shown.size()), rowHeight + px(2));
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const std::string& name = *shown[static_cast<size_t>(i)];
            const std::string title = gameTitle(name);
            const bool selected = m_geckoSelected == name;
            const float width = ImGui::GetContentRegionAvail().x;
            ImGui::PushStyleColor(ImGuiCol_Button, selected ? ui::kAccent : ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, selected ? ui::kAccent : ImVec4(1, 1, 1, 0.05f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
            if (ImGui::Button(("##" + name).c_str(), ImVec2(width, rowHeight))) selectGecko(name);
            ImGui::PopStyleColor(3);
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const ImVec2 min = ImGui::GetItemRectMin();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (selected) draw->AddRectFilled(ImVec2(min.x, min.y + px(13)), ImVec2(min.x + px(3), min.y + rowHeight - px(13)), ImGui::GetColorU32(ui::kBlue), px(2));
            const std::string label = clipped(title.empty() ? "Unknown game" : title, fonts.body, width - px(24));
            draw->AddText(fonts.body, fonts.body->FontSize, ImVec2(min.x + px(12), min.y + px(7)), ImGui::GetColorU32(ui::kText), label.c_str());
            const std::string region = regionName(name);
            const std::string detail = (region.empty() ? "" : region + "  \xc2\xb7  ") + name;
            draw->AddText(fonts.small, fonts.small->FontSize, ImVec2(min.x + px(12), min.y + px(27)), ImGui::GetColorU32(ui::kMuted), detail.c_str());
        }
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::EndGroup();

    ImGui::SameLine(0, 0);
    m_geckoWidth += verticalDivider("##gecko-divider", height) / px(1);
    ImGui::SameLine(0, 0);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::kCard);
    ImGui::BeginChild("geckocode", ImVec2(0, height), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    if (m_geckoSelected.empty()) {
        ui::text("Choose a game", ui::kText, fonts.strong);
        ui::wrapped("Take the region that matches your copy of the game. The ID is on the disc and in the game list of Dolphin.", ui::kMuted);
    } else {
        const std::string title = gameTitle(m_geckoSelected);
        const std::string domain = geckoServerDomain(m_geckoContent);
        ui::wrapped(title.empty() ? "Unknown game" : title, ui::kText, fonts.title);
        if (*regionName(m_geckoSelected)) {
            ui::badge(regionName(m_geckoSelected));
            ImGui::SameLine();
        }
        ui::badge(m_geckoSelected.c_str());
        if (!domain.empty()) {
            ImGui::SameLine();
            ui::badge(domain.c_str(), asciiLower(domain) == asciiLower(m_settings.domain) ? ui::kOk : ui::kWarn);
        }
        ui::gap(2);
        ui::text("In Dolphin", ui::kText, fonts.strong);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(8), px(5)));
        const char* steps[] = {"Right-click the game and open Properties, then Gecko Codes.",
                               "Click Add New Code, paste the code and save.",
                               "Tick the code. Delete the one from an older build, if there is one."};
        for (int i = 0; i < 3; ++i) {
            ui::text(std::to_string(i + 1) + ".", ui::kMuted);
            ImGui::SameLine(px(38));
            ui::wrapped(steps[i], ui::kMuted);
        }
        ImGui::PopStyleVar();
        ui::gap(2);
        ImGui::PushFont(fonts.mono);
        const float codeHeight = std::max(px(120), ImGui::GetContentRegionAvail().y);
        ImGui::InputTextMultiline("##code", &m_geckoContent, ImVec2(-1, codeHeight), ImGuiInputTextFlags_ReadOnly);
        ImGui::PopFont();
    }
    ImGui::EndChild();
}

// ----- Updates ------------------------------------------------------------------

void App::drawUpdates()
{
    if (!m_programMessage.empty()) {
        ui::notice(m_programOk ? State::Ok : State::Error, m_programOk ? "Almost done" : "The update was not installed", m_programMessage);
    }
    if (!m_sourceInstalling && !m_sourceMessage.empty()) {
        ui::notice(m_sourceOk ? State::Ok : State::Error, m_sourceOk ? "Patcher files ready" : "The patcher files could not be updated",
                   m_sourceMessage + (m_sourceOk && m_settings.rebuild ? " Now build and install the patches again." : ""));
    }

    ui::beginCard("versions", "Versions");
    const std::string current = std::string("Version ") + kPatcherVersion;
    if (m_programUpdating) ui::row(State::Busy, "This program", "Downloading version " + m_update.release.version.substr(1) + "...");
    else if (m_programOk) ui::row(State::Ok, "This program", "Version " + m_update.release.version.substr(1) + " is installed and starts after a restart.");
    else if (m_updateChecking) ui::row(State::Busy, "This program", current + ". Checking for updates...");
    else if (m_update.available) ui::row(State::Info, "This program", "Version " + m_update.release.version.substr(1) + " is available. You have " + kPatcherVersion + ".");
    else if (m_update.ok) ui::row(State::Ok, "This program", current + ", the newest one.");
    else ui::row(State::Warning, "This program", current + ". " + m_update.error);
    ui::divider();
    if (m_sourceInstalling) {
        ui::row(State::Busy, "Patcher files", "Working...");
    } else if (!m_status.repoValid) {
        ui::row(State::Idle, "Patcher files", "Not downloaded yet. The Requirements step does it.");
    } else if (m_status.sourceOutdated) {
        const std::string version = m_status.sourceVersion.empty() ? "An older version" : "Version " + m_status.sourceVersion;
        ui::row(State::Warning, "Patcher files", version + ". Update them to " + kPatcherVersion + ", then build and install again." +
                                                     (m_status.gitClone ? " This runs \"git pull\" in the folder." : ""));
    } else {
        ui::row(State::Ok, "Patcher files", "Version " + m_status.sourceVersion);
    }
    ui::endCard();

    if (!m_update.release.version.empty()) {
        if (ui::beginCard("notes", ("What is new in version " + m_update.release.version.substr(1)).c_str(), m_update.release.date.empty() ? nullptr : m_update.release.date.c_str(),
                          "GitHub", icons::kExternalLink)) {
            openUrl(m_update.release.url);
        }
        ui::divider();
        if (m_releaseNotes.empty()) ui::muted("This release has no notes.");
        else drawMarkdown(m_releaseNotes);
        ui::gap(4);
        ui::endCard();
    }
}

// ----- Output of make.sh --------------------------------------------------------

void App::drawOutput(float)
{
    ui::text("Output", ui::kText, ui::fonts().strong);
    ImGui::SameLine();
    ui::alignRight(2 * px(30) + ImGui::GetStyle().ItemSpacing.x);
    const float top = ImGui::GetCursorPosY() - px(6);
    ImGui::SetCursorPosY(top);
    if (ui::iconButton("copy-output", justCopied() ? icons::kCheck : icons::kCopy, "Copy the output")) {
        std::string all;
        for (const std::string& line : m_log) all += line + "\n";
        copyText(all);
    }
    ImGui::SameLine();
    ImGui::SetCursorPosY(top);
    if (ui::iconButton("hide-output", icons::kX, "Hide the output")) m_logOpen = false;

    ImGui::BeginChild("loglines", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(8), px(4)));
    ImGui::PushFont(ui::fonts().mono);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(m_log.size()));
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const std::string& line = m_log[static_cast<size_t>(i)];
            const std::string lower = asciiLower(line);
            const bool error = lower.find("error") != std::string::npos || lower.find("failed") != std::string::npos ||
                               lower.find("traceback") != std::string::npos;
            const bool command = line.rfind("$ ", 0) == 0;
            ImGui::PushStyleColor(ImGuiCol_Text, error ? ui::kBad : command ? ui::kBlue : ui::kMuted);
            ImGui::TextUnformatted(line.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    if (m_logFollow && m_logScrollPending) {
        ImGui::SetScrollHereY(1.0f);
        m_logScrollPending = false;
    }
    if (ImGui::GetScrollY() < ImGui::GetScrollMaxY() - 4 && ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0) {
        m_logFollow = false;
    } else if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4) {
        m_logFollow = true;
    }
    ImGui::EndChild();
}
