#pragma once

#include <filesystem>
#include <optional>
#include <string>

struct SelfUpdateResult {
    bool ok = false;
    std::string message;
};

// The release file for this system, or empty when releases have none for it.
std::string releaseAssetName();

// checksumFor finds a file in the text of checksums.txt (sha256sum format).
std::optional<std::string> checksumFor(const std::string& checksums, const std::string& name);

// installProgramUpdate downloads the program of a release (tag v1.2.3),
// compares it with the checksum published next to it and puts it in the place
// of executable. The running program stays as <name>.old until the next start.
// Nothing changes when a step fails.
SelfUpdateResult installProgramUpdate(const std::string& tag, const std::filesystem::path& executable,
                                      const std::string& asset = releaseAssetName(),
                                      const std::string& downloads = {});

// removeOldProgram deletes what an earlier update left behind.
void removeOldProgram(const std::filesystem::path& executable);
