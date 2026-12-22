#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "csgo_session.h"
#include "demo_kind.h"
#include "events.h"
#include "history_cache.h"
#include "hud_contract.h"
#include "hud_history_file.h"
#include "hud_shot_index.h"
#include "player.h"
#include "plugin_hash.generated.h"
#include "session.h"
#include "status.h"
#include "summary.h"
#include "vdf.h"
#include "win.h"

namespace {

HANDLE g_stopRequested = nullptr;
HANDLE g_finished = nullptr;
bool g_isEvents = false;
HANDLE g_answered = nullptr;
LONG g_answerIsYes = 0;
LONG g_inputClosed = 0;
HANDLE g_session = nullptr;

constexpr int kLockWaitAfterCs2Seconds = 60;
constexpr int kLockWaitSeconds = 10;

void SayAs(const char* kind, const std::string& text) {
    if (g_isEvents) {
        printf("%s", EventLines(kind, text).c_str());
    } else {
        printf("%s\n", text.c_str());
    }
    fflush(stdout);
}

void Say(const std::string& text) { SayAs(kEventStep, text); }

void SayToWindow(const char* kind, const std::string& text) {
    if (g_isEvents) {
        SayAs(kind, text);
    }
}

constexpr const char* kNeedsWholeDemo = "The panel needs it for TrueView, hits and steps.";

std::string StartingLine(const char* game, const std::vector<std::wstring>& extra) {
    std::string line = std::string("Starting ") + game;
    for (size_t i = 0; i < extra.size(); i++) {
        line += (i == 0 ? " with " : " ") + Narrow(extra[i]);
    }
    return line + ".";
}

void SayRestoreHint(const std::string& text) {
    if (!g_isEvents) {
        SayAs(kEventNotClean, text);
    }
}

void PrintUsage() {
    Say("cs-demo-ui launcher: plays a CS2 or CS:GO demo with the HUD, then removes the HUD from the game.\n"
        "\n"
        "  hud-launcher <demo.dem> [--game <folder>] [--player auto|off|<SteamID64>] [-- <launch options>]\n"
        "  hud-launcher --restore [--game <CS2 folder>]\n"
        "  hud-launcher --settings [--game <CS2 folder>]\n"
        "\n"
        "  <demo.dem>       The demo to play. You can also drag it onto hud-launcher.exe. A CS:GO demo plays in\n"
        "                   CS:GO Legacy.\n"
        "  --game <folder>  The game folder: CS2's holds game\\bin\\win64\\cs2.exe, CS:GO's csgo.exe. Default: "
        "\"game\"\n"
        "                   or \"csgo\" in hud-launcher.ini next to the launcher, else the one Steam installed.\n"
        "  --player <who>   The player the camera follows: auto (the Steam account signed in, the default), off,\n"
        "                   or a SteamID64. Default: \"player\" in hud-launcher.ini, else auto.\n"
        "  --restore        Only remove the HUD an earlier session left in the game, then exit.\n"
        "  --settings       Open the panel's settings file (csdm_settings.json) in Notepad. CS2 must be closed.\n"
        "  --version        Print the SHA-256 of the plugins and hud-history.exe this launcher accepts.\n"
        "  --events         For cs-demo-ui.exe: each line tagged with its kind; stdin takes stop, yes and no.\n"
        "  --wait           Wait for Steam, for CS2 or CS:GO to close, or for FACEIT to close, instead of refusing.\n"
        "  -- ...           More launch options, e.g. -- -sw -width 1280 -height 720. The launcher adds\n"
        "                   +cl_demo_predict 2 (TrueView, the player's own view); -- +cl_demo_predict 0 turns\n"
        "                   it off.\n"
        "\n"
        "Recordings made with startmovie are moved to Videos\\cs-demo-ui when CS2 closes (\"recordings\" in\n"
        "hud-launcher.ini sets another folder).\n"
        "\n"
        "Exit codes: 0 done, the game is back to normal; 1 refused, failed, or the game had to be closed; 2 the HUD "
        "couldn't be removed.");
}

enum class LauncherMode { Session, Restore, Settings, Version, Help };

const struct {
    const wchar_t* flag;
    LauncherMode mode;
} kModeFlags[] = {
    {L"--help", LauncherMode::Help},       {L"-h", LauncherMode::Help},
    {L"/?", LauncherMode::Help},           {L"--version", LauncherMode::Version},
    {L"--restore", LauncherMode::Restore}, {L"--settings", LauncherMode::Settings},
};

const LauncherMode* ModeOf(const std::wstring& argument) {
    for (const auto& flag : kModeFlags) {
        if (argument == flag.flag) {
            return &flag.mode;
        }
    }
    return nullptr;
}

struct Options {
    LauncherMode mode = LauncherMode::Session;
    std::wstring demo;
    std::wstring game;
    bool events = false;
    bool wait = false;
    bool hasPlayer = false;
    std::string player;
    std::vector<std::wstring> extra;
    std::string error;
};

Options ParseOptions(int argc, wchar_t** argv) {
    Options options;
    std::wstring modeFlag;
    for (int i = 1; i < argc; i++) {
        std::wstring argument = argv[i];
        if (argument == L"--") {
            for (int j = i + 1; j < argc; j++) {
                options.extra.push_back(argv[j]);
            }
            break;
        }
        const LauncherMode* mode = ModeOf(argument);
        if (mode != nullptr) {
            if (!modeFlag.empty() && *mode != options.mode) {
                options.error = Narrow(modeFlag) + " and " + Narrow(argument) + " don't go together";
                break;
            }
            options.mode = *mode;
            modeFlag = argument;
        } else if (argument == L"--events") {
            options.events = true;
        } else if (argument == L"--wait") {
            options.wait = true;
        } else if (argument == L"--player") {
            if (i + 1 >= argc) {
                options.error = "--player needs auto, off or a SteamID64";
                break;
            }
            options.hasPlayer = true;
            options.player = Narrow(argv[++i]);
        } else if (argument == L"--game") {
            if (i + 1 >= argc) {
                options.error = "--game needs a folder";
                break;
            }
            options.game = argv[++i];
        } else if (argument.size() > 1 && argument[0] == L'-') {
            options.error = "unknown option " + Narrow(argument);
            break;
        } else if (options.demo.empty()) {
            options.demo = argument;
        } else {
            options.error = "more than one demo given";
            break;
        }
    }
    return options;
}

bool FindSteamFolder(std::wstring* steam) {
    std::wstring path;
    if (!ReadRegistryString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", &path) &&
        !ReadRegistryString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", &path)) {
        return false;
    }
    std::replace(path.begin(), path.end(), L'/', L'\\');
    *steam = FullPath(path);
    return true;
}

std::string ReadLoginUsers() {
    std::wstring steam;
    std::string text, ignored;
    if (!FindSteamFolder(&steam) || !ReadFileBytes(steam + L"\\config\\loginusers.vdf", &text, &ignored)) {
        return "";
    }
    return text;
}

struct SteamGame {
    const char* name;
    const char* appId;
    const wchar_t* installDir;
    const wchar_t* exe;
};

constexpr SteamGame kSteamCs2 = {"CS2", "730", L"Counter-Strike Global Offensive", L"game\\bin\\win64\\cs2.exe"};
constexpr SteamGame kSteamCsgo = {"CS:GO", "4465480", L"csgo legacy", L"csgo.exe"};

bool FindSteamGame(const SteamGame& game, std::wstring* root, std::string* error) {
    std::wstring steam;
    if (!FindSteamFolder(&steam)) {
        *error = std::string("Steam isn't installed (no Steam folder in the registry). Use --game <") + game.name +
                 " folder>.";
        return false;
    }
    std::vector<std::wstring> libraries;
    std::string text, ignored;
    VdfNode folders;
    if (ReadFileBytes(steam + L"\\steamapps\\libraryfolders.vdf", &text, &ignored) &&
        ParseVdf(text, &folders, &ignored)) {
        for (const std::string& library : FindSteamLibraries(folders, game.appId)) {
            libraries.push_back(Widen(library));
        }
    }
    libraries.push_back(steam);
    for (const std::wstring& library : libraries) {
        std::wstring installDir = game.installDir;
        VdfNode manifest;
        if (ReadFileBytes(library + L"\\steamapps\\appmanifest_" + Widen(game.appId) + L".acf", &text, &ignored) &&
            ParseVdf(text, &manifest, &ignored)) {
            const VdfNode* state = FindVdfChild(manifest, "AppState");
            const VdfNode* folder = state != nullptr ? FindVdfChild(*state, "installdir") : nullptr;
            if (folder != nullptr && !folder->isBlock && !folder->value.empty()) {
                installDir = Widen(folder->value);
            }
        }
        std::wstring candidate = FullPath(library + L"\\steamapps\\common\\" + installDir);
        if (FileExists(candidate + L"\\" + game.exe)) {
            *root = candidate;
            return true;
        }
    }
    *error = std::string(game.name) + " isn't installed in any Steam library. Use --game <" + game.name + " folder>.";
    return false;
}

LauncherConfig ReadLauncherConfig() {
    std::string text, ignored;
    if (!ReadFileBytes(ExecutableFolder() + L"\\hud-launcher.ini", &text, &ignored)) {
        return {};
    }
    return ParseLauncherConfig(text);
}

std::wstring ConfigPath(const std::string& value) { return value.empty() ? L"" : FullPath(Widen(value)); }

bool FindGameRoot(const Options& options, const LauncherConfig& config, std::wstring* root, std::string* source,
                  std::string* error) {
    if (!options.game.empty()) {
        *root = FullPath(options.game);
        *source = "--game";
    } else if (!config.game.empty()) {
        *root = ConfigPath(config.game);
        *source = "hud-launcher.ini";
    } else {
        if (!FindSteamGame(kSteamCs2, root, error)) {
            return false;
        }
        *source = "Steam";
    }
    if (!FileExists(MakeGamePaths(*root).exe)) {
        *error = "no game\\bin\\win64\\cs2.exe in " + Narrow(*root);
        return false;
    }
    return true;
}

bool FindCsgoRoot(const Options& options, const LauncherConfig& config, std::wstring* root, std::string* source,
                  std::string* error) {
    if (!options.game.empty()) {
        *root = FullPath(options.game);
        *source = "--game";
    } else if (!config.csgo.empty()) {
        *root = ConfigPath(config.csgo);
        *source = "hud-launcher.ini";
    } else {
        if (!FindSteamGame(kSteamCsgo, root, error)) {
            return false;
        }
        *source = "Steam";
    }
    if (!FileExists(MakeCsgoPaths(*root).exe)) {
        *error = "no csgo.exe in " + Narrow(*root);
        return false;
    }
    return true;
}

bool FindCs2(const Options& options, const LauncherConfig& config, GamePaths* paths) {
    std::wstring root;
    std::string source, error;
    if (!FindGameRoot(options, config, &root, &source, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        return false;
    }
    *paths = MakeGamePaths(root);
    Say("CS2 folder: " + Narrow(paths->root) + " (from " + source + ")");
    return true;
}

std::vector<ProcessInfo> RunningCs2() { return FindProcesses({L"cs2.exe"}); }

std::vector<ProcessInfo> RunningCsgo() { return FindProcesses({L"csgo.exe"}); }

std::vector<ProcessInfo> RunningFrom(const std::wstring& exe) {
    std::vector<ProcessInfo> found;
    for (const ProcessInfo& process : FindProcesses({exe.substr(exe.find_last_of(L'\\') + 1)})) {
        if (process.imagePath.empty() || SamePath(process.imagePath, exe)) {
            found.push_back(process);
        }
    }
    return found;
}

std::vector<ProcessInfo> RunningCs2From(const GamePaths& paths) { return RunningFrom(paths.exe); }

bool IsStopRequested() { return WaitForSingleObject(g_stopRequested, 0) == WAIT_OBJECT_0; }

bool Confirm(const std::string& question) {
    if (g_isEvents) {
        if (InterlockedCompareExchange(&g_inputClosed, 0, 0) != 0 || IsStopRequested()) {
            return false;
        }
        ResetEvent(g_answered);
        SayAs(kEventQuestion, question);
        HANDLE handles[2] = {g_answered, g_stopRequested};
        return WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 &&
               InterlockedCompareExchange(&g_answerIsYes, 0, 0) == 1;
    }
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (GetFileType(input) != FILE_TYPE_CHAR || IsStopRequested()) {
        return false;
    }
    printf("%s [y/N] ", question.c_str());
    fflush(stdout);
    wchar_t answer[16] = {};
    DWORD read = 0;
    ReadConsoleW(input, answer, 15, &read, nullptr);
    return read > 0 && (answer[0] == L'y' || answer[0] == L'Y');
}

void SayClean(const char* game) { SayAs(kEventClean, std::string(game) + " is back to normal."); }

int Restore(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result = CleanUpGameFolder(paths, env, lockWaitSeconds);
    if (result.dllLocked) {
        std::vector<ProcessInfo> hung = RunningCs2From(paths);
        if (!hung.empty() && Confirm("CS2 is still open, so the HUD can't be removed. Close CS2?")) {
            for (const ProcessInfo& process : hung) {
                EndProcess(process.pid);
            }
            result = CleanUpGameFolder(paths, env, kLockWaitSeconds);
        }
    }
    if (result.clean) {
        SayClean("CS2");
        return 0;
    }
    SayAs(kEventNotClean, "The HUD couldn't be removed: " + result.problem);
    SayRestoreHint("Close CS2, then run: hud-launcher --restore");
    return 2;
}

bool SweepLeftovers(const GamePaths& current, const SessionEnv& env) {
    bool ok = true;
    for (const std::wstring& root : FoldersToSweep(current, env)) {
        Say("Removing the HUD an earlier session left in " + Narrow(root) + ".");
        CleanupResult result = CleanUpGameFolder(MakeGamePaths(root), env, kLockWaitSeconds);
        if (result.clean) {
            Say("Removed.");
        } else {
            SayAs(kEventNotClean, "Couldn't remove it: " + result.problem);
        }
        ok = ok && result.clean;
    }
    return ok;
}

bool CheckDemo(const std::wstring& demo, std::string* reason) {
    if (!FileExists(demo)) {
        *reason = "demo not found: " + Narrow(demo);
        return false;
    }
    if (!EndsWithIgnoreCase(demo, L".dem")) {
        *reason = "not a .dem file: " + Narrow(demo);
        return false;
    }
    if (!IsBasicLatin(demo)) {
        *reason = "the game can't play demos from a path with non-English characters: " + Narrow(demo) +
                  ". Move or rename it, e.g. to C:\\demos\\match.dem.";
        return false;
    }
    return true;
}

bool CheckClosed(const std::vector<ProcessInfo>& running, const char* game, std::string* reason, bool* canWait) {
    *canWait = true;
    if (!running.empty()) {
        *reason = std::string(game) + " is already open. Close it first.";
    }
    return running.empty();
}

bool CheckCanStartAny(const std::wstring& demo, std::string* reason, bool* canWait) {
    *canWait = false;
    if (!CheckDemo(demo, reason)) {
        return false;
    }
    std::vector<ProcessInfo> steam = FindProcesses({L"steam.exe", L"steamchina.exe"});
    if (steam.empty()) {
        *reason = "Steam isn't running. Start Steam first.";
        *canWait = true;
        return false;
    }
    for (const ProcessInfo& process : steam) {
        if (GetProcessElevation(process.pid) == Elevation::Yes) {
            *reason = "Steam is running as administrator. Restart Steam normally, then try again.";
            return false;
        }
    }
    std::vector<ProcessInfo> antiCheat = FindProcesses({L"faceitservice.exe", L"faceit.exe", L"eseaclient.exe"});
    if (!antiCheat.empty()) {
        *reason = std::string(_wcsnicmp(antiCheat[0].name.c_str(), L"esea", 4) == 0 ? "ESEA" : "FACEIT") +
                  " is running. Close it first: its anti-cheat blocks the HUD.";
        *canWait = true;
        return false;
    }
    return true;
}

bool CheckCanStart(const GamePaths& paths, const std::wstring& demo, std::string* reason, bool* canWait) {
    if (!CheckCanStartAny(demo, reason, canWait)) {
        return false;
    }
    if (HasCsdmInstall(paths)) {
        *reason =
            "CS Demo Manager's plugin is still in CS2. Close CS2 from CS Demo Manager so it removes it, then "
            "try again.";
        return false;
    }
    return true;
}

struct PluginEnvironment {
    uint64_t followPlayer = 0;
    std::wstring historyFile;
};

bool LaunchGame(const GamePaths& paths, const std::wstring& demo, const std::vector<std::wstring>& extra,
                const PluginEnvironment& plugin, PROCESS_INFORMATION* process, std::string* error) {
    std::wstring commandLine = Cs2CommandLine(paths.exe, demo, extra);
    Say(StartingLine("CS2", extra));
    SetOrRemoveEnv(Widen(kHudEnvFollowPlayer),
                   plugin.followPlayer != 0 ? Widen(std::to_string(plugin.followPlayer)) : L"");
    SetOrRemoveEnv(Widen(kHudEnvHistoryFile), plugin.historyFile);
    DWORD code = 0;
    if (!StartProcess(paths.exe, commandLine, CREATE_SUSPENDED, paths.binFolder, process, &code)) {
        *error = "can't start CS2: " + ErrorText(code);
        return false;
    }
    std::wstring actual;
    if (!GetProcessCommandLine(process->hProcess, &actual, error) || !HasArgument(actual, kInsecure)) {
        EndProcess(process->hProcess);
        CloseHandle(process->hThread);
        CloseHandle(process->hProcess);
        if (error->empty()) {
            *error = "CS2's command line doesn't hold -insecure";
        }
        return false;
    }
    ResumeThread(process->hThread);
    CloseHandle(process->hThread);
    return true;
}

constexpr size_t kHistoryFilesKept = 5;
constexpr DWORD kHistoryNoRepairCode = 3;
constexpr DWORD kHistoryCantWriteCode = 4;

struct HistoryJob {
    std::wstring file;
    HANDLE process = nullptr;
    ULONGLONG started = 0;
    bool isFailed = false;
};

// An empty file when the read can't start, said as a refusal.
HistoryJob StartHistory(const std::wstring& demo, const std::wstring& dataFolder) {
    std::wstring folder = ExecutableFolder();
    std::wstring tool = folder + L"\\hud-history.exe";
    if (!FileExists(tool)) {
        SayAs(kEventRefused, "Error: hud-history.exe is missing next to hud-launcher.exe. Unzip cs-demo-ui again. " +
                                 std::string(kNeedsWholeDemo));
        return {};
    }
    uint64_t size = 0;
    uint64_t lastWrite = 0;
    std::string error;
    std::wstring cache = dataFolder + L"\\history";
    if (!FileSizeAndTime(demo, &size, &lastWrite) || !CreateFolderTree(cache, &error)) {
        SayAs(kEventRefused, "Error: the whole demo can't be read (" +
                                 (error.empty() ? std::string("the file can't be opened") : error) + "). " +
                                 kNeedsWholeDemo);
        return {};
    }
    std::wstring name = HistoryFileName(demo, size, lastWrite, HUD_HISTORY_SHA256);

    std::vector<HistoryCacheEntry> entries;
    for (const std::wstring& entry : ListFolder(cache)) {
        uint64_t entrySize = 0;
        uint64_t entryTime = 0;
        if (FileSizeAndTime(cache + L"\\" + entry, &entrySize, &entryTime)) {
            entries.push_back({entry, entryTime});
        }
    }
    for (const std::wstring& old : HistoryFilesToRemove(entries, kHistoryFilesKept, name, FileTimeNow())) {
        DeleteFileW((cache + L"\\" + old).c_str());
    }

    HistoryJob job;
    job.file = cache + L"\\" + name;
    if (FileExists(job.file)) {
        HudHistoryFile cached;
        if (cached.Open(job.file.c_str(), &error)) {
            SayAs(kEventHistoryReady,
                  "The whole demo was read before: after a seek, the graph shows the seconds before it.");
            return job;
        }
        Say("Reading the demo again: its history file is damaged (" + error + ").");
        error.clear();
        DeleteFileW(job.file.c_str());
    }
    std::wstring commandLine =
        QuoteArgument(tool, true) + L" -demo " + QuoteArgument(demo, true) + L" -out " + QuoteArgument(job.file, true);
    PROCESS_INFORMATION process = {};
    if (!StartVerifiedProcess(tool, HUD_HISTORY_SHA256, commandLine, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                              folder, &process, &error)) {
        SayAs(kEventRefused, "Error: the whole demo can't be read (" + error + "). " + kNeedsWholeDemo);
        return {};
    }
    CloseHandle(process.hThread);
    job.process = process.hProcess;
    job.started = GetTickCount64();
    return job;
}

int PollHistory(HistoryJob* job) {
    if (job->process == nullptr || WaitForSingleObject(job->process, 0) != WAIT_OBJECT_0) {
        return -1;
    }
    DWORD code = 1;
    GetExitCodeProcess(job->process, &code);
    CloseHandle(job->process);
    job->process = nullptr;
    if (code == 0 && FileExists(job->file)) {
        return (int)((GetTickCount64() - job->started + 500) / 1000);
    }
    job->isFailed = true;
    std::string folder = Narrow(job->file.substr(0, job->file.find_last_of(L'\\')));
    SayAs(kEventRefused, code == kHistoryCantWriteCode
                             ? "Error: what was read from the demo couldn't be saved in " + folder +
                                   ", so CS2 was closed. Is the disk full? " + kNeedsWholeDemo
                             : std::string("Error: the whole demo couldn't be read, so CS2 was closed. ") +
                                   kNeedsWholeDemo + " A newer cs-demo-ui may read it.");
    return -1;
}

void StopHistory(HistoryJob* job) {
    if (job->process == nullptr) {
        return;
    }
    EndProcess(job->process);
    CloseHandle(job->process);
    job->process = nullptr;
    DeleteFileW((job->file + kHistoryPartialSuffix).c_str());
}

struct PlayableCopy {
    std::wstring path;
    ~PlayableCopy() {
        if (!path.empty()) {
            DeleteFileW(path.c_str());
            for (const wchar_t* suffix : kDemoSideFiles) {
                DeleteFileW((path + suffix).c_str());
            }
        }
    }
};

void MakePlayableCopy(const std::wstring& demo, const std::wstring& dataFolder, PlayableCopy* copy) {
    std::wstring copies = dataFolder + L"\\playable";
    size_t slash = demo.find_last_of(L"\\/");
    if (slash != std::wstring::npos && EqualsIgnoreCase(demo.substr(0, slash), copies)) {
        return;
    }
    SweepPlayableCopies(copies, demo);
    std::wstring folder = ExecutableFolder();
    std::wstring tool = folder + L"\\hud-history.exe";
    if (!FileExists(tool)) {
        return;
    }
    std::string error;
    if (!CreateFolderTree(copies, &error)) {
        SayAs(kEventWarning, "Couldn't check whether this demo crashes CS2: " + error);
        return;
    }
    std::wstring path = copies + L"\\" + (slash == std::wstring::npos ? demo : demo.substr(slash + 1));
    bool isBesideDemo = !IsBasicLatin(path);
    if (isBesideDemo) {
        path = UnusedCopyBesideDemo(demo);
        if (!NoteCopyBesideDemo(copies, path, &error)) {
            SayAs(kEventWarning, "Couldn't check whether this demo crashes CS2: " + error);
            return;
        }
    }
    std::wstring commandLine = QuoteArgument(tool, true) + L" -demo " + QuoteArgument(demo, true) + L" -repair-to " +
                               QuoteArgument(path, true);
    PROCESS_INFORMATION process = {};
    if (!StartVerifiedProcess(tool, HUD_HISTORY_SHA256, commandLine, CREATE_NO_WINDOW, folder, &process, &error)) {
        SayAs(kEventWarning, "Couldn't check whether this demo crashes CS2: " + error);
        return;
    }
    CloseHandle(process.hThread);
    HANDLE handles[2] = {g_stopRequested, process.hProcess};
    if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0) {
        EndProcess(process.hProcess);
        CloseHandle(process.hProcess);
        DeleteFileW((path + L".partial").c_str());
        return;
    }
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    bool isWritten = code == 0 && FileExists(path);
    if (isBesideDemo && !isWritten) {
        ForgetCopyBesideDemo(copies, path);
    }
    if (code == kHistoryNoRepairCode) {
        return;
    }
    if (!isWritten) {
        SayAs(kEventWarning, "CS2 may crash right after loading this demo: a fixed copy couldn't be made.");
        return;
    }
    copy->path = path;
    for (const wchar_t* suffix : kDemoSideFiles) {
        if (FileExists(demo + suffix)) {
            CopyFileW((demo + suffix).c_str(), (path + suffix).c_str(), FALSE);
        }
    }
    SayAs(kEventWarning,
          "This demo would crash CS2 (a fault in some recordings, FACEIT's among them), so CS2 plays a fixed copy. "
          "It's deleted when CS2 closes.");
}

struct LogTail {
    std::wstring path;
    bool hadOldFile = false;
    uint64_t oldFileId = 0;
    bool isReading = false;
    uint64_t fileId = 0;
    uint64_t offset = 0;
    HudLogWatch watch;
};

bool FileIdOf(HANDLE file, uint64_t* id, uint64_t* size) {
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(file, &info)) {
        return false;
    }
    *id = (uint64_t)info.nFileIndexHigh << 32 | info.nFileIndexLow;
    *size = (uint64_t)info.nFileSizeHigh << 32 | info.nFileSizeLow;
    return true;
}

