#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "app.hpp"
#include "build_domain.hpp"
#include "game_titles.hpp"
#include "version.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#endif

namespace fs = std::filesystem;

namespace
{

std::string trim(std::string text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.pop_back();
    }
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) {
        ++start;
    }
    return text.substr(start);
}

std::string stripAnsi(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\x1b' && i + 1 < text.size() && text[i + 1] == '[') {
            i += 2;
            while (i < text.size() && !std::isalpha(static_cast<unsigned char>(text[i]))) {
                ++i;
            }
            continue;
        }
        out += text[i];
    }
    return out;
}

bool sameFileContent(const fs::path& a, const fs::path& b)
{
    auto first = readFile(a);
    auto second = readFile(b);
    return first && second && *first == *second;
}

struct HttpProbe {
    int exitCode = -1;
    std::string status;
    std::string error;
};

bool systemResolvesIPv4(const std::string& host)
{
#ifdef _WIN32
    WSADATA winsock{};
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) return false;
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* addresses = nullptr;
    const bool resolved = getaddrinfo(host.c_str(), nullptr, &hints, &addresses) == 0;
    if (addresses != nullptr) freeaddrinfo(addresses);
#ifdef _WIN32
    WSACleanup();
#endif
    return resolved;
}

std::string firstUnresolvedGameHost(const std::string& domain)
{
    constexpr const char* prefixes[] = {
        "nas.", "naswii.", "gs.", "gpcm.gs.", "gpsp.gs.",
        "gamestats.gs.", "gamestats2.gs.",
        "mariokartwii.available.gs.", "mariokartwii.master.gs.",
        "mariokartwii.ms19.gs.", "mariokartwii.gamestats.gs.",
        "mariokartwii.gamestats2.gs.", "mariokartwii.sake.gs.",
        "mariokartwii.natneg1.gs.", "mariokartwii.natneg2.gs.",
        "mariokartwii.natneg3.gs."
    };
    for (const char* prefix : prefixes) {
        const std::string host = std::string(prefix) + domain;
        if (!systemResolvesIPv4(host)) return host;
    }
    return {};
}

HttpProbe probeHttp(const std::string& url)
{
#ifdef _WIN32
    const char* curl = "curl.exe";
    const char* sink = "NUL";
#else
    const char* curl = "curl";
    const char* sink = "/dev/null";
#endif
    CaptureResult result = runCapture({curl, "--silent", "--show-error", "--noproxy", "*", "--output", sink,
                                       "--write-out", "HTTP %{http_code}", "--max-time", "8", url}, executableDir());
    HttpProbe probe;
    probe.exitCode = result.exitCode;
    size_t pos = result.output.rfind("HTTP ");
    if (pos != std::string::npos && result.output.size() >= pos + 8) {
        probe.status = result.output.substr(pos + 5, 3);
    }
    probe.error = trim(result.error.empty() ? result.output : result.error);
    return probe;
}

} // namespace

const char* regionName(const std::string& code)
{
    switch (code.size() >= 4 ? code[3] : '\0') {
    case 'E':
        return "USA";
    case 'P':
        return "Europe";
    case 'J':
        return "Japan";
    case 'K':
        return "Korea";
    case 'W':
        return "Taiwan";
    case 'C':
        return "China";
    default:
        return "";
    }
}

std::string gameTitle(const std::string& code)
{
    if (code.size() < 5) return {};
    const std::string_view variant(code.data(), 5);
    const auto it = std::lower_bound(std::begin(kGameTitles), std::end(kGameTitles), variant,
                                     [](const auto& item, std::string_view value) { return item.first < value; });
    return it != std::end(kGameTitles) && it->first == variant ? std::string(it->second) : std::string();
}

std::string asciiLower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

// ----- Settings -------------------------------------------------------------

