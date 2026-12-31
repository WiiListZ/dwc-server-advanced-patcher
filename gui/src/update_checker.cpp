#include "update_checker.hpp"

#include "json.hpp"
#include "platform.hpp"
#include "process.hpp"

#include <array>
#include <cctype>
#include <limits>

// A test build can read the release from a local file instead.
#ifndef PATCHER_RELEASE_API
#  define PATCHER_RELEASE_API "https://api.github.com/repos/WiiListZ/dwc-server-advanced-patcher/releases/latest"
#endif

namespace {

std::optional<std::array<unsigned int, 3>> parseVersion(const std::string& value)
{
    size_t i = !value.empty() && (value[0] == 'v' || value[0] == 'V') ? 1 : 0;
    std::array<unsigned int, 3> parts{};
    for (size_t part = 0; part < parts.size(); ++part) {
        if (i >= value.size() || !std::isdigit(static_cast<unsigned char>(value[i]))) return std::nullopt;
        unsigned int number = 0;
        while (i < value.size() && std::isdigit(static_cast<unsigned char>(value[i]))) {
            const unsigned int digit = static_cast<unsigned int>(value[i++] - '0');
            if (number > (std::numeric_limits<unsigned int>::max() - digit) / 10) return std::nullopt;
            number = number * 10 + digit;
        }
        parts[part] = number;
        if (part < 2 && (i >= value.size() || value[i++] != '.')) return std::nullopt;
    }
    return i == value.size() ? std::optional(parts) : std::nullopt;
}

// readableDate turns 2026-10-16T17:01:54Z into 16 October 2026.
std::string readableDate(const std::string& value)
{
    static constexpr const char* months[] = {"January", "February", "March", "April", "May", "June", "July",
                                             "August", "September", "October", "November", "December"};
    if (value.size() < 10 || value[4] != '-' || value[7] != '-') return {};
    for (size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (!std::isdigit(static_cast<unsigned char>(value[i]))) return {};
    }
    const int month = std::stoi(value.substr(5, 2));
    if (month < 1 || month > 12) return {};
    return std::to_string(std::stoi(value.substr(8, 2))) + " " + months[month - 1] + " " + value.substr(0, 4);
}

} // namespace

bool isNewerVersion(const std::string& candidate, const std::string& current)
{
    const auto next = parseVersion(candidate);
    const auto installed = parseVersion(current);
    return next && installed && *next > *installed;
}

std::optional<ReleaseInfo> parseLatestRelease(const std::string& json)
{
    auto fields = topLevelStrings(json);
    if (!fields) return std::nullopt;
    const std::string tag = (*fields)["tag_name"];
    if (!parseVersion(tag)) return std::nullopt;
    // The link is built here: only the checked version comes from the reply.
    return ReleaseInfo{tag, "https://github.com/WiiListZ/dwc-server-advanced-patcher/releases/tag/" + tag,
                       (*fields)["body"], readableDate((*fields)["published_at"])};
}

UpdateCheckResult checkForUpdates(const std::string& current)
{
#ifdef _WIN32
    const char* curl = "curl.exe";
#else
    const char* curl = "curl";
#endif
    const CaptureResult response = runCapture(
        {curl, "--fail", "--location", "--silent", "--show-error", "--max-time", "12",
         "--header", "Accept: application/vnd.github+json",
         "--header", "User-Agent: dwc-server-advanced-patcher",
         PATCHER_RELEASE_API}, executableDir());
    if (response.exitCode != 0) {
        return {false, false, {}, "GitHub could not be reached. Check your internet connection and try again."};
    }
    const auto release = parseLatestRelease(response.output);
    if (!release) return {false, false, {}, "GitHub answered with a release this program cannot read."};
    return {true, isNewerVersion(release->version, current), *release, {}};
}