HANDLE OpenShared(const std::wstring& path) {
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

void StartLogTail(LogTail* tail, const std::wstring& path) {
    tail->path = path;
    HANDLE file = OpenShared(path);
    uint64_t size = 0;
    tail->hadOldFile = file != INVALID_HANDLE_VALUE && FileIdOf(file, &tail->oldFileId, &size);
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
}

void PollLogTail(LogTail* tail) {
    HANDLE file = OpenShared(tail->path);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    uint64_t id = 0;
    uint64_t size = 0;
    if (FileIdOf(file, &id, &size) && !(tail->hadOldFile && id == tail->oldFileId)) {
        if (!tail->isReading || id != tail->fileId || size < tail->offset) {
            tail->isReading = true;
            tail->fileId = id;
            tail->offset = 0;
        }
        while (tail->offset < size) {
            char buffer[65536];
            LARGE_INTEGER at;
            at.QuadPart = (LONGLONG)tail->offset;
            DWORD read = 0;
            DWORD want = (DWORD)std::min<uint64_t>(sizeof(buffer), size - tail->offset);
            if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN) || !ReadFile(file, buffer, want, &read, nullptr) ||
                read == 0) {
                break;
            }
            tail->offset += read;
            for (const EventLine& sentence : tail->watch.Feed(std::string(buffer, read))) {
                SayAs(sentence.kind.c_str(), sentence.text);
            }
        }
    }
    CloseHandle(file);
}