void Settings::load(const fs::path& file)
{
    auto content = readFile(file);
    if (!content) {
        return;
    }
    std::istringstream lines(*content);
    std::string line;
    while (std::getline(lines, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = trim(line.substr(0, eq));
        std::string value = trim(line.substr(eq + 1));
        auto flag = [&](bool& target) { target = value == "1"; };
        if (key == "repo") repo = value;
        else if (key == "shell") shell = value;
        else if (key == "domain") domain = value;
        else if (key == "serverDir") serverDir = value;
        else if (key == "serverRemote") flag(serverRemote);
        else if (key == "jobs") jobs = std::clamp(std::atoi(value.c_str()), 1, 64);
        else if (key == "buildPayload") flag(buildPayload);
        else if (key == "buildStage1") flag(buildStage1);
        else if (key == "buildPatch") flag(buildPatch);
        else if (key == "buildExploit") flag(buildExploit);
        else if (key == "clean") flag(clean);
        else if (key == "rebuild") flag(rebuild);
        else if (key == "gameFilter") gameFilter = value;
    }
}

void Settings::save(const fs::path& file) const
{
    std::ostringstream out;
    out << "# dwc-server-advanced patcher GUI settings\n";
    out << "repo=" << repo << "\n";
    out << "shell=" << shell << "\n";
    out << "domain=" << domain << "\n";
    out << "serverDir=" << serverDir << "\n";
    out << "serverRemote=" << serverRemote << "\n";
    out << "jobs=" << jobs << "\n";
    out << "buildPayload=" << buildPayload << "\n";
    out << "buildStage1=" << buildStage1 << "\n";
    out << "buildPatch=" << buildPatch << "\n";
    out << "buildExploit=" << buildExploit << "\n";
    out << "clean=" << clean << "\n";
    out << "rebuild=" << rebuild << "\n";
    out << "gameFilter=" << gameFilter << "\n";
    writeFile(file, out.str());
}

// ----- App ------------------------------------------------------------------

App::App()
{
    m_program = executablePath();
    removeOldProgram(m_program);
    m_settingsFile = executableDir() / "patcher-gui.ini";
    m_settings.load(m_settingsFile);
    m_shells = availableShells();
    if (!repoValid()) {
        findRepo();
        if (m_settings.repo.empty()) {
            m_settings.repo = pathToUtf8(executableDir() / "dwc-server-advanced-patcher");
            markDirty();
        }
    }
    if (m_settings.shell.empty() && !m_shells.empty()) {
        m_settings.shell = m_shells.front().label;
        m_shellsToTry = static_cast<int>(m_shells.size()) - 1;
    }
    m_customGames = !m_settings.gameFilter.empty() && m_settings.gameFilter != "RMC";
    startCheck();
    startUpdateCheck();
}

App::~App()
{
    if (m_task && m_task->running()) {
        m_task->kill();
    }
    for (std::thread* thread : {&m_checkThread, &m_sourceThread, &m_serverTestThread, &m_updateThread, &m_programThread}) {
        if (thread->joinable()) {
            thread->join();
        }
    }
    m_settings.save(m_settingsFile);
}

fs::path App::repoPath() const
{
    return pathFromUtf8(m_settings.repo);
}

bool App::repoValid() const
{
    if (m_settings.repo.empty()) {
        return false;
    }
    fs::path repo = repoPath();
    return fs::exists(repo / "make.sh") && fs::exists(repo / "gamedefs.csv");
}

// findRepo looks for the patcher folder around the program and the current
// folder: the GUI is usually built inside the repository.
void App::findRepo()
{
    for (fs::path start : {executableDir(), fs::current_path()}) {
        for (fs::path dir = start; !dir.empty(); dir = dir.parent_path()) {
            if (fs::exists(dir / "make.sh") && fs::exists(dir / "gamedefs.csv")) {
                m_settings.repo = pathToUtf8(dir);
                markDirty();
                return;
            }
            if (dir == dir.parent_path()) {
                break;
            }
        }
    }
}

const Shell* App::currentShell() const
{
    for (const Shell& shell : m_shells) {
        if (shell.label == m_settings.shell) {
            return &shell;
        }
    }
    return m_shells.empty() ? nullptr : &m_shells.front();
}

bool App::domainValid() const
{
    const std::string& domain = m_settings.domain;
    if (domain.empty() || domain.size() > 200 || domain.front() == '.' || domain.back() == '.') {
        return false;
    }
    return std::all_of(domain.begin(), domain.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-';
    });
}

// scriptPrelude prepares the environment make.sh expects: devkitPPC and a
// `python` command (Ubuntu only has python3).
std::string App::scriptPrelude() const
{
    std::string prelude = "#!/bin/bash\n";
    prelude += "if [ -z \"$DEVKITPRO\" ] && [ -d /opt/devkitpro ]; then export DEVKITPRO=/opt/devkitpro; fi\n";
    prelude += "if [ -z \"$DEVKITPPC\" ] && [ -d \"$DEVKITPRO/devkitPPC\" ]; then export DEVKITPPC=\"$DEVKITPRO/devkitPPC\"; fi\n";
    // Python holds back what it prints to a pipe; the progress needs it live.
    prelude += "export PYTHONUNBUFFERED=1\n";
    prelude += "if ! command -v python >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1; then\n";
    prelude += "  shim=\"${TMPDIR:-/tmp}/dwc-patcher-gui\"; mkdir -p \"$shim\"\n";
    prelude += "  ln -sf \"$(command -v python3)\" \"$shim/python\"; export PATH=\"$shim:$PATH\"\n";
    prelude += "fi\n";
    if (const Shell* shell = currentShell(); shell && repoValid()) {
        prelude += "cd " + shellQuote(toShellPath(*shell, repoPath())) + " || exit 1\n";
    }
    return prelude;
}

