#pragma once

#include <filesystem>
#include <string>

#include "version.hpp"

struct SourceInstallResult {
    bool ok = false;
    std::string message;
};

inline std::string patcherSourceUrl(const std::string& version = kPatcherVersion)
{
    return "https://codeload.github.com/WiiListZ/dwc-server-advanced-patcher/tar.gz/refs/tags/v" + version;
}

// Downloads the source archive for this GUI's release and copies it into
// target. Existing files are never overwritten, so target may also be the
// directory containing the GUI executable.
SourceInstallResult installPatcherSource(const std::filesystem::path& target,
                                         const std::string& archiveUrl = patcherSourceUrl());

// The version of the patcher files in a folder, empty when it is not known.
std::string patcherSourceVersion(const std::filesystem::path& folder);

// Replaces the patcher files in target with those of another release. The
// signing key, the public key made from it and the build output stay. Files
// that change are first copied to backup/<old version>/. A git clone is
// updated with "git pull" instead.
SourceInstallResult updatePatcherSource(const std::filesystem::path& target,
                                        const std::string& archiveUrl = patcherSourceUrl());
