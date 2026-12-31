#include "platform.hpp"
#include "process.hpp"
#include "source_install.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

int main()
{
    std::error_code error;
    fs::path temp = fs::temp_directory_path() /
                    ("dwc-source-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path source = temp / "archive-root";
    fs::create_directories(source / "patch", error);
    if (error || !writeFile(source / "make.sh", "#!/bin/bash\n") ||
        !writeFile(source / "gamedefs.csv", "game,definition\n") ||
        !writeFile(source / "patch" / "sample.txt", "sample\n")) {
        std::cerr << "Cannot prepare source archive\n";
        return 1;
    }
    fs::path archive = temp / "source.tar.gz";
#ifdef _WIN32
    const char* tar = "tar.exe";
#else
    const char* tar = "tar";
#endif
    CaptureResult packed = runCapture({tar, "-czf", pathToUtf8(archive), "-C", pathToUtf8(temp), "archive-root"}, temp);
    if (packed.exitCode != 0) {
        std::cerr << "Cannot create source archive: " << packed.output << packed.error << "\n";
        return 1;
    }

    std::string url = archive.generic_string();
#ifdef _WIN32
    url = "file:///" + url;
#else
    url = "file://" + url;
#endif
    fs::path target = temp / "program-folder";
    fs::create_directory(target);
    writeFile(target / "dwc-patcher-gui.exe", "existing program");
    SourceInstallResult first = installPatcherSource(target, url);
    if (!first.ok || !fs::exists(target / "make.sh") || !fs::exists(target / "patch" / "sample.txt") ||
        readFile(target / "dwc-patcher-gui.exe") != "existing program") {
        std::cerr << "Installation into the program folder failed: " << first.message << "\n";
        return 1;
    }

    fs::path fresh = temp / "new-patcher-folder";
    SourceInstallResult freshResult = installPatcherSource(fresh, url);
    if (!freshResult.ok || !fs::exists(fresh / "make.sh") || !fs::exists(fresh / "gamedefs.csv")) {
        std::cerr << "Creation of a new patcher folder failed: " << freshResult.message << "\n";
        return 1;
    }

    fs::path collision = temp / "collision-folder";
    fs::create_directories(collision / "patch");
    writeFile(collision / "patch" / "sample.txt", "keep this file");
    SourceInstallResult second = installPatcherSource(collision, url);
    if (second.ok || readFile(collision / "patch" / "sample.txt") != "keep this file" || fs::exists(collision / "make.sh")) {
        std::cerr << "An existing file was overwritten\n";
        return 1;
    }

    // An update replaces the patcher files, but not what belongs to the user.
    fs::path newer = temp / "newer-root";
    fs::create_directories(newer / "gui" / "src");
    fs::create_directories(newer / "include");
    fs::create_directories(newer / "patch");
    writeFile(newer / "make.sh", "#!/bin/bash\n# newer\n");
    writeFile(newer / "gamedefs.csv", "game,definition\n");
    writeFile(newer / "patch" / "sample.txt", "newer sample\n");
    writeFile(newer / "patch" / "added.txt", "added\n");
    writeFile(newer / "include" / "wwfcPayloadPublicKey.hpp", "key of the repository\n");
    writeFile(newer / "gui" / "src" / "version.hpp", "inline constexpr char kPatcherVersion[] = \"2.1.0\";\n");
    fs::path newArchive = temp / "newer.tar.gz";
    if (runCapture({tar, "-czf", pathToUtf8(newArchive), "-C", pathToUtf8(temp), "newer-root"}, temp).exitCode != 0) {
        std::cerr << "Cannot create the newer archive\n";
        return 1;
    }
    std::string newUrl = newArchive.generic_string();
#ifdef _WIN32
    newUrl = "file:///" + newUrl;
#else
    newUrl = "file://" + newUrl;
#endif
    for (const char* folder : {"include", "misc", "dist", "gui/src"}) fs::create_directories(fresh / folder);
    writeFile(fresh / "include" / "wwfcPayloadPublicKey.hpp", "key of the user\n");
    writeFile(fresh / "misc" / "private-key-OUT.pem", "secret\n");
    writeFile(fresh / "dist" / "stage1.bin", "build\n");
    writeFile(fresh / "gui" / "src" / "version.hpp", "inline constexpr char kPatcherVersion[] = \"2.0.0\";\n");
    if (patcherSourceVersion(fresh) != "2.0.0" || !patcherSourceVersion(temp).empty()) {
        std::cerr << "The version of the patcher files is wrong\n";
        return 1;
    }
    SourceInstallResult updated = updatePatcherSource(fresh, newUrl);
    if (!updated.ok || patcherSourceVersion(fresh) != "2.1.0" || readFile(fresh / "patch" / "sample.txt") != "newer sample\n" ||
        readFile(fresh / "patch" / "added.txt") != "added\n") {
        std::cerr << "The update failed: " << updated.message << "\n";
        return 1;
    }
    if (readFile(fresh / "include" / "wwfcPayloadPublicKey.hpp") != "key of the user\n" ||
        readFile(fresh / "misc" / "private-key-OUT.pem") != "secret\n" || readFile(fresh / "dist" / "stage1.bin") != "build\n") {
        std::cerr << "The update changed files of the user\n";
        return 1;
    }
    if (readFile(fresh / "backup" / "v2.0.0" / "patch" / "sample.txt") != "sample\n" ||
        fs::exists(fresh / "backup" / "v2.0.0" / "gamedefs.csv") || fs::exists(fresh / "backup" / "v2.0.0" / "patch" / "added.txt")) {
        std::cerr << "The backup is wrong\n";
        return 1;
    }
    if (!updatePatcherSource(fresh, newUrl).ok || fs::exists(fresh / "backup" / "v2.1.0")) {
        std::cerr << "A second update changed something\n";
        return 1;
    }
    if (updatePatcherSource(fresh, url + ".missing").ok || updatePatcherSource(temp, newUrl).ok || patcherSourceVersion(fresh) != "2.1.0") {
        std::cerr << "A failed update was not noticed\n";
        return 1;
    }
    fs::remove_all(temp, error);
    return 0;
}