void App::appendLog(const std::string& line)
{
    m_log.push_back(stripAnsi(line));
    if (m_firstError.empty() && asciiLower(m_log.back()).find("error:") != std::string::npos) {
        m_firstError = m_log.back().substr(0, 400);
    }
    m_logScrollPending = true;
    if (m_log.size() > 20000) {
        m_log.erase(m_log.begin(), m_log.begin() + 5000);
    }
}

bool App::makeScriptHasCRLF() const
{
    auto content = readFile(repoPath() / "make.sh");
    return content && content->find("\r\n") != std::string::npos;
}

void App::fixMakeScript()
{
    fs::path file = repoPath() / "make.sh";
    auto content = readFile(file);
    if (!content) {
        return;
    }
    std::string fixed;
    fixed.reserve(content->size());
    for (size_t i = 0; i < content->size(); ++i) {
        if ((*content)[i] == '\r' && i + 1 < content->size() && (*content)[i + 1] == '\n') {
            continue;
        }
        fixed += (*content)[i];
    }
    if (!writeFile(file, fixed)) {
        m_sourceOk = false;
        m_sourceMessage = "Cannot write " + pathToUtf8(file);
    }
    changed();
}

// ----- Environment check ------------------------------------------------------

void App::startCheck()
{
    if (m_checking) {
        return;
    }
    const Shell* shell = currentShell();
    if (!shell) {
        m_requirements = {};
        m_requirements.checked = true;
#ifdef _WIN32
        m_requirements.shellError = "Install WSL (run \"wsl --install\" in a terminal opened as administrator) or the devkitPro installer, which brings MSYS2.";
#else
        m_requirements.shellError = "Install bash.";
#endif
        return;
    }

    std::string script = scriptPrelude();
    script += "echo \"shell=ok\"\n";
    script += "gcc=\"$DEVKITPPC/bin/powerpc-eabi-gcc\"\n";
    script += "if [ -x \"$gcc\" ]; then echo \"devkitppc=$DEVKITPPC\"; echo \"gcc=$(\"$gcc\" --version | head -1)\"; fi\n";
    script += "echo \"python=$(python --version 2>&1 | head -1)\"\n";
    script += "echo \"pythonok=$(python -c 'import sys; print(int(sys.version_info >= (3, 11)))' 2>/dev/null)\"\n";
    script += "echo \"cryptography=$(python -c 'import cryptography; print(cryptography.__version__)' 2>/dev/null)\"\n";
    script += "echo \"curl=$(command -v curl)\"\n";

    fs::path scriptFile = (repoValid() ? repoPath() : executableDir()) / ".patcher-gui-check.sh";
    if (!writeFile(scriptFile, script)) {
        m_requirements = {};
        m_requirements.checked = true;
        m_requirements.shellError = "Cannot write " + pathToUtf8(scriptFile);
        return;
    }

    m_checking = true;
    m_checkDone = false;
    std::vector<std::string> argv = shellArgv(*shell, scriptFile);
    if (m_checkThread.joinable()) {
        m_checkThread.join();
    }
    m_checkThread = std::thread([this, argv, scriptFile] {
        CaptureResult result = runCapture(argv, scriptFile.parent_path());
        std::error_code ignored;
        fs::remove(scriptFile, ignored);
        std::lock_guard lock(m_checkMutex);
        m_checkResult = result;
        m_checkDone = true;
    });
}

void App::pollCheck()
{
    if (!m_checking) {
        return;
    }
    CaptureResult result;
    {
        std::lock_guard lock(m_checkMutex);
        if (!m_checkDone) {
            return;
        }
        result = m_checkResult;
    }
    m_checking = false;

    Requirements req;
    req.checked = true;
    std::map<std::string, std::string> values;
    std::istringstream lines(result.output);
    std::string line;
    while (std::getline(lines, line)) {
        line = trim(stripAnsi(line));
        size_t eq = line.find('=');
        if (eq != std::string::npos) {
            values[line.substr(0, eq)] = trim(line.substr(eq + 1));
        }
    }
    req.shellOk = values["shell"] == "ok";
    if (!req.shellOk) {
        req.shellError = !result.error.empty() ? result.error : trim(result.output);
        if (req.shellError.empty()) {
            req.shellError = "The shell did not run (exit code " + std::to_string(result.exitCode) + ").";
        }
    }
    req.devkitPPC = values["devkitppc"];
    req.gcc = values["gcc"];
    req.python = values["python"];
    req.pythonOk = values["pythonok"] == "1";
    req.cryptography = values["cryptography"];
    req.curl = values["curl"];
    m_requirements = req;
    changed();

    // On the first start, take the shell that has the tools.
    if (m_shellsToTry > 0 && !req.ready()) {
        --m_shellsToTry;
        const size_t next = m_shells.size() - 1 - static_cast<size_t>(m_shellsToTry);
        m_settings.shell = m_shells[next].label;
        startCheck();
    } else if (!req.ready() && m_shellsToTry == 0 && m_shells.size() > 1) {
        // None has them all: stay with the recommended one.
        m_shellsToTry = -1;
        m_settings.shell = m_shells.front().label;
        startCheck();
    } else if (m_shellsToTry >= 0) {
        m_shellsToTry = -1;
        markDirty();
    }
}