enum class WatchEnd { Exited, Stopped, NotInsecure };

constexpr ULONGLONG kRelaunchGraceMs = 3000;

// Not a std::function: there a lambda's RTTI name carries this anonymous namespace's hash of the build folder.
template <typename Poll>
WatchEnd WatchGame(const std::wstring& exe, const char* game, HANDLE child, DWORD childPid, const Poll& poll) {
    std::vector<DWORD> checked = {childPid};
    ULONGLONG quietSince = 0;
    while (true) {
        HANDLE handles[2] = {g_stopRequested, child};
        DWORD wait = WaitForMultipleObjects(child != nullptr ? 2 : 1, handles, FALSE, 1000);
        poll();
        if (wait == WAIT_OBJECT_0) {
            if (child != nullptr) {
                CloseHandle(child);
            }
            return WatchEnd::Stopped;
        }
        if (child != nullptr && wait == WAIT_OBJECT_0 + 1) {
            CloseHandle(child);
            child = nullptr;
        }
        std::vector<ProcessInfo> running = RunningFrom(exe);
        for (const ProcessInfo& process : running) {
            if (std::find(checked.begin(), checked.end(), process.pid) != checked.end()) {
                continue;
            }
            std::wstring commandLine;
            std::string error;
            if (!GetProcessCommandLineById(process.pid, &commandLine, &error) || !HasArgument(commandLine, kInsecure)) {
                SayAs(kEventRefused, std::string(game) +
                                         " was started outside cs-demo-ui while the HUD is in it, so it was closed to "
                                         "keep your account safe.");
                for (const ProcessInfo& other : running) {
                    EndProcess(other.pid);
                }
                if (child != nullptr) {
                    CloseHandle(child);
                }
                return WatchEnd::NotInsecure;
            }
            checked.push_back(process.pid);
        }
        if (child == nullptr && running.empty()) {
            if (quietSince == 0) {
                quietSince = GetTickCount64();
            } else if (GetTickCount64() - quietSince >= kRelaunchGraceMs) {
                return WatchEnd::Exited;
            }
        } else {
            quietSince = 0;
        }
    }
}

