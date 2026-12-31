#pragma once

#include "markdown.hpp"
#include "platform.hpp"
#include "process.hpp"
#include "self_update.hpp"
#include "source_install.hpp"
#include "ui.hpp"
#include "update_checker.hpp"

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

// Settings are kept in patcher-gui.ini next to the program.
struct Settings {
    std::string repo;
    std::string shell;
    std::string domain;
    std::string serverDir;
    bool serverRemote = false; // the server runs on another computer
    int jobs = 8;
    bool buildPayload = true;
    bool buildStage1 = true;
    bool buildPatch = true;
    bool buildExploit = true;
    bool clean = false;
    bool rebuild = false; // the patcher files changed after the last build
    std::string gameFilter;

    void load(const std::filesystem::path& file);
    void save(const std::filesystem::path& file) const;
};

// Requirements is the result of the environment check.
struct Requirements {
    bool checked = false;
    bool shellOk = false;
    std::string shellError;
    std::string devkitPPC;
    std::string gcc;
    std::string python;
    bool pythonOk = false;
    std::string cryptography;
    std::string curl;

    bool ready() const
    {
        return shellOk && !devkitPPC.empty() && pythonOk && !cryptography.empty();
    }
};

enum class Page {
    Requirements,
    Server,
    Keys,
    Build,
    Install,
    Gecko,
    Updates,
};

enum class TaskKind {
    None,
    Build,
    Keys,
    Clean,
};

class App
{
public:
    App();
    ~App();

    // frame draws the whole window; called once per frame.
    void frame();

    // showPage opens a page by name (requirements, server, keys, build,
    // install, gecko, updates); used by --page.
    void showPage(const std::string& name);

    // runAction starts the main action of the current page (build, server
    // test, install, update) once the requirements are known; used by --run.
    void runAction();

    // busy is true while the environment check or a task is running, or an
    // action requested with runAction has not started yet.
    bool busy() const
    {
        return m_checking || m_sourceInstalling || m_serverTesting || m_programUpdating || m_task != nullptr || m_pendingAction ||
               (m_updateChecking && m_page == Page::Updates);
    }

    // lastExitCode is the exit code of the last finished task.
    int lastExitCode() const
    {
        return m_lastExitCode;
    }

    // restartRequested is true when the user wants to start the new version
    // that an update put in the place of programPath.
    bool restartRequested() const
    {
        return m_restartRequested;
    }
    const std::filesystem::path& programPath() const
    {
        return m_program;
    }

private:
    // ----- Drawing (pages.cpp) -----

    void drawSidebar();
    void drawPage();
    void drawFooter();
    void drawRequirements();
    void drawServer();
    void drawKeys();
    void drawBuild();
    void drawBuildProgress();
    void drawInstall();
    void drawGecko();
    void drawUpdates();
    void drawOutput(float height);
    void openPage(Page page);
    void openAdjacentPage(int direction);
    void copyText(const std::string& text);
    bool justCopied() const;
    std::string geckoCode() const;
    void selectGecko(const std::string& name);

    // ----- Status of the patcher folder -----

    struct KeyStatus {
        bool privateKey = false;
        bool distKey = false;
        bool distMatches = false;
        bool publicKeyMatches = true;
    };
    struct BuildOutput {
        int payloads = 0;
        bool stage1 = false;
        bool key = false;
        int sbcm = 0;
    };
    // Status is read from the disk about once a second, not in every frame.
    struct Status {
        bool repoValid = false;
        bool gitClone = false;
        bool crlf = false;
        std::string sourceVersion;
        bool sourceOutdated = false;
        KeyStatus keys;
        BuildOutput output;
        std::string domainProblem;
        bool serverFolder = false; // config.yml found
        bool installed = false;    // the server has this build
    };
    void refreshStatus();
    void changed(); // reads the status again before the next frame
    bool requirementsDone() const;
    bool buildDone() const;

    bool repoValid() const;
    std::filesystem::path repoPath() const;
    const Shell* currentShell() const;
    bool domainValid() const;
    std::string buildCommand() const;
    std::string buildBlocker() const;
    std::string buildDomainProblem() const;
    bool makeScriptHasCRLF() const;
    void fixMakeScript();
    void findRepo();
    KeyStatus keyStatus() const;
    BuildOutput buildOutput() const;
    bool serverHasBuild() const;
    void refreshGecko();
    void loadTitles();
    int matchingTitles() const;
    std::string installBlocker() const;
    bool copyBuild(const std::filesystem::path& payload, std::string& message);
    void installNow();
    void markDirty()
    {
        m_settingsDirty = true;
    }

    // ----- Background work -----