void App::startSourceInstall(bool update)
{
    if (m_sourceInstalling || m_checking || m_task || m_settings.repo.empty()) {
        return;
    }
    if (m_sourceThread.joinable()) {
        m_sourceThread.join();
    }
    const fs::path target = repoPath();
    m_sourceMessage.clear();
    m_sourceInstalling = true;
    m_sourceUpdating = update;
    m_sourceDone = false;
    m_sourceThread = std::thread([this, target, update] {
        SourceInstallResult result = update ? updatePatcherSource(target) : installPatcherSource(target);
        std::lock_guard lock(m_sourceMutex);
        m_sourceResult = std::move(result);
        m_sourceDone = true;
    });
}

void App::pollSourceInstall()
{
    if (!m_sourceInstalling) {
        return;
    }
    {
        std::lock_guard lock(m_sourceMutex);
        if (!m_sourceDone) {
            return;
        }
    }
    m_sourceThread.join();
    m_sourceInstalling = false;
    m_sourceOk = m_sourceResult.ok;
    m_sourceMessage = m_sourceResult.message;
    if (m_sourceOk) {
        if (m_sourceUpdating && buildOutput().payloads > 0) {
            m_settings.rebuild = true; // the last build is from the old files
            markDirty();
        }
        startCheck();
    }
    m_titles.clear();
    changed();
}

std::vector<App::Check> App::testServer(const std::string& domain)
{
    using ui::State;
    const bool local = domain == "localhost";
    const std::string host = local ? "127.0.0.1" : "nas." + domain;
    std::vector<Check> checks;

    const std::string missingHost = firstUnresolvedGameHost(domain);
    if (missingHost.empty()) {
        checks.push_back({State::Ok, "Game addresses", "All names under " + domain + " lead to a server."});
    } else if (local) {
        checks.push_back({State::Error, "Game addresses", missingHost + " is unknown to this computer. Copy the hosts entries above into the hosts file."});
    } else {
        checks.push_back({State::Error, "Game addresses", missingHost + " does not resolve. Point all game addresses to the IP of the server in your DNS."});
    }

    if (!missingHost.empty() && !local) {
        checks.push_back({State::Idle, "Server", "Not tested: the address does not resolve."});
        return checks;
    }
    const HttpProbe first = probeHttp("http://" + host + "/w1");
    if (first.exitCode != 0) {
        checks.push_back({State::Error, "Server", first.exitCode == 7
                                                      ? "Nothing answers on port 80. Start the server and check the firewall."
                                                      : "Port 80 cannot be reached. " + first.error});
        return checks;
    }
    checks.push_back({State::Ok, "Server", "It answers on port 80."});

    const HttpProbe second = probeHttp("http://" + host + "/w0");
    if (first.status == "200" && second.status == "200") {
        checks.push_back({State::Ok, "Patches", "Installed: games can load them from /w0 and /w1."});
    } else if (first.status == "404" || second.status == "404") {
        checks.push_back({State::Warning, "Patches", std::string("Not on the server yet (") + (first.status == "404" ? "/w1" : "/w0") +
                                                         " is missing). This is normal before the Install step."});
    } else {
        checks.push_back({State::Warning, "Patches", "/w0 answered with HTTP " + second.status + ", /w1 with HTTP " + first.status + "."});
    }
    return checks;
}

void App::startServerTest()
{
    if (!domainValid() || m_serverTesting || m_task) {
        return;
    }
    if (m_serverTestThread.joinable()) {
        m_serverTestThread.join();
    }
    const std::string domain = m_settings.domain;
    m_serverTest.clear();
    m_serverTesting = true;
    m_serverTestDone = false;
    m_serverTestThread = std::thread([this, domain] {
        std::vector<Check> checks = testServer(domain);
        std::lock_guard lock(m_serverTestMutex);
        m_serverTestResult = std::move(checks);
        m_serverTestDone = true;
    });
}

void App::pollServerTest()
{
    if (!m_serverTesting) {
        return;
    }
    {
        std::lock_guard lock(m_serverTestMutex);
        if (!m_serverTestDone) {
            return;
        }
        m_serverTest = std::move(m_serverTestResult);
    }
    m_serverTestThread.join();
    m_serverTesting = false;
}

void App::startUpdateCheck()
{
    if (m_updateChecking) return;
    if (m_updateThread.joinable()) m_updateThread.join();
    m_updateChecking = true;
    m_updateDone = false;
    m_lastUpdateCheck = std::chrono::steady_clock::now();
    m_updateThread = std::thread([this] {
        UpdateCheckResult result = checkForUpdates(kPatcherVersion);
        std::lock_guard lock(m_updateMutex);
        m_updateFresh = std::move(result);
        m_updateDone = true;
    });
}

