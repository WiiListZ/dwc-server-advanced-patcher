#include "source_install.hpp"

#include "platform.hpp"
#include "process.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <system_error>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct TemporaryDirectory {
    fs::path path;
    TemporaryDirectory() = default;
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    ~TemporaryDirectory()
    {
        if (!path.empty()) {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    }
};

SourceInstallResult failed(const std::string& message)
{
    return {false, message};
}

// unpackSource downloads the archive and unpacks it into temp/source. Returns
// an error message, or an empty string when unpacked holds the patcher files.
std::string unpackSource(const std::string& archiveUrl, TemporaryDirectory& temp, fs::path& unpacked)
{
    std::error_code error;
    fs::path tempBase = fs::temp_directory_path(error);
    if (error) {
        return "Cannot find a temporary folder: " + error.message();
    }
    for (int attempt = 0; attempt < 10; ++attempt) {
        auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        temp.path = tempBase / ("dwc-patcher-source-" + std::to_string(nonce) + "-" + std::to_string(attempt));
        if (fs::create_directory(temp.path, error)) {
            break;
        }
        temp.path.clear();
        if (error) {
            return "Cannot create a temporary folder: " + error.message();
        }
    }
    if (temp.path.empty()) {
        return "Cannot create a temporary folder.";
    }

    fs::path archive = temp.path / "source.tar.gz";
#ifdef _WIN32
    const char* curl = "curl.exe";
    const char* tar = "tar.exe";
#else
    const char* curl = "curl";
    const char* tar = "tar";
#endif
    CaptureResult download = runCapture({curl, "--fail", "--location", "--silent", "--show-error", "--retry", "2",
                                         "--connect-timeout", "15", "--max-time", "180",
                                         "--output", pathToUtf8(archive), archiveUrl}, temp.path);
    if (download.exitCode != 0) {
        return "The download failed. Check your internet connection and that curl is installed. " +
               (download.error.empty() ? download.output : download.error);
    }
    unpacked = temp.path / "source";
    fs::create_directory(unpacked, error);
    if (error) {
        return "Cannot unpack the archive: " + error.message();
    }
    CaptureResult extract = runCapture({tar, "-xzf", pathToUtf8(archive), "-C", pathToUtf8(unpacked),
                                        "--strip-components=1"}, temp.path);
    if (extract.exitCode != 0) {
        return "The archive could not be unpacked. Check that tar is installed. " +
               (extract.error.empty() ? extract.output : extract.error);
    }
    if (!fs::is_regular_file(unpacked / "make.sh") || !fs::is_regular_file(unpacked / "gamedefs.csv")) {
        return "The downloaded archive does not contain the patcher files.";
    }
    return {};
}

} // namespace

SourceInstallResult installPatcherSource(const fs::path& target, const std::string& archiveUrl)
{
    if (target.empty()) {
        return failed("Choose a patcher folder first.");
    }
    std::error_code error;
    fs::path destination = fs::absolute(target, error).lexically_normal();
    if (error || destination == destination.root_path()) {
        return failed("Choose a folder other than the filesystem root.");
    }
    if (fs::exists(destination, error) && !fs::is_directory(destination, error)) {
        return failed("The selected path is a file, not a folder.");
    }
    if (error) {
        return failed("Cannot access the selected folder: " + error.message());
    }
    if (fs::exists(destination / "make.sh") || fs::exists(destination / "gamedefs.csv")) {
        return failed("This folder already contains patcher files. Choose another folder or use the existing copy.");
    }

    TemporaryDirectory temp;
    fs::path unpacked;
    if (const std::string problem = unpackSource(archiveUrl, temp, unpacked); !problem.empty()) {
        return failed(problem);
    }

    // Check all collisions before writing anything to an existing folder.
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(unpacked, error), end; !error && it != end; it.increment(error)) {
        fs::path relative = fs::relative(it->path(), unpacked, error);
        if (error) break;
        fs::path output = destination / relative;
        if (it->is_symlink()) {
            return failed("The archive contains a symbolic link; installation stopped.");
        }
        if (it->is_directory()) {
            if (fs::exists(output, error) && !fs::is_directory(output, error)) {
                return failed("A file blocks the folder " + pathToUtf8(output) + ".");
            }
        } else if (it->is_regular_file()) {
            if (fs::exists(output, error)) {
                return failed("The folder already contains " + pathToUtf8(output) + ". Choose another folder.");
            }
            files.push_back(relative);
        }
        if (error) break;
    }
    if (error) {
        return failed("Cannot inspect the destination: " + error.message());
    }

    fs::create_directories(destination, error);
    if (error) {
        return failed("Cannot create " + pathToUtf8(destination) + ": " + error.message());
    }
    std::vector<fs::path> created;
    for (const fs::path& relative : files) {
        fs::path output = destination / relative;
        fs::create_directories(output.parent_path(), error);
        if (!error) {
            fs::copy_file(unpacked / relative, output, fs::copy_options::none, error);
        }
        if (error) {
            for (const fs::path& file : created) {
                std::error_code ignored;
                fs::remove(file, ignored);
            }
            return failed("Cannot install " + pathToUtf8(output) + ": " + error.message());
        }
        created.push_back(output);
    }
    return {true, "The patcher files are now in " + pathToUtf8(destination) + "."};
}