    void startCheck();
    void pollCheck();
    void startSourceInstall(bool update);
    void updateSource()
    {
        startSourceInstall(true);
    }
    void pollSourceInstall();
    void startServerTest();
    void pollServerTest();
    void startUpdateCheck();
    void pollUpdateCheck();
    void startProgramUpdate();
    void pollProgramUpdate();
    bool startTask(TaskKind kind, const std::string& title, const std::string& command);
    void startBuild();
    void pollTask();
    void readProgress(const std::string& line);
    float progressFraction() const;
    std::string scriptPrelude() const;
    void appendLog(const std::string& line);

    Settings m_settings;
    std::filesystem::path m_program;
    std::filesystem::path m_settingsFile;
    bool m_settingsDirty = false;
    std::vector<Shell> m_shells;
    int m_shellsToTry = -1; // shells left to test when the user has not chosen one
    Page m_page = Page::Requirements;
    bool m_scrollToTop = false;

    Status m_status;
    bool m_statusStale = true;
    std::chrono::steady_clock::time_point m_statusRead{};

    // Environment check, run on a thread.
    std::mutex m_checkMutex;
    std::thread m_checkThread;
    bool m_checking = false;
    bool m_checkDone = false;
    CaptureResult m_checkResult;
    Requirements m_requirements;

    // Download and update of the patcher files.
    std::mutex m_sourceMutex;
    std::thread m_sourceThread;
    bool m_sourceInstalling = false;
    bool m_sourceUpdating = false;
    bool m_sourceDone = false;
    SourceInstallResult m_sourceResult;
    std::string m_sourceMessage;
    bool m_sourceOk = false;

    // The HTTP checks use the host OS, not WSL or MSYS2, because the server
    // may be running on Windows while the build shell has a separate network.
    struct Check {
        ui::State state = ui::State::Idle;
        std::string title;
        std::string detail;
    };
    static std::vector<Check> testServer(const std::string& domain);
    std::mutex m_serverTestMutex;
    std::thread m_serverTestThread;
    bool m_serverTesting = false;
    bool m_serverTestDone = false;
    std::vector<Check> m_serverTestResult;
    std::vector<Check> m_serverTest;

    // Release checks run on a worker so the GUI stays responsive offline.
    std::mutex m_updateMutex;
    std::thread m_updateThread;
    bool m_updateChecking = false;
    bool m_updateDone = false;
    UpdateCheckResult m_updateFresh;
    UpdateCheckResult m_update;
    std::vector<markdown::Block> m_releaseNotes;
    std::chrono::steady_clock::time_point m_lastUpdateCheck{};

    // Installation of a new version of this program.
    std::mutex m_programMutex;
    std::thread m_programThread;
    bool m_programUpdating = false;
    bool m_programDone = false;
    SelfUpdateResult m_programResult;
    std::string m_programMessage;
    bool m_programOk = false; // the new version waits for a restart
    bool m_restartRequested = false;

    // The running task (build, keys, …) and its output.
    std::unique_ptr<Process> m_task;
    TaskKind m_taskKind = TaskKind::None;
    std::string m_taskTitle;
    std::chrono::steady_clock::time_point m_taskStart;
    double m_taskSeconds = 0;
    bool m_taskCancelled = false;
    int m_lastExitCode = 0;
    TaskKind m_lastTask = TaskKind::None;
    std::vector<std::string> m_log;
    std::string m_firstError; // the first line of the output with an error
    bool m_logOpen = false;
    bool m_logFollow = true;
    bool m_logScrollPending = false;

    // How far the build is, read from what make.sh prints.
    struct Stage {
        std::string marker; // the line that starts the stage
        std::string title;
        int total = 0;
        int done = 0;
        float weight = 1;
    };
    std::vector<Stage> m_stages;
    int m_stage = -1;

    // Results shown on the pages.
    std::string m_installMessage;
    bool m_installOk = false;
    std::filesystem::path m_uploadFolder;
    bool m_confirmKeys = false;
    bool m_pendingAction = false;
    std::chrono::steady_clock::time_point m_copiedAt{};
    std::string m_copied;

    // Widths and heights of the draggable panels.
    float m_sidebarWidth = 264.0f;
    float m_logHeight = 230.0f;
    float m_geckoWidth = 330.0f;

    // The titles of gamedefs.csv, for the build progress.
    std::set<std::string> m_titles;
    bool m_customGames = false;

    // Gecko codes, sorted by game title.
    std::vector<std::string> m_geckoFiles;
    std::string m_geckoFilter;
    std::string m_geckoSelected;
    std::string m_geckoContent;
};

// Helpers shared by app.cpp and pages.cpp.
std::string gameTitle(const std::string& code);
const char* regionName(const std::string& code);
std::string asciiLower(std::string value);