void App::pollUpdateCheck()
{
    if (!m_updateChecking) return;
    {
        std::lock_guard lock(m_updateMutex);
        if (!m_updateDone) return;
    }
    m_updateThread.join();
    m_updateChecking = false;
    if (m_updateFresh.ok) {
        m_update = std::move(m_updateFresh);
        m_releaseNotes = markdown::parse(m_update.release.notes);
    } else if (m_update.ok) {
        m_update.error = m_updateFresh.error; // keep showing what is known
    } else {
        m_update = std::move(m_updateFresh);
    }
}

void App::startProgramUpdate()
{
    if (m_programUpdating || m_programOk || !m_update.available || m_task || m_sourceInstalling) return;
    if (m_programThread.joinable()) m_programThread.join();
    m_programMessage.clear();
    m_programUpdating = true;
    m_programDone = false;
    m_programThread = std::thread([this, tag = m_update.release.version, program = m_program] {
        SelfUpdateResult result = installProgramUpdate(tag, program);
        std::lock_guard lock(m_programMutex);
        m_programResult = std::move(result);
        m_programDone = true;
    });
}

void App::pollProgramUpdate()
{
    if (!m_programUpdating) return;
    {
        std::lock_guard lock(m_programMutex);
        if (!m_programDone) return;
    }
    m_programThread.join();
    m_programUpdating = false;
    m_programOk = m_programResult.ok;
    m_programMessage = m_programResult.message;
}

// ----- Tasks ------------------------------------------------------------------

bool App::startTask(TaskKind kind, const std::string& title, const std::string& command)
{
    if (m_task && m_task->running()) {
        return false;
    }
    const Shell* shell = currentShell();
    if (!shell || !repoValid()) {
        appendLog("Cannot start: choose the patcher folder and a shell first.");
        return false;
    }

    fs::path scriptFile = repoPath() / ".patcher-gui-run.sh";
    std::string script = scriptPrelude() + "echo " + shellQuote("$ " + command) + "\n" + command + "\n";
    if (!writeFile(scriptFile, script)) {
        appendLog("Cannot write " + pathToUtf8(scriptFile));
        return false;
    }

    m_log.clear();
    m_firstError.clear();
    m_logFollow = true;
    m_stages.clear();
    m_stage = -1;
    m_taskCancelled = false;
    m_taskSeconds = 0;
    m_task = std::make_unique<Process>();
    if (!m_task->start(shellArgv(*shell, scriptFile), repoPath())) {
        appendLog(m_task->error());
        m_task.reset();
        return false;
    }
    m_taskKind = kind;
    m_taskTitle = title;
    m_taskStart = std::chrono::steady_clock::now();
    m_installOk = false;
    m_installMessage.clear();
    return true;
}

void App::startBuild()
{
    const std::string command = buildCommand();
    const int titles = matchingTitles();
    if (!startTask(TaskKind::Build, "Building", command)) {
        m_logOpen = true;
        return;
    }
    if (m_settings.buildPayload) m_stages.push_back({"Making payloads!", "Game payloads", titles, 0, 1.0f * static_cast<float>(titles)});
    if (m_settings.buildStage1) m_stages.push_back({"Making stage1!", "Loader (stage 1)", 0, 0, 2.0f});
    if (m_settings.buildPatch) m_stages.push_back({"Generating patches!", "Gecko codes", titles, 0, 0.1f * static_cast<float>(titles)});
    if (m_settings.buildExploit) m_stages.push_back({"Making exploit!", "Mario Kart Wii SBCM", 0, 0, 2.0f});
}

// readProgress follows the build: make.sh announces each stage, and the
// scripts print the title of every game they work on.
void App::readProgress(const std::string& line)
{
    for (size_t i = 0; i < m_stages.size(); ++i) {
        if (line == m_stages[i].marker) {
            m_stage = static_cast<int>(i);
            return;
        }
    }
    if (m_stage >= 0 && m_titles.contains(line)) {
        Stage& stage = m_stages[static_cast<size_t>(m_stage)];
        stage.done = std::min(stage.done + 1, stage.total);
    }
}

float App::progressFraction() const
{
    float total = 0, done = 0;
    for (size_t i = 0; i < m_stages.size(); ++i) {
        const Stage& stage = m_stages[i];
        total += stage.weight;
        if (static_cast<int>(i) < m_stage) done += stage.weight;
        else if (static_cast<int>(i) == m_stage && stage.total > 0) done += stage.weight * static_cast<float>(stage.done) / static_cast<float>(stage.total);
    }
    return total > 0 ? done / total : 0.0f;
}