std::string patcherSourceVersion(const fs::path& folder)
{
    const auto header = readFile(folder / "gui" / "src" / "version.hpp");
    if (!header) {
        return {};
    }
    const size_t name = header->find("kPatcherVersion");
    const size_t start = name == std::string::npos ? name : header->find('"', name);
    const size_t end = start == std::string::npos ? start : header->find('"', start + 1);
    if (end == std::string::npos) {
        return {};
    }
    const std::string version = header->substr(start + 1, end - start - 1);
    const bool valid = !version.empty() && version.size() < 24 &&
                       std::all_of(version.begin(), version.end(), [](unsigned char c) { return std::isdigit(c) || c == '.'; });
    return valid ? version : std::string();
}

SourceInstallResult updatePatcherSource(const fs::path& target, const std::string& archiveUrl)
{
    if (!fs::is_regular_file(target / "make.sh") || !fs::is_regular_file(target / "gamedefs.csv")) {
        return failed("This folder has no patcher files to update.");
    }
    if (fs::exists(target / ".git")) {
#ifdef _WIN32
        const char* git = "git.exe";
#else
        const char* git = "git";
#endif
        const CaptureResult pull = runCapture({git, "-C", pathToUtf8(target), "pull", "--ff-only"}, target);
        if (pull.exitCode != 0) {
            const std::string detail = pull.error.empty() ? pull.output : pull.error;
            return failed("This folder is a git clone, and \"git pull\" did not work: " + detail);
        }
        return {true, "The patcher files are up to date (git pull)."};
    }

    TemporaryDirectory temp;
    fs::path unpacked;
    if (const std::string problem = unpackSource(archiveUrl, temp, unpacked); !problem.empty()) {
        return failed(problem);
    }

    // The build writes this file from the user's own signing key.
    const fs::path publicKey = fs::path("include") / "wwfcPayloadPublicKey.hpp";
    struct Change {
        fs::path relative;
        bool replaces = false;
    };
    std::vector<Change> changes;
    std::error_code error;
    for (fs::recursive_directory_iterator it(unpacked, error), end; !error && it != end; it.increment(error)) {
        if (it->is_symlink()) {
            return failed("The archive contains a symbolic link, so nothing was changed.");
        }
        if (!it->is_regular_file()) {
            continue;
        }
        const fs::path relative = fs::relative(it->path(), unpacked, error);
        if (error) break;
        const fs::path output = target / relative;
        const bool exists = fs::exists(output, error);
        if (exists && (relative == publicKey || readFile(it->path()) == readFile(output))) {
            continue;
        }
        changes.push_back({relative, exists});
    }
    if (error) {
        return failed("The patcher folder cannot be read: " + error.message());
    }
    if (changes.empty()) {
        return {true, "The patcher files are up to date."};
    }

    const std::string oldVersion = patcherSourceVersion(target);
    const std::string backupBase = oldVersion.empty() ? "older" : "v" + oldVersion;
    std::string backupName = backupBase;
    for (int n = 2; fs::exists(target / "backup" / backupName, error); ++n) {
        backupName = backupBase + "-" + std::to_string(n);
    }
    const fs::path backup = target / "backup" / backupName;
    bool backedUp = false;
    for (const Change& change : changes) {
        if (!change.replaces) continue;
        fs::create_directories((backup / change.relative).parent_path(), error);
        if (!error) {
            fs::copy_file(target / change.relative, backup / change.relative, fs::copy_options::overwrite_existing, error);
        }
        if (error) {
            return failed("The old files cannot be saved in " + pathToUtf8(backup) + ": " + error.message());
        }
        backedUp = true;
    }

    for (size_t i = 0; i < changes.size(); ++i) {
        const fs::path output = target / changes[i].relative;
        fs::create_directories(output.parent_path(), error);
        if (!error) {
            fs::copy_file(unpacked / changes[i].relative, output, fs::copy_options::overwrite_existing, error);
        }
        if (!error) continue;
        const std::string reason = error.message();
        for (size_t n = 0; n <= i; ++n) {
            std::error_code ignored;
            if (changes[n].replaces) {
                fs::copy_file(backup / changes[n].relative, target / changes[n].relative, fs::copy_options::overwrite_existing, ignored);
            } else {
                fs::remove(target / changes[n].relative, ignored);
            }
        }
        return failed("Cannot replace " + pathToUtf8(output) + ": " + reason + ". The old files are back.");
    }
    const std::string version = patcherSourceVersion(target);
    return {true, "The patcher files are now version " + (version.empty() ? "unknown" : version) + "." +
                      (backedUp ? " The files that changed are saved in " + pathToUtf8(backup) + "." : "")};
}
