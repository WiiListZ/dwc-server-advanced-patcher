#pragma once

#include <optional>
#include <string>

struct ReleaseInfo {
    std::string version; // the tag, for example v1.0.7
    std::string url;
    std::string notes;   // Markdown
    std::string date;    // for example 16 October 2026, may be empty
};

struct UpdateCheckResult {
    bool ok = false;
    bool available = false;
    ReleaseInfo release;
    std::string error;
};

bool isNewerVersion(const std::string& candidate, const std::string& current);
std::optional<ReleaseInfo> parseLatestRelease(const std::string& json);
UpdateCheckResult checkForUpdates(const std::string& current);