void App::pollTask()
{
    if (!m_task) {
        return;
    }
    for (const std::string& line : m_task->takeLines()) {
        appendLog(line);
        readProgress(trim(line));
    }
    if (m_task->running()) {
        m_taskSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_taskStart).count();
        return;
    }
    m_task->wait();
    for (const std::string& line : m_task->takeLines()) {
        appendLog(line);
    }
    m_lastExitCode = m_task->exitCode();
    m_lastTask = m_taskKind;
    appendLog(m_lastExitCode == 0 ? "Finished." : m_taskCancelled ? "Cancelled." : "Failed with exit code " + std::to_string(m_lastExitCode) + ".");
    if (m_lastExitCode != 0 && !m_taskCancelled) {
        m_logOpen = true; // the reason is in the output
    }
    if (m_lastTask == TaskKind::Build && m_lastExitCode == 0 && m_settings.rebuild &&
        m_settings.buildPayload && m_settings.buildStage1 && m_settings.buildPatch) {
        m_settings.rebuild = false;
        markDirty();
    }

    std::error_code ignored;
    fs::remove(repoPath() / ".patcher-gui-run.sh", ignored);
    m_task.reset();
    m_taskKind = TaskKind::None;
    changed();
}

// ----- Status of the build ----------------------------------------------------

App::KeyStatus App::keyStatus() const
{
    KeyStatus status;
    if (!repoValid()) {
        return status;
    }
    fs::path repo = repoPath();
    status.privateKey = fs::exists(repo / "misc" / "private-key-OUT.pem");
    status.distKey = fs::exists(repo / "dist" / "private-key.pem");
    status.distMatches = status.privateKey && status.distKey &&
                         sameFileContent(repo / "misc" / "private-key-OUT.pem", repo / "dist" / "private-key.pem");
    fs::path generated = repo / "misc" / "wwfcPayloadPublicKey-OUT.hpp";
    std::error_code error;
    if (fs::exists(generated) && fs::file_size(generated, error) > 0) {
        status.publicKeyMatches = sameFileContent(generated, repo / "include" / "wwfcPayloadPublicKey.hpp");
    }
    return status;
}

App::BuildOutput App::buildOutput() const
{
    BuildOutput output;
    if (!repoValid()) {
        return output;
    }
    fs::path repo = repoPath();
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(repo / "dist" / "binary", error)) {
        if (entry.path().extension() == ".bin") {
            ++output.payloads;
        }
    }
    output.stage1 = fs::exists(repo / "dist" / "stage1.bin");
    output.key = fs::exists(repo / "dist" / "private-key.pem");
    for (const auto& entry : fs::directory_iterator(repo / "exploit" / "sbcm", error)) {
        if (entry.path().extension() == ".bin") {
            ++output.sbcm;
        }
    }
    return output;
}

// serverHasBuild compares the server's payload folder with the build. The
// loader and one payload are enough: every build changes them all.
bool App::serverHasBuild() const
{
    if (m_settings.serverRemote || m_settings.serverDir.empty() || !repoValid()) {
        return false;
    }
    const fs::path dist = repoPath() / "dist";
    const fs::path payload = pathFromUtf8(m_settings.serverDir) / "payload";
    if (!sameFileContent(dist / "stage1.bin", payload / "stage1.bin") || !fs::exists(payload / "private-key.pem")) {
        return false;
    }
    std::error_code error;
    fs::path sample;
    for (const auto& entry : fs::directory_iterator(dist / "binary", error)) {
        if (entry.path().extension() == ".bin" && entry.path() > sample) {
            sample = entry.path();
        }
    }
    return !sample.empty() && sameFileContent(sample, payload / "binary" / sample.filename());
}

void App::changed()
{
    m_statusStale = true;
}

// refreshStatus reads the folders again when something changed, and once a
// second because the user may change files outside this program.
void App::refreshStatus()
{
    const auto now = std::chrono::steady_clock::now();
    if (!m_statusStale && now - m_statusRead < std::chrono::seconds(1)) {
        return;
    }
    m_statusStale = false;
    m_statusRead = now;

    Status status;
    status.repoValid = repoValid();
    if (status.repoValid) {
        std::error_code error;
        status.gitClone = fs::exists(repoPath() / ".git", error);
        status.crlf = makeScriptHasCRLF();
        status.sourceVersion = patcherSourceVersion(repoPath());
        status.sourceOutdated = status.sourceVersion.empty() || isNewerVersion(kPatcherVersion, status.sourceVersion);
        if (m_titles.empty()) {
            loadTitles();
        }
    }
    refreshGecko();
    status.keys = keyStatus();
    status.output = buildOutput();
    status.domainProblem = buildDomainProblem();
    if (!m_settings.serverDir.empty()) {
        std::error_code error;
        const fs::path server = pathFromUtf8(m_settings.serverDir);
        status.serverFolder = fs::exists(server / "config.yml", error) || fs::exists(server / "config.yaml", error);
    }
    status.installed = serverHasBuild();
    m_status = std::move(status);
}

bool App::requirementsDone() const
{
    return m_requirements.ready() && m_status.repoValid && !m_status.crlf;
}

