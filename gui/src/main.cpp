// dwc-server-advanced patcher GUI: sets up and runs the patcher build
// (make.sh) and installs the result into a dwc-server-advanced server.

#include "app.hpp"
#include "logo_pixels.hpp"
#include "platform.hpp"
#include "ui.hpp"

#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "imgui.h"

#include <GLFW/glfw3.h>

#ifndef GL_BGR_EXT
#  define GL_BGR_EXT 0x80E0
#endif
#ifndef GL_PACK_ALIGNMENT
#  define GL_PACK_ALIGNMENT 0x0D05
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{

constexpr float kWidth = 1180;
constexpr float kHeight = 780;

void glfwError(int code, const char* description)
{
    std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
}

} // namespace

// writeScreenshot saves the window as a 24-bit BMP (used by --screenshot).
static bool writeScreenshot(const std::string& file, int width, int height)
{
    int stride = (width * 3 + 3) & ~3;
    std::vector<unsigned char> pixels(static_cast<size_t>(stride) * height);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_BGR_EXT, GL_UNSIGNED_BYTE, pixels.data());
    FILE* out = std::fopen(file.c_str(), "wb");
    if (!out) {
        return false;
    }
    unsigned int dataSize = static_cast<unsigned int>(pixels.size());
    unsigned char header[54] = {'B', 'M'};
    auto put32 = [&](int offset, unsigned int value) {
        for (int i = 0; i < 4; ++i) header[offset + i] = static_cast<unsigned char>(value >> (8 * i));
    };
    put32(2, 54 + dataSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, static_cast<unsigned int>(width));
    put32(22, static_cast<unsigned int>(height));
    header[26] = 1;
    header[28] = 24;
    put32(34, dataSize);
    std::fwrite(header, 1, sizeof(header), out);
    std::fwrite(pixels.data(), 1, pixels.size(), out);
    std::fclose(out);
    return true;
}

int main(int argc, char** argv)
{
    // --screenshot <file.bmp> [--page <name>] renders one page into a file,
    // without showing the window, for the documentation.
    // --run starts the page's main action (build, server test,
    // install, update).
    // --scale <number> replaces the display's own scale.
    std::string screenshot, page;
    bool run = false;
    float forcedScale = 0;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--screenshot" && i + 1 < argc) screenshot = argv[++i];
        else if (arg == "--page" && i + 1 < argc) page = argv[++i];
        else if (arg == "--scale" && i + 1 < argc) forcedScale = std::clamp(static_cast<float>(std::atof(argv[++i])), 0.75f, 4.0f);
        else if (arg == "--run") run = true;
    }

    glfwSetErrorCallback(glfwError);
    if (!glfwInit()) {
        return 1;
    }

#ifdef __APPLE__
    const char* glslVersion = "#version 150";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#else
    const char* glslVersion = "#version 130";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif

    if (!screenshot.empty()) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    // Windows and X11 measure windows in pixels, so a display at 150 % needs a
    // larger window and larger text. macOS and Wayland do this themselves and
    // only need sharper text (density).
    const float forced = !screenshot.empty() && forcedScale == 0 ? 1.0f : forcedScale;
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE);
    const float firstScale = forced > 0 ? forced : 1.0f;
    GLFWwindow* window = glfwCreateWindow(static_cast<int>(kWidth * firstScale), static_cast<int>(kHeight * firstScale),
                                          "DWC Server Advanced - Client patcher", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    float contentScale = 1, ignoredScale = 1;
    glfwGetWindowContentScale(window, &contentScale, &ignoredScale);
    int windowWidth = 0, framebufferWidth = 0, ignoredHeight = 0;
    glfwGetWindowSize(window, &windowWidth, &ignoredHeight);
    glfwGetFramebufferSize(window, &framebufferWidth, &ignoredHeight);
    const float density = windowWidth > 0 && framebufferWidth > 0
                              ? static_cast<float>(framebufferWidth) / static_cast<float>(windowWidth) : 1.0f;
    const float scale = forced > 0 ? forced : std::max(0.75f, contentScale / density);
    if (screenshot.empty()) {
        // Never larger than the screen.
        int areaX = 0, areaY = 0, areaWidth = 0, areaHeight = 0;
        if (GLFWmonitor* monitor = glfwGetPrimaryMonitor()) {
            glfwGetMonitorWorkarea(monitor, &areaX, &areaY, &areaWidth, &areaHeight);
        }
        int width = static_cast<int>(kWidth * scale);
        int height = static_cast<int>(kHeight * scale);
        if (areaWidth > 0) width = std::min(width, static_cast<int>(areaWidth * 0.95f));
        if (areaHeight > 0) height = std::min(height, static_cast<int>(areaHeight * 0.90f));
        glfwSetWindowSizeLimits(window, std::min(width, static_cast<int>(860 * scale)), std::min(height, static_cast<int>(560 * scale)),
                                GLFW_DONT_CARE, GLFW_DONT_CARE);
        glfwSetWindowSize(window, width, height);
        if (areaWidth > 0 && glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) {
            glfwSetWindowPos(window, areaX + (areaWidth - width) / 2, areaY + (areaHeight - height) / 2);
        }
    }
#ifndef __APPLE__
    GLFWimage icon{32, 32, const_cast<unsigned char*>(kLogoPixels)};
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) {
        glfwSetWindowIcon(window, 1, &icon);
    }
#endif
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ui::setup(scale, density);

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(glslVersion);

    std::filesystem::path restart;
    {
        App app;
        if (!page.empty()) {
            app.showPage(page);
        }
        if (run) {
            app.runAction();
        }
        int frames = 0;
        int idleFrames = 0;

        while (!glfwWindowShouldClose(window)) {
            // Wake up regularly so build output keeps flowing while idle, and
            // more often while something on the page moves.
            glfwWaitEventsTimeout(app.busy() ? 1.0 / 30 : 0.1);
            ++frames;
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();

            app.frame();

            ImGui::Render();
            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);
            glViewport(0, 0, width, height);
            glClearColor(ui::kBackground.x, ui::kBackground.y, ui::kBackground.z, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            // Wait a few idle frames so scrolling and layout settle.
            idleFrames = app.busy() ? 0 : idleFrames + 1;
            if (!screenshot.empty() && frames > 20 && (idleFrames > 5 || (!run && frames > 600))) {
                writeScreenshot(screenshot, width, height);
                break;
            }
            glfwSwapBuffers(window);
            if (app.restartRequested()) {
                restart = app.programPath();
                break;
            }
        }
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    // After an update: the settings are saved, so the new program can start.
    if (!restart.empty() && !startProgram(restart, {"--page", "updates"})) {
        return 1;
    }
    return 0;
}
