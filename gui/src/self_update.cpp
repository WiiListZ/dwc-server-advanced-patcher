#include "self_update.hpp"

#include "platform.hpp"
#include "process.hpp"
#include "sha256.hpp"
#include "update_checker.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

// A test build can take the files from a local folder instead.
#ifndef PATCHER_DOWNLOADS
#  define PATCHER_DOWNLOADS "https://github.com/WiiListZ/dwc-server-advanced-patcher/releases/download/"
#endif

namespace
{

fs::path withSuffix(const fs::path& path, const char* suffix)
{
    fs::path out = path;
    out += suffix;
    return out;
}

struct TemporaryFile {
    fs::path path;
    ~TemporaryFile()
    {
        std::error_code ignored;
        fs::remove(path, ignored);
    }
};

CaptureResult download(const std::string& url, const fs::path& file)
{
#ifdef _WIN32
    const char* curl = "curl.exe";
#else
    const char* curl = "curl";
#endif
    return runCapture({curl, "--fail", "--location", "--silent", "--show-error", "--retry", "2", "--connect-timeout", "15",
                       "--max-time", "300", "--header", "User-Agent: dwc-server-advanced-patcher",
                       "--output", pathToUtf8(file), url}, file.parent_path());
}

} // namespace

std::string releaseAssetName()
{
#if defined(_WIN32)
    return "dwc-patcher-gui_windows_x64.exe"; // also runs on Windows for Arm
#elif defined(__APPLE__) && defined(__aarch64__)
    return "dwc-patcher-gui_macos_arm64";
#elif defined(__linux__) && defined(__x86_64__)
    return "dwc-patcher-gui_linux_x86_64";
#else
    return {};
#endif
}

std::optional<std::string> checksumFor(const std::string& checksums, const std::string& name)
{
    std::istringstream lines(checksums);
    std::string hash, file;
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        if (!(words >> hash >> file)) continue;
        if (!file.empty() && file.front() == '*') file.erase(0, 1);
        if (file != name || hash.size() != 64) continue;
        if (!std::all_of(hash.begin(), hash.end(), [](unsigned char c) { return std::isxdigit(c); })) continue;
        std::transform(hash.begin(), hash.end(), hash.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return hash;
    }
    return std::nullopt;
}

SelfUpdateResult installProgramUpdate(const std::string& tag, const fs::path& executable, const std::string& asset,
                                      const std::string& downloads)
{
    if (asset.empty()) {
        return {false, "Releases have no ready-made program for this system. Build it from the source instead."};
    }
    if (!isNewerVersion(tag, "0.0.0")) {
        return {false, "The release has no valid version."};
    }
    std::error_code error;
    if (executable.empty() || !fs::is_regular_file(executable, error)) {
        return {false, "The program file was not found."};
    }
    const std::string base = (downloads.empty() ? std::string(PATCHER_DOWNLOADS) : downloads) + tag + "/";

    // Next to the program, so the last step is a rename on the same disk.
    TemporaryFile checksums{withSuffix(executable, ".checksums")};
    TemporaryFile fresh{withSuffix(executable, ".new")};
    CaptureResult result = download(base + "checksums.txt", checksums.path);
    if (result.exitCode != 0) {
        std::error_code ignored;
        if (!writeFile(checksums.path, "")) {
            return {false, "The program folder cannot be written: " + pathToUtf8(executable.parent_path()) +
                               ". Move the program to a folder of your own, or download the new version by hand."};
        }
        return {false, "The download failed. Check your internet connection and try again."};
    }
    const auto expected = checksumFor(readFile(checksums.path).value_or(""), asset);
    if (!expected) {
        return {false, "The release has no checksum for " + asset + ", so the program was not changed."};
    }
    result = download(base + asset, fresh.path);
    if (result.exitCode != 0) {
        return {false, "The download failed. Check your internet connection and try again."};
    }
    const auto actual = sha256File(fresh.path);
    if (!actual || *actual != *expected) {
        return {false, "The downloaded file does not match its checksum, so the program was not changed. Try again later."};
    }
#ifndef _WIN32
    fs::permissions(fresh.path, fs::status(executable, error).permissions() | fs::perms::owner_exec, error);
    if (error) {
        return {false, "The new program cannot be made executable: " + error.message()};
    }
#endif

    // A running program cannot be overwritten on Windows, but it can be renamed.
    fs::path old = withSuffix(executable, ".old");
    fs::remove(old, error);
    fs::rename(executable, old, error);
    if (error) {
        return {false, "The program cannot be replaced: " + error.message()};
    }
    fs::rename(fresh.path, executable, error);
    if (error) {
        const std::string reason = error.message();
        fs::rename(old, executable, error);
        return {false, "The program cannot be replaced: " + reason};
    }
    return {true, "Version " + tag.substr(1) + " is installed. Restart the program to use it."};
}

void removeOldProgram(const fs::path& executable)
{
    std::error_code ignored;
    for (const char* suffix : {".old", ".new", ".checksums"}) {
        fs::remove(withSuffix(executable, suffix), ignored);
    }
}