bool App::buildDone() const
{
    return m_status.output.stage1 && m_status.output.payloads > 0 && m_status.domainProblem.empty() && !m_settings.rebuild;
}

void App::loadTitles()
{
    m_titles.clear();
    std::istringstream lines(readFile(repoPath() / "gamedefs.csv").value_or(""));
    std::string line;
    std::getline(lines, line); // the header
    while (std::getline(lines, line)) {
        const std::string title = trim(line.substr(0, line.find(',')));
        if (title.size() >= 5) {
            m_titles.insert(title);
        }
    }
}

int App::matchingTitles() const
{
    return static_cast<int>(std::count_if(m_titles.begin(), m_titles.end(),
                                          [&](const std::string& title) { return title.rfind(m_settings.gameFilter, 0) == 0; }));
}

void App::refreshGecko()
{
    m_geckoFiles.clear();
    if (!repoValid()) {
        m_geckoSelected.clear();
        m_geckoContent.clear();
        return;
    }
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(repoPath() / "patch" / "build", error)) {
        if (entry.path().extension() == ".txt") {
            m_geckoFiles.push_back(pathToUtf8(entry.path().stem()));
        }
    }
    std::sort(m_geckoFiles.begin(), m_geckoFiles.end(), [](const std::string& a, const std::string& b) {
        const std::string first = gameTitle(a), second = gameTitle(b);
        if (first.empty() != second.empty()) return second.empty();
        return first != second ? first < second : a < b;
    });
    if (!m_geckoSelected.empty()) {
        if (std::find(m_geckoFiles.begin(), m_geckoFiles.end(), m_geckoSelected) != m_geckoFiles.end()) {
            m_geckoContent = readFile(repoPath() / "patch" / "build" / pathFromUtf8(m_geckoSelected + ".txt")).value_or("");
        } else {
            m_geckoSelected.clear();
            m_geckoContent.clear();
        }
    }
}

// installBlocker says why the build cannot go to the server yet.
std::string App::installBlocker() const
{
    if (!m_status.repoValid) return "Choose the patcher folder first (Requirements).";
    if (!domainValid()) return "Enter the domain first (Server).";
    if (!m_status.output.stage1 || m_status.output.payloads == 0) return "Build the patches first.";
    if (!m_status.output.key || !m_status.keys.distMatches) return "The signing key of the build is not the current one. Build again.";
    if (!m_status.domainProblem.empty()) return "The build is for another domain. Build again.";
    if (m_settings.rebuild) return "The key or the patcher files changed. Build again.";
    return {};
}

// copyBuild copies the build as the server expects it, as described in the
// README: dist/ → payload/, exploit/sbcm/*.bin → payload/sbcm/.
bool App::copyBuild(const fs::path& payload, std::string& message)
{
    const fs::path repo = repoPath();
    const fs::path dist = repo / "dist";
    if (!fs::exists(dist / "stage1.bin") || !fs::exists(dist / "private-key.pem")) {
        message = "The build is not complete: build the loader and the payloads first.";
        return false;
    }
    if (const std::string problem = buildDomainProblem(); !problem.empty()) {
        message = problem + " Build again before installing.";
        return false;
    }
    for (const std::string& name : m_geckoFiles) {
        const auto code = readFile(repo / "patch" / "build" / pathFromUtf8(name + ".txt"));
        if (!code || asciiLower(geckoServerDomain(*code)) != asciiLower(m_settings.domain)) {
            message = "The Gecko code " + name + " is missing or uses another domain. Build all Gecko codes again before installing.";
            return false;
        }
    }

    std::error_code error;
    fs::create_directories(payload / "sbcm", error);
    if (error) {
        message = "Cannot create " + pathToUtf8(payload) + ": " + error.message();
        return false;
    }
    int copied = 0;
    auto copy = [&](const fs::path& from, const fs::path& to) {
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, error);
        if (error) {
            message = "Cannot copy " + pathToUtf8(from) + ": " + error.message();
            return false;
        }
        ++copied;
        return true;
    };
    for (const auto& entry : fs::recursive_directory_iterator(dist, error)) {
        const fs::path target = payload / fs::relative(entry.path(), dist);
        if (entry.is_directory()) {
            fs::create_directories(target, error);
        } else if (!copy(entry.path(), target)) {
            return false;
        }
    }
    // Gecko patches request /w1; the build currently emits one stage 1 binary.
    // Preserve an explicitly built v1 file if a future patcher supplies one.
    if (!fs::exists(dist / "stage1v1.bin") && !copy(dist / "stage1.bin", payload / "stage1v1.bin")) {
        return false;
    }
    for (const auto& entry : fs::directory_iterator(repo / "exploit" / "sbcm", error)) {
        if (entry.path().extension() == ".bin" && !copy(entry.path(), payload / "sbcm" / entry.path().filename())) {
            return false;
        }
    }
    message = std::to_string(copied) + " files copied to " + pathToUtf8(payload) + ".";
    return true;
}

