#include "platform.hpp"
#include "self_update.hpp"
#include "sha256.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

namespace
{

int failures = 0;

void check(bool ok, const std::string& what)
{
    if (!ok) {
        std::cerr << "FAILED: " << what << "\n";
        ++failures;
    }
}

} // namespace

int main()
{
    check(sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "hash of nothing");
    check(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "hash of abc");
    check(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "hash of two blocks");
    check(sha256(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "hash of a million letters");

    const std::string good = sha256("new program");
    const std::string sums = "1111  other\n" + good + "  program\n" + sha256("x") + " *star\n" + std::string(64, 'z') + "  bad\n";
    check(checksumFor(sums, "program") == good, "checksum of a file");
    check(checksumFor(sums, "star") == sha256("x"), "checksum of a binary-mode line");
    check(!checksumFor(sums, "other") && !checksumFor(sums, "bad") && !checksumFor(sums, "missing"), "broken and missing checksums");

    std::error_code error;
    const fs::path temp = fs::temp_directory_path() /
                          ("dwc-self-update-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(temp / "releases" / "v2.0.0", error);
    fs::create_directories(temp / "releases" / "v3.0.0", error);
    fs::create_directories(temp / "releases" / "v4.0.0", error);
    fs::create_directories(temp / "app", error);
    writeFile(temp / "releases" / "v2.0.0" / "program", "new program");
    writeFile(temp / "releases" / "v2.0.0" / "checksums.txt", sums);
    writeFile(temp / "releases" / "v3.0.0" / "program", "changed on the way");
    writeFile(temp / "releases" / "v3.0.0" / "checksums.txt", sums);
    writeFile(temp / "releases" / "v4.0.0" / "program", "new program");
    std::string base = (temp / "releases").generic_string() + "/";
#ifdef _WIN32
    base = "file:///" + base;
#else
    base = "file://" + base;
#endif
    const fs::path program = temp / "app" / "patcher.exe";
    writeFile(program, "old program");

    auto unchanged = [&](const std::string& what) {
        check(readFile(program) == "old program", what + ": the program stays");
        int files = 0;
        for ([[maybe_unused]] const auto& entry : fs::directory_iterator(temp / "app")) ++files;
        check(files == 1, what + ": no files are left behind");
    };
    check(!installProgramUpdate("v3.0.0", program, "program", base).ok, "a changed download is refused");
    unchanged("changed download");
    check(!installProgramUpdate("v4.0.0", program, "program", base).ok, "a release without checksums is refused");
    unchanged("no checksums");
    check(!installProgramUpdate("v2.0.0", program, "missing", base).ok, "a file that is not in the release is refused");
    unchanged("missing file");
    check(!installProgramUpdate("v9.9.9", program, "program", base).ok, "a missing release is refused");
    unchanged("missing release");
    check(!installProgramUpdate("../v2.0.0", program, "program", base).ok, "a strange version is refused");
    unchanged("strange version");
    check(!installProgramUpdate("v2.0.0", program, "", base).ok, "a system without a release file is refused");
    unchanged("no asset");

    const SelfUpdateResult result = installProgramUpdate("v2.0.0", program, "program", base);
    check(result.ok, "update: " + result.message);
    check(readFile(program) == "new program", "the new program is in place");
    fs::path old = program;
    old += ".old";
    check(readFile(old) == "old program", "the old program is kept until the next start");
    check(installProgramUpdate("v2.0.0", program, "program", base).ok, "an update can follow another one");
    removeOldProgram(program);
    check(!fs::exists(old) && readFile(program) == "new program", "the next start removes the old program");

    fs::remove_all(temp, error);
    if (failures == 0) std::cout << "self update ok\n";
    return failures == 0 ? 0 : 1;
}