constexpr ULONGLONG kPluginLoadWatchMs = 120000;

struct PluginLoadWatch {
    std::wstring dll;
    uint64_t launchFileTime = 0;
    ULONGLONG launchTick = 0;
    bool isBlocked = false;
};

PluginLoadWatch WatchPluginLoad(const std::wstring& dll) { return {dll, FileTimeNow(), GetTickCount64(), false}; }

// A game that Windows refused the plugin hangs before its window opens.
void EndGameIfPluginBlocked(PluginLoadWatch* watch, const std::wstring& exe, const char* game) {
    if (watch->isBlocked || GetTickCount64() - watch->launchTick > kPluginLoadWatchMs) {
        return;
    }
    for (const BlockedLoad& block : BlockedLoadsSince(watch->launchFileTime)) {
        if (!IsDevicePathOf(block.file, watch->dll)) {
            continue;
        }
        watch->isBlocked = true;
        std::wstring file = watch->dll.substr(watch->dll.find_last_of(L'\\') + 1);
        SayAs(kEventRefused, PluginBlockedLine(Narrow(file), Narrow(block.policy), game));
        for (const ProcessInfo& process : RunningFrom(exe)) {
            EndProcess(process.pid);
        }
        return;
    }
}

constexpr ULONGLONG kCloseWaitMs = 15000;