// installNow copies the build to the server folder or, for a server on
// another computer, to a folder that is ready to upload.
void App::installNow()
{
    m_installOk = false;
    m_installMessage = installBlocker();
    if (!m_installMessage.empty()) {
        return;
    }
    fs::path target;
    if (m_settings.serverRemote) {
        if (hasFolderPicker()) {
            const auto chosen = pickFolder("Choose where to save the payload folder", m_uploadFolder.empty() ? executableDir() : m_uploadFolder);
            if (!chosen) {
                return;
            }
            m_uploadFolder = *chosen;
        } else {
            m_uploadFolder = executableDir() / "upload";
        }
        target = m_uploadFolder / "payload";
    } else {
        const fs::path server = pathFromUtf8(m_settings.serverDir);
        std::error_code error;
        if (m_settings.serverDir.empty() || !fs::is_directory(server, error)) {
            m_installMessage = "Choose the server folder first (the one with config.yml).";
            return;
        }
        target = server / "payload";
    }
    m_installOk = copyBuild(target, m_installMessage);
    changed();
}

// buildCommand is the make.sh call for the chosen options, the same command
// the patcher README describes.
std::string App::buildCommand() const
{
    std::string command = "bash ./make.sh";
    if (m_settings.clean || m_settings.rebuild || !m_status.domainProblem.empty()) command += " --clean";
    if (!m_status.keys.privateKey) command += " --keys";
    if (m_settings.buildPayload) command += " --payload";
    if (m_settings.buildStage1) command += " --stage1";
    if (m_settings.buildPatch) command += " --patch";
    if (m_settings.buildExploit) command += " --exploit";
    command += " -- -j" + std::to_string(m_settings.jobs) + " " + shellQuote("-DWWFC_DOMAIN=\"" + m_settings.domain + "\"");
    if (!m_settings.gameFilter.empty()) {
        command += " -g" + m_settings.gameFilter;
    }
    return command;
}

std::string App::buildDomainProblem() const
{
    if (!repoValid() || !domainValid()) return {};
    const fs::path stage1 = repoPath() / "dist" / "stage1.bin";
    if (fs::exists(stage1)) {
        const auto binary = readFile(stage1);
        const std::string built = binary ? stage1ServerDomain(*binary) : "";
        if (asciiLower(built) != asciiLower(m_settings.domain)) {
            return "The last build is for " + (built.empty() ? std::string("an unknown domain") : built) +
                   ", but the server is set to " + m_settings.domain + ".";
        }
    }
    if (!m_geckoFiles.empty()) {
        const auto code = readFile(repoPath() / "patch" / "build" / pathFromUtf8(m_geckoFiles.front() + ".txt"));
        const std::string built = code ? geckoServerDomain(*code) : "";
        if (asciiLower(built) != asciiLower(m_settings.domain)) {
            return "The Gecko codes are for " + (built.empty() ? std::string("an unknown domain") : built) +
                   ", but the server is set to " + m_settings.domain + ".";
        }
    }
    return {};
}

std::string App::buildBlocker() const
{
    const bool all = m_settings.buildPayload && m_settings.buildStage1 && m_settings.buildPatch;
    if (m_sourceInstalling || m_programUpdating) return "Wait until the update is done.";
    if (!m_status.repoValid) return "Choose the patcher folder first (Requirements).";
    if (m_status.crlf) return "make.sh needs a fix first (Requirements).";
    if (!m_requirements.ready()) return m_checking || !m_requirements.checked ? "Checking the tools..." : "A tool is missing (Requirements).";
    if (!domainValid()) return "Enter the domain first (Server).";
    if (!all && !m_status.domainProblem.empty()) return "The domain changed: select payloads, loader and Gecko codes.";
    if (!all && m_settings.rebuild) return "The key or the patcher files changed: select payloads, loader and Gecko codes.";
    if (!all && !m_settings.buildExploit) return "Choose at least one thing to build.";
    if (matchingTitles() == 0) return "No game starts with " + m_settings.gameFilter + ".";
    return {};
}

void App::runAction()
{
    m_pendingAction = true;
}

void App::showPage(const std::string& name)
{
    if (name == "requirements") openPage(Page::Requirements);
    else if (name == "server") openPage(Page::Server);
    else if (name == "keys") openPage(Page::Keys);
    else if (name == "build") openPage(Page::Build);
    else if (name == "install") openPage(Page::Install);
    else if (name == "updates") openPage(Page::Updates);
    else if (name == "gecko") {
        openPage(Page::Gecko);
        refreshGecko();
        if (!m_geckoFiles.empty()) {
            const bool found = std::find(m_geckoFiles.begin(), m_geckoFiles.end(), "RMCPD00") != m_geckoFiles.end();
            selectGecko(found ? "RMCPD00" : m_geckoFiles.front());
        }
    }
}