// Asked first: the plugin puts CS2's settings back as the window closes.
void CloseGame(const std::wstring& exe, ULONGLONG* askedAt) {
    if (*askedAt == 0) {
        *askedAt = GetTickCount64();
    }
    bool isLate = GetTickCount64() - *askedAt >= kCloseWaitMs;
    for (const ProcessInfo& process : RunningFrom(exe)) {
        if (isLate) {
            EndProcess(process.pid);
        } else {
            AskToClose(process.pid);
        }
    }
}

template <typename Check>
bool WaitWhileBlocked(const Check& check, std::string reason, const char* game) {
    SayAs(kEventWait, reason);
    while (WaitForSingleObject(g_stopRequested, 1000) != WAIT_OBJECT_0) {
        std::string now;
        bool canWait = false;
        if (check(&now, &canWait)) {
            return true;
        }
        if (!canWait) {
            SayAs(kEventRefused, "Not starting: " + now);
            return false;
        }
        if (now != reason) {
            reason = now;
            SayAs(kEventWait, reason);
        }
    }
    Say(std::string("Stopped before ") + game + " started.");
    return false;
}

template <typename Check>
bool WaitUntilReady(const Check& check, bool waits, const char* game) {
    std::string reason;
    bool canWait = false;
    if (check(&reason, &canWait)) {
        return true;
    }
    if (!waits || !canWait) {
        SayAs(kEventRefused, "Not starting: " + reason);
        return false;
    }
    return WaitWhileBlocked(check, reason, game);
}

// Released when the process ends, also when it's killed.
bool TakeSessionLock() {
    g_session = CreateMutexW(nullptr, FALSE, L"Local\\cs-demo-ui-session");
    if (g_session == nullptr) {
        return true;
    }
    DWORD wait = WaitForSingleObject(g_session, 0);
    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

void OnCommand(const std::string& command) {
    if (command == kCommandStop) {
        SetEvent(g_stopRequested);
    } else if (command == kCommandYes || command == kCommandNo) {
        InterlockedExchange(&g_answerIsYes, command == kCommandYes ? 1 : 0);
        SetEvent(g_answered);
    }
}

DWORD WINAPI ReadCommands(void*) {
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    std::string line;
    char c = 0;
    DWORD read = 0;
    while (input != nullptr && input != INVALID_HANDLE_VALUE && ReadFile(input, &c, 1, &read, nullptr) && read == 1) {
        if (c == '\n') {
            OnCommand(line);
            line.clear();
        } else if (c != '\r') {
            line += c;
        }
    }
    InterlockedExchange(&g_answerIsYes, 0);
    InterlockedExchange(&g_inputClosed, 1);
    SetEvent(g_answered);
    return 0;
}

constexpr const char* kCheckedCs2Version = "1.42.0.2";

int OpenSettings(const GamePaths& paths) {
    const std::wstring& path = paths.settings;
    if (!RunningCs2().empty()) {
        Say("Close CS2 first: it writes " + Narrow(path) + " whenever a setting changes, over any edit.");
        return 1;
    }
    if (!FileExists(path)) {
        Say("No settings yet: " + Narrow(path) + " is written once CS2 plays a demo with the HUD.");
        return 1;
    }
    Say("Opening " + Narrow(path) + " in Notepad. Deleting the file puts every setting back to its default.");
    PROCESS_INFORMATION process = {};
    DWORD code = 0;
    if (!StartProcess(L"", L"notepad.exe " + QuoteArgument(path, true), 0, L"", &process, &code)) {
        Say("Can't start Notepad: " + ErrorText(code));
        return 1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}

std::string Today() {
    SYSTEMTIME now;
    GetLocalTime(&now);
    char date[16];
    snprintf(date, sizeof(date), "%04d-%02d-%02d", now.wYear, now.wMonth, now.wDay);
    return date;
}

void SaySummary(const std::wstring& historyFile, const FollowChoice& follow, const std::wstring& demo,
                const std::wstring& dataFolder) {
    uint64_t steamId = follow.steamId;
    if (steamId == 0) {
        return;
    }
    std::string name = follow.isYou ? "" : "player " + std::to_string(steamId);
    if (historyFile.empty() || !FileExists(historyFile)) {
        Say("No summary of " + SummaryOwner(name) + " shots: the whole demo wasn't read.");
        return;
    }
    HudHistoryFile file;
    std::string error;
    if (!file.Open(historyFile.c_str(), &error)) {
        Say("No summary of " + SummaryOwner(name) + " shots: the whole demo wasn't read.");
        return;
    }
    int row = file.FindPlayer(steamId, 0);
    if (row < 0) {
        return;
    }
    if (!follow.isYou && !file.PlayerName(row).empty()) {
        name = file.PlayerName(row);
    }
    std::vector<HudIndexedBurst> bursts;
    bool reliableSpeeds = false;
    if (!HudIndexBursts(file, row, &bursts, &reliableSpeeds)) {
        Say("No summary of " + SummaryOwner(name) + " shots: the whole demo wasn't read.");
        return;
    }
    if (!reliableSpeeds) {
        Say("Score unavailable. This demo lacks reliable movement data.");
        return;
    }
    DemoSummary summary = SummarizeBursts(bursts, file.TickInterval());
    if (summary.firstShots > 0 && summary.JudgedShots() == 0) {
        Say("Score unavailable. No first shots could be judged.");
        return;
    }
    std::vector<std::string> lines = FormatSummary(summary, name);
    if (lines.empty()) {
        Say(follow.isYou ? std::string("No first shots of yours in this demo's match.")
                         : "No first shots of " + name + " in this demo's match.");
        return;
    }
    Say("");
    for (const std::string& line : lines) {
        SayAs(kEventSummary, line);
    }
    std::string practise = PractiseLine(summary, name);
    if (!practise.empty()) {
        SayAs(kEventPractise, "  " + practise);
    }
    SayToWindow(kEventBreakdown, SummaryBreakdown(summary));

    std::wstring progress = dataFolder + L"\\progress.csv";
    std::string demoName = Narrow(demo.substr(demo.find_last_of(L"\\/") + 1));
    std::string text, readError;
    if (!ReadFileBytes(progress, &text, &readError)) {
        bool hasRowsUnread = FileExists(progress);
        if (hasRowsUnread) {
            Say("  Not added to " + Narrow(progress) + ": it can't be read (" + readError + ").");
            SayToWindow(kEventScore, ScoreText(summary, PooledProgress(), name));
            return;
        }
        text.clear();
    }
    PooledProgress pooled = PoolProgress(text, steamId, demoName, kPooledDemos);
    std::string pooledLine = PooledLine(pooled, name);
    if (!pooledLine.empty()) {
        SayAs(kEventPooled, "  " + pooledLine);
    }
    SayToWindow(kEventScore, ScoreText(summary, pooled, name));
    text =
        ProgressCsvWith(text, ProgressCsvRow(Today(), demoName, file.MapName(), steamId, summary), steamId, demoName);
    if (CreateFolderTree(dataFolder, &error) && WriteFileAtomic(progress, progress + L".tmp", text, &error)) {
        Say("  Added to " + Narrow(progress) + ".");
    } else {
        Say("  Couldn't add it to " + Narrow(progress) + ": " + error);
    }
}

std::string ReadFileStart(const std::wstring& path, size_t bytes) {
    std::string start(bytes, '\0');
    HANDLE file = OpenShared(path);
    DWORD read = 0;
    if (file == INVALID_HANDLE_VALUE || !ReadFile(file, start.data(), (DWORD)bytes, &read, nullptr)) {
        read = 0;
    }
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    start.resize(read);
    return start;
}

int RestoreCsgo(const CsgoPaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result = CleanUpCsgoFolder(paths, env, lockWaitSeconds);
    if (result.dllLocked) {
        std::vector<ProcessInfo> hung = RunningFrom(paths.exe);
        if (!hung.empty() && Confirm("CS:GO is still open, so the HUD can't be removed. Close CS:GO?")) {
            for (const ProcessInfo& process : hung) {
                EndProcess(process.pid);
            }
            result = CleanUpCsgoFolder(paths, env, kLockWaitSeconds);
        }
    }
    if (result.clean) {
        SayClean("CS:GO");
        return 0;
    }
    SayAs(kEventNotClean, "The HUD couldn't be removed: " + result.problem);
    SayRestoreHint("Close CS:GO, then run: hud-launcher --restore");
    return 2;
}

bool SweepCsgoLeftovers(const std::vector<std::wstring>& roots, const SessionEnv& env) {
    bool ok = true;
    for (const std::wstring& root : roots) {
        Say("Removing the HUD an earlier session left in " + Narrow(root) + ".");
        CleanupResult result = CleanUpCsgoFolder(MakeCsgoPaths(root), env, kLockWaitSeconds);
        if (result.clean) {
            Say("Removed.");
        } else {
            SayAs(kEventNotClean, "Couldn't remove it: " + result.problem);
        }
        ok = ok && result.clean;
    }
    return ok;
}

bool LaunchCsgo(const CsgoPaths& paths, const std::wstring& demo, const std::vector<std::wstring>& extra,
                PROCESS_INFORMATION* process, std::string* error) {
    std::wstring commandLine = CsgoCommandLine(paths.exe, demo, extra);
    Say(StartingLine("CS:GO", extra));
    SetOrRemoveEnv(L"SteamAppId", Widen(kSteamCsgo.appId));
    SetOrRemoveEnv(L"SteamGameId", Widen(kSteamCsgo.appId));
    DWORD code = 0;
    if (!StartProcess(paths.exe, commandLine, CREATE_SUSPENDED, paths.root, process, &code)) {
        *error = "can't start CS:GO: " + ErrorText(code);
        return false;
    }
    std::wstring actual;
    if (!GetProcessCommandLine(process->hProcess, &actual, error) || !HasArgument(actual, kInsecure)) {
        EndProcess(process->hProcess);
        CloseHandle(process->hThread);
        CloseHandle(process->hProcess);
        if (error->empty()) {
            *error = "CS:GO's command line doesn't hold -insecure";
        }
        return false;
    }
    ResumeThread(process->hThread);
    CloseHandle(process->hThread);
    return true;
}

int RunCsgo(const Options& options, const LauncherConfig& config, const SessionEnv& env, const std::wstring& demo) {
    std::wstring root;
    std::string source, error;
    if (!FindCsgoRoot(options, config, &root, &source, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        return 1;
    }
    CsgoPaths paths = MakeCsgoPaths(root);
    Say("CS:GO folder: " + Narrow(paths.root) + " (from " + source + ")");
    std::string reason;
    if (!CheckDemo(demo, &reason)) {
        SayAs(kEventRefused, "Not starting: " + reason);
        return 1;
    }
    auto isClosed = [](std::string* why, bool* canWait) { return CheckClosed(RunningCsgo(), "CS:GO", why, canWait); };
    if (!WaitUntilReady(isClosed, options.wait, "CS:GO")) {
        return 1;
    }
    if (!SweepCsgoLeftovers(CsgoFoldersToSweep(paths, env), env)) {
        SayRestoreHint("Fix the problem above, then run: hud-launcher --restore");
        return 2;
    }
    // The game again too: it can be opened while waiting for Steam or FACEIT.
    auto canStart = [&](std::string* why, bool* canWait) {
        return isClosed(why, canWait) && CheckCanStartAny(demo, why, canWait);
    };
    if (!WaitUntilReady(canStart, options.wait, "CS:GO")) {
        return 1;
    }
    if (HasCsdmCsgoInstall(paths)) {
        SayAs(kEventRefused,
              "Not starting: CS Demo Manager's plugin is still in CS:GO. Close CS:GO from CS Demo "
              "Manager so it removes it, then try again.");
        return 1;
    }
    std::wstring pluginSource = ExecutableFolder() + L"\\hud-csgo.dll";
    if (!FileExists(pluginSource)) {
        SayAs(kEventRefused, "Error: hud-csgo.dll is missing next to hud-launcher.exe. Unzip cs-demo-ui again.");
        return 1;
    }
    Say("In CS:GO the panel shows the player you spectate. No steps or summary yet.");
    if (IsStopRequested()) {
        Say("Stopped before CS:GO started.");
        return 1;
    }

    std::string sessionId;
    if (!InstallCsgoSession(paths, pluginSource, HUD_CSGO_PLUGIN_SHA256, env, &sessionId, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        return std::max(RestoreCsgo(paths, env, kLockWaitSeconds), 1);
    }
    SayAs(kEventInstalled, "Added the HUD until the game closes.");
    if (IsStopRequested()) {
        Say("Stopped before CS:GO started.");
        return std::max(RestoreCsgo(paths, env, kLockWaitSeconds), 1);
    }
    PluginLoadWatch load = WatchPluginLoad(paths.dll);
    PROCESS_INFORMATION process = {};
    if (!LaunchCsgo(paths, demo, options.extra, &process, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        return std::max(RestoreCsgo(paths, env, kLockWaitSeconds), 1);
    }
    SayAs(kEventRunning, std::string("CS:GO is running.") +
                             (g_isEvents ? "" : " Keep this window open: it removes the HUD when CS:GO closes."));

    WatchEnd end = WatchGame(paths.exe, "CS:GO", process.hProcess, process.dwProcessId,
                             [&] { EndGameIfPluginBlocked(&load, paths.exe, "CS:GO"); });
    if (end == WatchEnd::Stopped) {
        Say("Stopping. CS:GO keeps running.");
        CleanupResult result = CleanUpCsgoFolder(paths, env, 0);
        if (!result.clean) {
            Say("The HUD stays in CS:GO until it closes. It's removed the next time hud-launcher starts, or run: "
                "hud-launcher --restore");
        }
        return result.clean ? 0 : 2;
    }
    SayAs(kEventClosed, end == WatchEnd::Exited ? "CS:GO closed. Removing the HUD." : "Removing the HUD.");
    int code = RestoreCsgo(paths, env, kLockWaitAfterCs2Seconds);
    if (load.isBlocked || end == WatchEnd::NotInsecure) {
        return std::max(code, 1);
    }
    return code;
}

int Run(int argc, wchar_t** argv) {
    Options options = ParseOptions(argc, argv);
    g_isEvents = options.events;
    if (g_isEvents) {
        g_answered = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE reader = CreateThread(nullptr, 0, ReadCommands, nullptr, 0, nullptr);
        if (reader != nullptr) {
            CloseHandle(reader);
        }
    }
    if (!options.error.empty()) {
        SayAs(kEventRefused, "Error: " + options.error + "\n");
        PrintUsage();
        return 1;
    }
    if (options.mode == LauncherMode::Help) {
        PrintUsage();
        return 0;
    }
    if (options.mode == LauncherMode::Session && options.demo.empty()) {
        PrintUsage();
        return 1;
    }
    SetConsoleTitleW(L"cs-demo-ui: keep this window open while CS2 runs");
    if (options.mode == LauncherMode::Version) {
        Say("cs-demo-ui " HUD_VERSION);
        Say(std::string("hud-launcher accepts server.dll with SHA-256 ") + HUD_PLUGIN_SHA256);
        Say(std::string("hud-launcher accepts hud-csgo.dll with SHA-256 ") + HUD_CSGO_PLUGIN_SHA256);
        Say(std::string("hud-launcher runs hud-history.exe with SHA-256 ") + HUD_HISTORY_SHA256);
        return 0;
    }
    Say("cs-demo-ui " HUD_VERSION);
    if (IsCurrentProcessElevated()) {
        SayAs(kEventRefused, "Error: don't run hud-launcher as administrator. Start it normally.");
        return 1;
    }

    std::wstring dataFolder = HudDataFolder();
    if (dataFolder.empty()) {
        SayAs(kEventRefused, "Error: LOCALAPPDATA isn't set.");
        return 1;
    }
    LauncherConfig config = ReadLauncherConfig();
    if (options.mode == LauncherMode::Settings) {
        GamePaths paths;
        return FindCs2(options, config, &paths) ? OpenSettings(paths) : 1;
    }
    if (!TakeSessionLock()) {
        SayAs(kEventRefused, "Error: cs-demo-ui is already playing a demo. Close that game first.");
        return 1;
    }
    SessionEnv env;
    env.journalFolder = dataFolder + L"\\sessions";
    env.recordingsFolder = ConfigPath(config.recordings);
    if (env.recordingsFolder.empty()) {
        env.recordingsFolder = VideosFolder() + L"\\cs-demo-ui";
    }
    env.say = Say;
    env.sayAs = SayAs;
    SessionEnv csgoEnv = env;
    csgoEnv.journalFolder = dataFolder + L"\\sessions-csgo";

    int csgoRestore = 0;
    if (options.mode == LauncherMode::Restore) {
        std::wstring csgoRoot;
        std::string ignoredSource, ignoredError;
        Options noGame = options;
        noGame.game.clear();
        std::vector<std::wstring> roots;
        if (FindCsgoRoot(noGame, config, &csgoRoot, &ignoredSource, &ignoredError)) {
            roots = CsgoFoldersToSweep(MakeCsgoPaths(csgoRoot), csgoEnv);
        } else {
            roots = JournaledGameRoots(csgoEnv);
        }
        if (!SweepCsgoLeftovers(roots, csgoEnv)) {
            Say("Close CS:GO, then run: hud-launcher --restore");
            csgoRestore = 2;
        }
    } else {
        std::wstring demo = FullPath(options.demo);
        DemoGame game = DemoGameOf(ReadFileStart(demo, kDemoHeaderBytes));
        if (game == DemoGame::Csgo) {
            SetConsoleTitleW(L"cs-demo-ui: keep this window open while CS:GO runs");
            return RunCsgo(options, config, csgoEnv, demo);
        }
        if (game != DemoGame::Cs2 && FileExists(demo)) {
            SayAs(kEventRefused, "Not starting: " + Narrow(demo) + " isn't a CS2 or CS:GO demo" +
                                     (game == DemoGame::OtherSource1 ? " (it's from another Source game)." : "."));
            return 1;
        }
    }

    GamePaths paths;
    if (!FindCs2(options, config, &paths)) {
        return std::max(csgoRestore, 1);
    }
    std::string steamInf;
    std::string versionError;
    if (ReadFileBytes(paths.steamInf, &steamInf, &versionError)) {
        std::string version = Cs2PatchVersion(steamInf);
        std::string versionLine = Cs2VersionLine(version, kCheckedCs2Version);
        if (!versionLine.empty()) {
            SayAs(CompareVersions(version, kCheckedCs2Version) > 0 ? kEventWarning : kEventStep, versionLine);
        }
    }

    auto isClosed = [](std::string* why, bool* canWait) { return CheckClosed(RunningCs2(), "CS2", why, canWait); };
    std::string reason;
    if (options.mode == LauncherMode::Session && !RunningCs2().empty() && !CheckDemo(FullPath(options.demo), &reason)) {
        SayAs(kEventRefused, "Not starting: " + reason);
        return 1;
    }
    if (!WaitUntilReady(isClosed, options.wait, "CS2")) {
        return 1;
    }
    if (!SweepLeftovers(paths, env)) {
        SayRestoreHint("Fix the problem above, then run: hud-launcher --restore");
        return 2;
    }
    if (options.mode == LauncherMode::Restore) {
        SayClean("CS2");
        return csgoRestore;
    }

    std::wstring demo = FullPath(options.demo);
    // CS2 again too: it can be opened while waiting for Steam or FACEIT.
    auto canStart = [&](std::string* why, bool* canWait) {
        return isClosed(why, canWait) && CheckCanStart(paths, demo, why, canWait);
    };
    if (!WaitUntilReady(canStart, options.wait, "CS2")) {
        return 1;
    }
    std::wstring pluginSource = ExecutableFolder() + L"\\server.dll";
    if (!FileExists(pluginSource)) {
        SayAs(kEventRefused, "Error: server.dll is missing next to hud-launcher.exe. Unzip cs-demo-ui again.");
        return 1;
    }

    DWORD activeUser = 0;
    if (!ReadRegistryDword(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser", &activeUser)) {
        activeUser = 0;
    }
    const char* followSource = options.hasPlayer ? "--player" : "hud-launcher.ini";
    FollowSetting followSetting;
    std::string followError;
    if (!ParseFollow(options.hasPlayer ? options.player : config.player, &followSetting, &followError)) {
        SayAs(kEventRefused, std::string("Error: player in ") + followSource + " " + followError + ".");
        return 1;
    }
    uint32_t account = SignedInAccount(activeUser, ReadLoginUsers());
    FollowChoice follow = ChooseFollowPlayer(followSetting, followSource, account);
    if (followSetting.mode == FollowMode::Auto && account == 0) {
        SayAs(kEventWarning,
              "The Steam account signed in wasn't found: the camera follows nobody, and there's no summary. Choose a "
              "player by SteamID64 to get both.");
    }
    if (follow.steamId != 0 && !g_isEvents) {
        Say("The camera follows " + follow.how + " when " + (follow.isYou ? "you're" : "they're") +
            " in the demo (\"player = off\" in hud-launcher.ini turns it off).");
    }
    PlayableCopy playable;
    MakePlayableCopy(demo, dataFolder, &playable);
    if (IsStopRequested()) {
        Say("Stopped before CS2 started.");
        return 1;
    }
    // Checking the demo can take a while.
    if (!WaitUntilReady(canStart, options.wait, "CS2")) {
        return 1;
    }

    HistoryJob history = StartHistory(demo, dataFolder);
    if (history.file.empty()) {
        return 1;
    }
    if (history.process != nullptr) {
        SayAs(kEventHistoryReading, "Reading the whole demo while CS2 starts.");
    }
    std::string sessionId, error;
    if (!InstallSession(paths, pluginSource, HUD_PLUGIN_SHA256, env, &sessionId, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        StopHistory(&history);
        return std::max(Restore(paths, env, kLockWaitSeconds), 1);
    }
    SayAs(kEventInstalled, "Added the HUD until the game closes.");
    if (IsStopRequested()) {
        Say("Stopped before CS2 started.");
        StopHistory(&history);
        return std::max(Restore(paths, env, kLockWaitSeconds), 1);
    }
    LogTail log;
    StartLogTail(&log, paths.log);
    PluginEnvironment plugin;
    plugin.followPlayer = follow.steamId;
    plugin.historyFile = history.file;
    PluginLoadWatch load = WatchPluginLoad(paths.pluginDll);
    PROCESS_INFORMATION process = {};
    if (!LaunchGame(paths, playable.path.empty() ? demo : playable.path, options.extra, plugin, &process, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        StopHistory(&history);
        return std::max(Restore(paths, env, kLockWaitSeconds), 1);
    }
    SayAs(kEventRunning, std::string("CS2 is running.") +
                             (g_isEvents ? "" : " Keep this window open: it removes the HUD when CS2 closes."));

    ULONGLONG closeAskedAt = 0;
    WatchEnd end = WatchGame(paths.exe, "CS2", process.hProcess, process.dwProcessId, [&] {
        int seconds = PollHistory(&history);
        if (seconds >= 0) {
            SayAs(kEventHistoryReady, "Read the whole demo in " + std::to_string(seconds) +
                                          " s: after a seek, the graph shows the seconds before it.");
        }
        if (history.isFailed) {
            CloseGame(paths.exe, &closeAskedAt);
        }
        PollLogTail(&log);
        if (!log.isReading) {
            EndGameIfPluginBlocked(&load, paths.exe, "CS2");
        }
    });
    PollLogTail(&log);
    StopHistory(&history);
    if (end == WatchEnd::Stopped) {
        Say("Stopping. CS2 keeps running.");
        playable.path.clear();
        CleanupResult result = CleanUpGameFolder(paths, env, 0);
        if (!result.clean) {
            Say("The HUD stays in CS2 until it closes. It's removed the next time hud-launcher starts, or run: "
                "hud-launcher --restore");
        }
        return result.clean ? 0 : 2;
    }
    SayAs(kEventClosed, end == WatchEnd::Exited ? "CS2 closed. Removing the HUD." : "Removing the HUD.");
    int code = Restore(paths, env, kLockWaitAfterCs2Seconds);
    if (load.isBlocked || history.isFailed) {
        return std::max(code, 1);
    }
    SaySummary(history.file, follow, demo, dataFolder);
    return end == WatchEnd::NotInsecure ? std::max(code, 1) : code;
}

BOOL WINAPI OnConsoleEvent(DWORD type) {
    SetEvent(g_stopRequested);
    if (type == CTRL_CLOSE_EVENT || type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        // Windows ends the process when this returns.
        WaitForSingleObject(g_finished, 4000);
    }
    return TRUE;
}

void PauseIfOwnConsole() {
    DWORD processes[2] = {};
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (GetConsoleProcessList(processes, 2) != 1 || GetFileType(input) != FILE_TYPE_CHAR || IsStopRequested()) {
        return;
    }
    printf("\nPress Enter to close this window.");
    fflush(stdout);
    wchar_t buffer[8] = {};
    DWORD read = 0;
    ReadConsoleW(input, buffer, 7, &read, nullptr);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    g_stopRequested = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_finished = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(OnConsoleEvent, TRUE);
    int code = Run(argc, argv);
    SetEvent(g_finished);
    if (!g_isEvents) {
        PauseIfOwnConsole();
    }
    return code;
}
