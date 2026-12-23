// hud-launcher for Linux: ../src/main.cpp and ../src/session.cpp for CS2's native client. What it says, what it
// leaves and the protocol of --events are the same; see README.md next to this file for the differences.
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "demo_kind.h"
#include "events.h"
#include "game.h"
#include "gameinfo_session.h"
#include "history_cache.h"
#include "hud_contract.h"
#include "hud_history_file.h"
#include "hud_shot_index.h"
#include "journal.h"
#include "linux_hashes.generated.h"
#include "player.h"
#include "sha256.h"
#include "status.h"
#include "summary.h"
#include "text.h"
#include "win_files.h"

namespace fs = std::filesystem;

namespace {

constexpr size_t kHistoryFilesKept = 5;
constexpr int kHistoryNoRepairCode = 3;
constexpr const char* kNeedsWholeDemo = "The panel needs it for TrueView, hits and steps.";
constexpr const char* kServerName = "libserver.so";
constexpr const char* kLayerName = "libcsdm_vulkan_layer.so";
constexpr const char* kHistoryName = "hud-history";

bool g_isEvents = false;
volatile sig_atomic_t g_signalled = 0;
bool g_stopRequested = false;
std::string g_input;

void SayAs(const char* kind, const std::string& text) {
    if (g_isEvents) {
        printf("%s", EventLines(kind, text).c_str());
    } else {
        printf("%s\n", text.c_str());
    }
    fflush(stdout);
}

void Say(const std::string& text) { SayAs(kEventStep, text); }

std::string Errno() { return ErrorText((unsigned long)errno); }

// Reads the window's commands (stop, yes, no) for up to `milliseconds`. Returns the answer it got, if any.
std::string Wait(int milliseconds) {
    pollfd input = {STDIN_FILENO, POLLIN, 0};
    std::string answer;
    if (g_isEvents && g_input.find('\x04') == std::string::npos && poll(&input, 1, milliseconds) > 0) {
        char buffer[256];
        ssize_t read = ::read(STDIN_FILENO, buffer, sizeof(buffer));
        g_input.append(buffer, read > 0 ? (size_t)read : 0);
        if (read <= 0) {
            g_input += '\x04';  // The window went away: no more commands.
        }
    } else if (!g_isEvents || g_input.find('\x04') != std::string::npos) {
        usleep((useconds_t)milliseconds * 1000);
    }
    size_t end;
    while ((end = g_input.find('\n')) != std::string::npos) {
        std::string command = g_input.substr(0, end);
        g_input.erase(0, end + 1);
        if (command == kCommandStop) {
            g_stopRequested = true;
        } else if (command == kCommandYes || command == kCommandNo) {
            answer = command;
        }
    }
    g_stopRequested = g_stopRequested || g_signalled != 0;
    return answer;
}

// --- The game folder -------------------------------------------------------

struct GamePaths {
    std::string root;
    std::string binFolder;
    std::string exe;
    std::string script;
    std::string log;
    std::string layerLog;
    std::string gameinfo;
    std::string steamInf;
    std::string settings;
    std::string pluginFolder;
    std::string pluginBin;
    std::string layerFolder;
};

GamePaths MakeGamePaths(const std::string& root) {
    GamePaths paths;
    paths.root = Narrow(FullPath(Widen(root)));
    std::string game = paths.root + "/game";
    paths.binFolder = game + "/bin/linuxsteamrt64";
    paths.exe = paths.binFolder + "/cs2";
    paths.script = game + "/cs2.sh";
    paths.log = paths.binFolder + "/" + kHudLogFile;
    paths.layerLog = paths.binFolder + "/csdm-vulkan.log";
    std::string csgo = game + "/csgo";
    paths.gameinfo = csgo + "/gameinfo.gi";
    paths.steamInf = csgo + "/steam.inf";
    paths.settings = csgo + "/cfg/" + kHudSettingsFile;
    paths.pluginFolder = csgo + "/" + kSessionFolder;
    paths.pluginBin = paths.pluginFolder + "/bin/linuxsteamrt64";
    paths.layerFolder = paths.pluginFolder + "/vulkan";
    return paths;
}

struct SessionEnv {
    std::string dataFolder;
    std::string journalFolder;
    std::string recordingsFolder;
};

bool WriteWhole(const std::string& path, const std::string& bytes, std::string* error) {
    return WriteFileAtomic(Widen(path), Widen(path + kGameinfoTempSuffix), bytes, error);
}

struct JournalFile {
    std::string path;
    Journal journal;
};

std::vector<JournalFile> ReadJournals(const SessionEnv& env) {
    std::vector<JournalFile> journals;
    std::error_code code;
    for (const fs::directory_entry& entry : fs::directory_iterator(env.journalFolder, code)) {
        std::string text, error;
        JournalFile file = {entry.path().string(), {}};
        if (entry.path().extension() == ".journal" && ReadFileBytes(file.path, &text) &&
            ParseJournal(text, &file.journal, &error)) {
            journals.push_back(file);
        }
    }
    return journals;
}

bool HasLeftovers(const GamePaths& paths) {
    std::string content;
    return Exists(paths.pluginFolder) || (ReadFileBytes(paths.gameinfo, &content) && HasSessionLine(content));
}

// startmovie writes into the first search path, which is the plugin's folder while it's installed.
bool SaveRecordings(const GamePaths& paths, const SessionEnv& env, std::string* error) {
    std::string names;
    int count = 0;
    std::error_code code;
    for (const char* kind : {"movie", "screenshots"}) {
        std::string folder = paths.pluginFolder + "/" + kind;
        if (!fs::is_directory(fs::symlink_status(folder, code))) {
            continue;
        }
        std::vector<fs::path> entries;
        for (const fs::directory_entry& entry : fs::directory_iterator(folder, code)) {
            if (!entry.is_symlink(code)) {
                entries.push_back(entry.path());
            }
        }
        if (code) {
            *error = code.message();
            return false;
        }
        for (const fs::path& entry : entries) {
            fs::create_directories(env.recordingsFolder, code);
            fs::path target = fs::path(env.recordingsFolder) / entry.filename();
            for (int i = 2; fs::exists(target, code); i++) {
                target = fs::path(env.recordingsFolder) /
                         (entry.stem().string() + " (" + std::to_string(i) + ")" + entry.extension().string());
            }
            fs::rename(entry, target, code);
            if (code == std::errc::cross_device_link) {
                fs::copy(entry, target, fs::copy_options::recursive, code);
                if (!code) {
                    fs::remove_all(entry, code);
                }
            }
            if (code) {
                *error = code.message();
                return false;
            }
            names += (names.empty() ? "" : ", ") + target.filename().string();
            count++;
        }
    }
    if (count > 0) {
        SayAs(kEventRecordings, "Saved the startmovie recording" + std::string(count == 1 ? "" : "s") + " to " +
                                    env.recordingsFolder + ": " + names + ".");
    }
    return true;
}

std::vector<Process> RunningCs2() { return FindProcesses("cs2"); }

// The CS2 of this folder, also one seen from inside the Steam runtime's container.
std::vector<Process> RunningCs2From(const GamePaths& paths) {
    std::vector<Process> found;
    struct stat exe;
    bool hasExe = stat(paths.exe.c_str(), &exe) == 0;
    for (const Process& process : RunningCs2()) {
        struct stat running;
        std::string link = "/proc/" + std::to_string(process.pid) + "/exe";
        if (stat(link.c_str(), &running) != 0 ||
            (hasExe && running.st_dev == exe.st_dev && running.st_ino == exe.st_ino) ||
            process.arguments[0] == paths.exe) {
            found.push_back(process);
        }
    }
    return found;
}

// Removes what a session added: its line in gameinfo.gi, then the plugin folder. Unlike on Windows, nothing keeps a
// loaded library from being deleted, so the folder stays while CS2 runs from here.
bool CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, std::string* problem) {
    std::string content, error;
    if (Exists(paths.gameinfo)) {
        if (!ReadFileBytes(paths.gameinfo, &content)) {
            *problem = "can't read " + paths.gameinfo + ": " + Errno();
            return false;
        }
        std::string cleaned;
        if (RemoveSessionLines(content, &cleaned) > 0) {
            if (!WriteWhole(paths.gameinfo, cleaned, &error)) {
                *problem = error;
                return false;
            }
            content = cleaned;
            Say("Removed the cs-demo-ui line from gameinfo.gi.");
        }
        unlink((paths.gameinfo + kGameinfoTempSuffix).c_str());
    }

    std::error_code code;
    if (fs::exists(fs::symlink_status(paths.pluginFolder, code))) {
        if (!RunningCs2From(paths).empty()) {
            *problem = "CS2 is still running, so " + paths.pluginFolder + " stays until it closes";
            return false;
        }
        if (!SaveRecordings(paths, env, &error)) {
            *problem = "couldn't save the startmovie recordings in " + paths.pluginFolder + " (" + error +
                       "). They stay there, and hud-launcher tries again the next time it starts";
            return false;
        }
        // remove_all deletes a link itself, never what it points to.
        fs::remove_all(paths.pluginFolder, code);
        if (code) {
            *problem = "can't remove " + paths.pluginFolder + ": " + code.message();
            return false;
        }
        Say("Removed the plugin folder " + paths.pluginFolder + ".");
    }

    bool isJournalled = false;
    bool matchesOriginal = false;
    for (const JournalFile& file : ReadJournals(env)) {
        if (file.journal.gameRoot == paths.root) {
            isJournalled = true;
            matchesOriginal = matchesOriginal || file.journal.gameinfoBefore == Sha256Hex(content);
            unlink(file.path.c_str());
        }
    }
    if (isJournalled && !matchesOriginal && !content.empty()) {
        Say("Note: gameinfo.gi differs from before the session, probably from a Steam update meanwhile. Only the "
            "cs-demo-ui line was removed.");
    }
    return true;
}

int Restore(const GamePaths& paths, const SessionEnv& env) {
    std::string problem;
    if (CleanUpGameFolder(paths, env, &problem)) {
        SayAs(kEventClean, "CS2 is back to normal.");
        return 0;
    }
    SayAs(kEventNotClean, "The HUD couldn't be removed: " + problem);
    if (!g_isEvents) {
        Say("Close CS2, then run: hud-launcher --restore");
    }
    return 2;
}

bool SweepLeftovers(const GamePaths& current, const SessionEnv& env) {
    std::vector<std::string> roots;
    for (const JournalFile& file : ReadJournals(env)) {
        roots.push_back(file.journal.gameRoot);
    }
    if (HasLeftovers(current)) {
        roots.push_back(current.root);
    }
    std::sort(roots.begin(), roots.end());
    roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
    bool ok = true;
    for (const std::string& root : roots) {
        Say("Removing the HUD an earlier session left in " + root + ".");
        std::string problem;
        if (CleanUpGameFolder(MakeGamePaths(root), env, &problem)) {
            Say("Removed.");
        } else {
            SayAs(kEventNotClean, "Couldn't remove it: " + problem);
            ok = false;
        }
    }
    return ok;
}

// A file of ours, only if it is the one this launcher was built with.
bool ReadChecked(const std::string& name, const char* expected, std::string* bytes, std::string* error) {
    std::string path = ExecutableFolder() + "/" + name;
    if (!ReadFileBytes(path, bytes)) {
        *error = name + " is missing next to hud-launcher. Unpack cs-demo-ui again.";
        return false;
    }
    if (Sha256Hex(*bytes) != expected) {
        *error = name + " is from another cs-demo-ui version, or was changed. Unpack cs-demo-ui again.";
        return false;
    }
    return true;
}

bool InstallFile(const std::string& path, const std::string& bytes, std::string* error) {
    std::string written;
    if (!WriteWhole(path, bytes, error)) {
        return false;
    }
    if (!ReadFileBytes(path, &written) || written != bytes) {
        *error = path + " doesn't read back as written";
        return false;
    }
    return true;
}

std::string JsonString(const std::string& text) {
    std::string json = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            json += '\\';
        }
        json += c;
    }
    return json + "\"";
}

// The loader finds the layer in <plugin folder>/vulkan/implicit_layer.d and enables it only with ENABLE_CSDM_OVERLAY.
// An implicit layer: CS2 can crash with an explicit one in the chain.
std::string LayerManifest(const std::string& library) {
    return "{\n"
           "  \"file_format_version\": \"1.2.0\",\n"
           "  \"layer\": {\n"
           "    \"name\": \"VK_LAYER_csdm_overlay\",\n"
           "    \"type\": \"GLOBAL\",\n"
           "    \"library_path\": " +
           JsonString(library) +
           ",\n"
           "    \"api_version\": \"1.3.0\",\n"
           "    \"implementation_version\": \"1\",\n"
           "    \"description\": \"cs-demo-ui panel\",\n"
           "    \"enable_environment\": { \"ENABLE_CSDM_OVERLAY\": \"1\" },\n"
           "    \"disable_environment\": { \"DISABLE_CSDM_OVERLAY\": \"1\" }\n"
           "  }\n"
           "}\n";
}

std::string Stamp(const char* format) {
    time_t now = time(nullptr);
    tm local = {};
    localtime_r(&now, &local);
    char text[32];
    strftime(text, sizeof(text), format, &local);
    return text;
}

// The journal first, so a crash at any point leaves one for the next start; gameinfo.gi last, so CS2 never finds
// a line without its plugin.
bool InstallSession(const GamePaths& paths, const SessionEnv& env, std::string* error) {
    std::string server, layer, original;
    if (!ReadChecked(kServerName, HUD_PLUGIN_SHA256, &server, error) ||
        !ReadChecked(kLayerName, HUD_LAYER_SHA256, &layer, error)) {
        return false;
    }
    if (!ReadFileBytes(paths.gameinfo, &original)) {
        *error = "can't read " + paths.gameinfo + ": " + Errno();
        return false;
    }
    std::string id = Stamp("%Y%m%d-%H%M%S-") + std::to_string(getpid());
    std::string patched;
    if (!InsertSessionLine(original, id, &patched, error)) {
        return false;
    }
    Journal journal = {paths.root, Sha256Hex(original)};
    std::string journalPath = env.journalFolder + "/" + id + ".journal";
    if (!CreateFolderTree(Widen(env.journalFolder), error) ||
        !WriteWhole(journalPath, SerializeJournal(journal), error)) {
        return false;
    }
    std::string library = paths.layerFolder + "/" + kLayerName;
    if (!CreateFolderTree(Widen(paths.pluginBin), error) ||
        !CreateFolderTree(Widen(paths.layerFolder + "/implicit_layer.d"), error) ||
        !InstallFile(paths.pluginBin + "/" + kServerName, server, error) || !InstallFile(library, layer, error) ||
        !InstallFile(paths.layerFolder + "/implicit_layer.d/csdm_overlay.json", LayerManifest(library), error)) {
        return false;
    }
    std::string current;
    if (!ReadFileBytes(paths.gameinfo, &current) || current != original) {
        *error = "CS2's files changed while the HUD was added. If Steam is updating CS2, try again once it's done.";
        return false;
    }
    return InstallFile(paths.gameinfo, patched, error);
}

// --- Child processes -------------------------------------------------------

using Environment = std::vector<std::pair<std::string, std::string>>;

// In a process group of its own: Ctrl+C in the terminal reaches the launcher only. An empty value unsets.
pid_t Start(const std::vector<std::string>& arguments, const Environment& environment, bool isQuiet, int niceness) {
    std::vector<char*> argv;
    for (const std::string& argument : arguments) {
        argv.push_back((char*)argument.c_str());
    }
    argv.push_back(nullptr);
    fflush(stdout);
    pid_t child = fork();
    if (child != 0) {
        return child;
    }
    setpgid(0, 0);
    for (const auto& variable : environment) {
        if (variable.second.empty()) {
            unsetenv(variable.first.c_str());
        } else {
            setenv(variable.first.c_str(), variable.second.c_str(), 1);
        }
    }
    // The child's output would break the window's protocol, and it isn't what the launcher says.
    int null = open("/dev/null", O_RDWR);
    dup2(null, STDIN_FILENO);
    if (isQuiet) {
        dup2(null, STDOUT_FILENO);
        dup2(null, STDERR_FILENO);
    }
    if (niceness != 0) {
        setpriority(PRIO_PROCESS, 0, niceness);
    }
    execv(argv[0], argv.data());
    _exit(127);
}

// -1 while it runs, else its exit code.
int Poll(pid_t child) {
    int status = 0;
    pid_t ended = waitpid(child, &status, WNOHANG);
    if (ended == 0) {
        return -1;
    }
    return ended == child && WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

void End(pid_t child) {
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
}

// --- The whole demo (history and playable copy) ----------------------------

struct HistoryJob {
    std::string file;
    pid_t process = 0;
    time_t started = 0;
    bool isFailed = false;
};

uint64_t FileTimeOf(time_t seconds, long nanoseconds) {
    return (uint64_t)seconds * 10000000ULL + (uint64_t)nanoseconds / 100;
}

bool IsReaderThere(std::string* error) {
    std::string bytes;
    return ReadChecked(kHistoryName, HUD_HISTORY_SHA256, &bytes, error);
}

// An empty file when the read can't start, said as a refusal.
HistoryJob StartHistory(const std::string& demo, const SessionEnv& env) {
    std::string error;
    struct stat info;
    std::string cache = env.dataFolder + "/history";
    if (!IsReaderThere(&error) || stat(demo.c_str(), &info) != 0 || !CreateFolderTree(Widen(cache), &error)) {
        SayAs(kEventRefused, "Error: the whole demo can't be read (" + error + "). " + kNeedsWholeDemo);
        return {};
    }
    std::string name =
        Narrow(HistoryFileName(Widen(demo), (uint64_t)info.st_size,
                               FileTimeOf(info.st_mtim.tv_sec, info.st_mtim.tv_nsec), HUD_HISTORY_SHA256));
    std::vector<HistoryCacheEntry> entries;
    std::error_code code;
    for (const fs::directory_entry& entry : fs::directory_iterator(cache, code)) {
        struct stat old;
        if (stat(entry.path().c_str(), &old) == 0) {
            entries.push_back({Widen(entry.path().filename()), FileTimeOf(old.st_mtim.tv_sec, old.st_mtim.tv_nsec)});
        }
    }
    for (const std::wstring& old :
         HistoryFilesToRemove(entries, kHistoryFilesKept, Widen(name), FileTimeOf(time(nullptr), 0))) {
        unlink((cache + "/" + Narrow(old)).c_str());
    }

    HistoryJob job;
    job.file = cache + "/" + name;
    if (Exists(job.file)) {
        SayAs(kEventHistoryReady,
              "The whole demo was read before: after a seek, the graph shows the seconds before it.");
        return job;
    }
    job.process = Start({ExecutableFolder() + "/" + kHistoryName, "-demo", demo, "-out", job.file}, {}, true, 10);
    job.started = time(nullptr);
    if (job.process < 0) {
        job.process = 0;
        SayAs(kEventRefused, "Error: the whole demo can't be read (" + Errno() + "). " + kNeedsWholeDemo);
        return {};
    }
    return job;
}

// The seconds it took once it's done, else -1.
int PollHistory(HistoryJob* job) {
    if (job->process == 0) {
        return -1;
    }
    int code = Poll(job->process);
    if (code < 0) {
        return -1;
    }
    job->process = 0;
    if (code == 0 && Exists(job->file)) {
        return (int)(time(nullptr) - job->started);
    }
    job->isFailed = true;
    SayAs(kEventRefused, std::string("Error: the whole demo couldn't be read, so CS2 was closed. ") + kNeedsWholeDemo +
                             " A newer cs-demo-ui may read it.");
    return -1;
}

void StopHistory(HistoryJob* job) {
    if (job->process == 0) {
        return;
    }
    End(job->process);
    job->process = 0;
    unlink((job->file + Narrow(kHistoryPartialSuffix)).c_str());
}

constexpr const char* kSideFiles[] = {".json", ".timeline.json", ".cameras.json"};

struct PlayableCopy {
    std::string path;
    ~PlayableCopy() {
        if (!path.empty()) {
            unlink(path.c_str());
            for (const char* suffix : kSideFiles) {
                unlink((path + suffix).c_str());
            }
        }
    }
};

void MakePlayableCopy(const std::string& demo, const SessionEnv& env, PlayableCopy* copy) {
    std::string copies = env.dataFolder + "/playable";
    if (FolderOf(demo) == copies) {
        return;
    }
    // Copies an earlier session couldn't delete; only this folder holds them.
    std::error_code code;
    fs::remove_all(copies, code);
    std::string error;
    if (!IsReaderThere(&error) || !CreateFolderTree(Widen(copies), &error)) {
        return;
    }
    std::string path = copies + "/" + FileName(demo);
    pid_t child = Start({ExecutableFolder() + "/" + kHistoryName, "-demo", demo, "-repair-to", path}, {}, true, 0);
    if (child < 0) {
        SayAs(kEventWarning, "Couldn't check whether this demo crashes CS2: " + Errno());
        return;
    }
    int result;
    while ((result = Poll(child)) < 0) {
        Wait(100);
        if (g_stopRequested) {
            End(child);
            unlink((path + ".partial").c_str());
            return;
        }
    }
    if (result == kHistoryNoRepairCode) {
        return;
    }
    if (result != 0 || !Exists(path)) {
        SayAs(kEventWarning, "CS2 may crash right after loading this demo: a fixed copy couldn't be made.");
        return;
    }
    copy->path = path;
    for (const char* suffix : kSideFiles) {
        fs::copy_file(demo + suffix, path + suffix, code);
    }
    SayAs(kEventWarning,
          "This demo would crash CS2 (a fault in some recordings, FACEIT's among them), so CS2 plays a fixed copy. "
          "It's deleted when CS2 closes.");
}

// --- The game --------------------------------------------------------------

// Follows the plugin's log, which starts anew with each CS2: the old one is deleted before the launch.
struct LogTail {
    std::string path;
    size_t offset = 0;
    HudLogWatch watch;

    void Poll() {
        std::string text;
        if (!ReadFileBytes(path, &text)) {
            return;
        }
        if (text.size() < offset) {
            offset = 0;
        }
        for (const EventLine& sentence : watch.Feed(text.substr(offset))) {
            SayAs(sentence.kind.c_str(), sentence.text);
        }
        offset = text.size();
    }
};

std::string WithPath(const std::string& first, const char* name, const char* unset) {
    const char* current = getenv(name);
    std::string rest = current != nullptr && current[0] != '\0' ? current : unset;
    return rest.empty() ? first : first + ":" + rest;
}

// The command wrapped in the launch options set in Steam, as Steam does it: %command% stands for the command, and
// options without it are arguments for the game.
std::vector<std::string> WithLaunchOptions(std::string options, const std::vector<std::string>& command) {
    if (options.empty()) {
        return command;
    }
    constexpr const char* kCommand = "%command%";
    size_t at = options.find(kCommand);
    if (at == std::string::npos) {
        options = "\"$@\" " + options;
    }
    for (; at != std::string::npos; at = options.find(kCommand, at + 4)) {
        options.replace(at, strlen(kCommand), "\"$@\"");
    }
    std::vector<std::string> wrapped = {"/bin/sh", "-c", options, "sh"};
    wrapped.insert(wrapped.end(), command.begin(), command.end());
    return wrapped;
}

// Through the Steam Linux Runtime, as Steam starts CS2: cs2.sh refuses to run outside it.
pid_t LaunchGame(const GamePaths& paths, const std::string& runtime, const std::string& demo,
                 const std::vector<std::string>& extra, uint64_t followPlayer, const std::string& historyFile,
                 const std::string& steamOptions) {
    // The layer's variables are set by env inside the launch options' wrappers: a Vulkan compositor such as
    // gamescope would load the layer too if it had them.
    std::vector<std::string> arguments = {
        "/usr/bin/env", "ENABLE_CSDM_OVERLAY=1",
        "VK_ADD_IMPLICIT_LAYER_PATH=" +
            WithPath(paths.layerFolder + "/implicit_layer.d", "VK_ADD_IMPLICIT_LAYER_PATH", ""),
        // For loaders too old for VK_ADD_IMPLICIT_LAYER_PATH: they look in $XDG_DATA_DIRS/vulkan/implicit_layer.d.
        "XDG_DATA_DIRS=" + WithPath(paths.pluginFolder, "XDG_DATA_DIRS", "/usr/local/share:/usr/share"), runtime,
        "--verb=waitforexitandrun", "--", paths.script, Narrow(kInsecure), "-novid"};
    std::vector<std::wstring> wide;
    for (const std::string& argument : extra) {
        wide.push_back(Widen(argument));
    }
    if (!SetsConvar(wide, kDemoPredict)) {
        arguments.push_back(Narrow(kDemoPredict));
        arguments.push_back("2");
    }
    arguments.push_back("+playdemo");
    arguments.push_back(demo);
    arguments.insert(arguments.end(), extra.begin(), extra.end());

    // What the container must see besides the home folder and the game's library.
    std::string mounts = FolderOf(demo) + ":" + ExecutableFolder();
    Environment environment = {
        {kHudEnvFollowPlayer, followPlayer != 0 ? std::to_string(followPlayer) : ""},
        {kHudEnvHistoryFile, historyFile},
        {"SteamAppId", "730"},
        {"SteamGameId", "730"},
        {"STEAM_COMPAT_MOUNTS", WithPath(mounts, "STEAM_COMPAT_MOUNTS", "")},
    };
    std::string line = "Starting CS2";
    for (size_t i = 0; i < extra.size(); i++) {
        line += (i == 0 ? " with " : " ") + extra[i];
    }
    Say(line + ".");
    if (!steamOptions.empty()) {
        Say("With your launch options from Steam: " + steamOptions);
    }
    // Without --events the game's output stays in the terminal, where a launch problem shows.
    return Start(WithLaunchOptions(steamOptions, arguments), environment, g_isEvents, 0);
}

enum class WatchEnd { Exited, Stopped, NotInsecure, NeverStarted };

// Returns once no CS2 of this folder runs. Ends one without -insecure.
WatchEnd WatchGame(const GamePaths& paths, pid_t child, LogTail* log, HistoryJob* history) {
    bool hasSeenGame = false;
    int quietSeconds = 0;
    time_t quietSince = 0;
    while (true) {
        Wait(1000);
        log->Poll();
        int seconds = PollHistory(history);
        if (seconds >= 0) {
            SayAs(kEventHistoryReady, "Read the whole demo (" + std::to_string(seconds) +
                                          " s): after a seek, the graph shows the seconds before it.");
        }
        if (history->isFailed) {
            for (const Process& process : RunningCs2From(paths)) {
                kill(process.pid, SIGKILL);
            }
        }
        if (g_stopRequested) {
            return WatchEnd::Stopped;
        }
        std::vector<Process> running = RunningCs2From(paths);
        for (const Process& process : running) {
            hasSeenGame = true;
            std::vector<std::string>::const_iterator found =
                std::find(process.arguments.begin(), process.arguments.end(), Narrow(kInsecure));
            if (found == process.arguments.end()) {
                SayAs(kEventWarning,
                      "CS2 was started outside cs-demo-ui while the HUD is in it, so it was closed to keep your "
                      "account safe.");
                for (const Process& other : running) {
                    kill(other.pid, SIGKILL);
                }
                // A big process takes a moment to go, and the HUD can't be removed before it has.
                for (int i = 0; i < 100 && !RunningCs2From(paths).empty(); i++) {
                    usleep(100000);
                }
                return WatchEnd::NotInsecure;
            }
        }
        if (child != 0 && Poll(child) >= 0) {
            child = 0;
        }
        if (child != 0 || !running.empty()) {
            quietSince = 0;
            continue;
        }
        quietSeconds = hasSeenGame ? 3 : 1;
        if (quietSince == 0) {
            quietSince = time(nullptr);
        } else if (time(nullptr) - quietSince >= quietSeconds) {
            return hasSeenGame ? WatchEnd::Exited : WatchEnd::NeverStarted;
        }
    }
}

// --- The summary -----------------------------------------------------------

void SaySummary(const std::string& historyFile, const FollowChoice& follow, const std::string& demo,
                const SessionEnv& env) {
    uint64_t steamId = follow.steamId;
    if (steamId == 0) {
        return;
    }
    std::string name = follow.isYou ? "" : "player " + std::to_string(steamId);
    HudHistoryFile file;
    std::string error;
    if (historyFile.empty() || !file.Open(historyFile.c_str(), &error)) {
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
    if (g_isEvents) {
        SayAs(kEventBreakdown, SummaryBreakdown(summary));
    }

    std::string progress = env.dataFolder + "/progress.csv";
    std::string demoName = FileName(demo);
    std::string text;
    if (Exists(progress) && !ReadFileBytes(progress, &text)) {
        Say("  Not added to " + progress + ": it can't be read (" + Errno() + ").");
        if (g_isEvents) {
            SayAs(kEventScore, ScoreText(summary, PooledProgress(), name));
        }
        return;
    }
    PooledProgress pooled = PoolProgress(text, steamId, demoName, kPooledDemos);
    std::string pooledLine = PooledLine(pooled, name);
    if (!pooledLine.empty()) {
        SayAs(kEventPooled, "  " + pooledLine);
    }
    if (g_isEvents) {
        SayAs(kEventScore, ScoreText(summary, pooled, name));
    }
    text = ProgressCsvWith(text, ProgressCsvRow(Stamp("%Y-%m-%d"), demoName, file.MapName(), steamId, summary), steamId,
                           demoName);
    if (CreateFolderTree(Widen(env.dataFolder), &error) && WriteWhole(progress, text, &error)) {
        Say("  Added to " + progress + ".");
    } else {
        Say("  Couldn't add it to " + progress + ": " + error);
    }
}

// --- Options and the session -----------------------------------------------

void PrintUsage() {
    Say("cs-demo-ui launcher: plays a CS2 demo with the HUD, then removes the HUD from the game.\n"
        "\n"
        "  hud-launcher <demo.dem> [--game <folder>] [--player auto|off|<SteamID64>] [-- <launch options>]\n"
        "  hud-launcher --restore [--game <CS2 folder>]\n"
        "  hud-launcher --settings [--game <CS2 folder>]\n"
        "\n"
        "  --game <folder>  CS2's folder, which holds game/cs2.sh. Default: \"game\" in hud-launcher.ini next to the\n"
        "                   launcher, else the one Steam installed.\n"
        "  --player <who>   The player the camera follows: auto (the Steam account signed in last, the default),\n"
        "                   off, or a SteamID64. Default: \"player\" in hud-launcher.ini, else auto.\n"
        "  --restore        Only remove the HUD an earlier session left in the game, then exit.\n"
        "  --settings       Open the panel's settings file (csdm_settings.json). CS2 must be closed.\n"
        "  --version        Print the SHA-256 of the files this launcher accepts.\n"
        "  --events         For cs-demo-ui: each line tagged with its kind; stdin takes stop, yes and no.\n"
        "  --no-steam-options\n"
        "                   Don't apply CS2's launch options from Steam.\n"
        "  --wait           Wait for Steam, or for CS2 to close, instead of refusing.\n"
        "  -- ...           More launch options, e.g. -- -sw -width 1280 -height 720.\n"
        "\n"
        "Recordings made with startmovie are moved to ~/Videos/cs-demo-ui when CS2 closes (\"recordings\" in\n"
        "hud-launcher.ini sets another folder).\n"
        "\n"
        "Exit codes: 0 done, the game is back to normal; 1 refused or failed before CS2 ran; 2 the HUD couldn't be "
        "removed.");
}

enum class Mode { Session, Restore, Settings, Version, Help };

struct Options {
    Mode mode = Mode::Session;
    std::string demo;
    std::string game;
    std::string player;
    bool hasPlayer = false;
    bool events = false;
    bool wait = false;
    bool noSteamOptions = false;
    std::vector<std::string> extra;
    std::string error;
};

Options ParseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc && options.error.empty(); i++) {
        std::string argument = argv[i];
        if (argument == "--") {
            options.extra.assign(argv + i + 1, argv + argc);
            break;
        }
        if (argument == "--help" || argument == "-h") {
            options.mode = Mode::Help;
        } else if (argument == "--restore") {
            options.mode = Mode::Restore;
        } else if (argument == "--settings") {
            options.mode = Mode::Settings;
        } else if (argument == "--version") {
            options.mode = Mode::Version;
        } else if (argument == "--events") {
            options.events = true;
        } else if (argument == "--no-steam-options") {
            options.noSteamOptions = true;
        } else if (argument == "--wait") {
            options.wait = true;
        } else if (argument == "--player" || argument == "--game") {
            if (i + 1 >= argc) {
                options.error = argument + " needs a value";
            } else if (argument == "--player") {
                options.hasPlayer = true;
                options.player = argv[++i];
            } else {
                options.game = argv[++i];
            }
        } else if (argument.size() > 1 && argument[0] == '-') {
            options.error = "unknown option " + argument;
        } else if (options.demo.empty()) {
            options.demo = argument;
        } else {
            options.error = "more than one demo given";
        }
    }
    return options;
}

bool CheckCanStart(const std::string& demo, const GamePaths& paths, std::string* reason, bool* canWait) {
    *canWait = false;
    std::string start;
    if (!FileExists(Widen(demo))) {
        *reason = "demo not found: " + demo;
        return false;
    }
    if (!EndsWith(Widen(Lower(demo)), L".dem")) {
        *reason = "not a .dem file: " + demo;
        return false;
    }
    if (!ReadFileBytes(demo, &start, kDemoHeaderBytes)) {
        *reason = "can't read " + demo;
        return false;
    }
    DemoGame game = DemoGameOf(start);
    if (game == DemoGame::Csgo) {
        *reason = "this is a CS:GO demo, which cs-demo-ui plays on Windows only.";
        return false;
    }
    if (game != DemoGame::Cs2) {
        *reason = demo + " isn't a CS2 or CS:GO demo" +
                  (game == DemoGame::OtherSource1 ? " (it's from another Source game)." : ".");
        return false;
    }
    std::string content;
    if (ReadFileBytes(paths.gameinfo, &content) && HasCsdmLine(content)) {
        *reason =
            "CS Demo Manager's plugin is still in CS2. Close CS2 from CS Demo Manager so it removes it, then try "
            "again.";
        return false;
    }
    *canWait = true;
    if (!IsSteamRunning()) {
        *reason = "Steam isn't running. Start Steam first.";
        return false;
    }
    if (!RunningCs2().empty()) {
        *reason = "CS2 is already open. Close it first.";
        return false;
    }
    return true;
}

// Released when the process ends, also when it's killed.
bool TakeSessionLock(const std::string& dataFolder) {
    int file = open((dataFolder + "/session.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    return file >= 0 && flock(file, LOCK_EX | LOCK_NB) == 0;
}

int RunSession(const Options& options, const LauncherConfig& config, const std::string& steam, const GamePaths& paths,
               const SessionEnv& env) {
    std::string demo = Narrow(FullPath(Widen(options.demo)));
    std::string error;

    FollowSetting setting;
    std::string chosen = options.hasPlayer ? options.player : config.player;
    if (!ParseFollow(chosen, &setting, &error)) {
        SayAs(kEventRefused, "Error: player " + error);
        return 1;
    }
    uint64_t signedIn = SignedInSteamId(steam);
    FollowChoice follow = ChooseFollowPlayer(setting, options.hasPlayer ? "--player" : "hud-launcher.ini",
                                             signedIn != 0 ? (uint32_t)(signedIn - kSteamId64Base) : 0);

    std::string runtime = FindSteamApp(steam, "1628350", "SteamLinuxRuntime_sniper", "_v2-entry-point");
    if (runtime.empty()) {
        SayAs(kEventRefused,
              "Error: the Steam Linux Runtime 3.0 (sniper) isn't installed. Start CS2 once from Steam, which "
              "installs it.");
        return 1;
    }
    runtime += "/_v2-entry-point";

    std::string reason;
    bool canWait = false;
    if (!CheckCanStart(demo, paths, &reason, &canWait)) {
        if (!options.wait || !canWait) {
            SayAs(kEventRefused, "Not starting: " + reason);
            return 1;
        }
        SayAs(kEventWait, reason);
        std::string shown = reason;
        while (!CheckCanStart(demo, paths, &reason, &canWait)) {
            if (!canWait) {
                SayAs(kEventRefused, "Not starting: " + reason);
                return 1;
            }
            if (reason != shown) {
                shown = reason;
                SayAs(kEventWait, reason);
            }
            Wait(1000);
            if (g_stopRequested) {
                Say("Stopped before CS2 started.");
                return 1;
            }
        }
    }
    if (!SweepLeftovers(paths, env)) {
        if (!g_isEvents) {
            Say("Fix the problem above, then run: hud-launcher --restore");
        }
        return 2;
    }

    std::string steamInf;
    if (ReadFileBytes(paths.steamInf, &steamInf)) {
        std::string version = Cs2PatchVersion(steamInf);
        std::string line = Cs2VersionLine(version, kCheckedCs2Version);
        if (!line.empty()) {
            SayAs(kEventWarning, line);
        }
    }
    if (follow.steamId != 0) {
        Say("The camera follows " + follow.how + ".");
    }

    PlayableCopy copy;
    MakePlayableCopy(demo, env, &copy);
    if (g_stopRequested) {
        Say("Stopped before CS2 started.");
        return 1;
    }
    HistoryJob history = StartHistory(demo, env);
    if (history.file.empty()) {
        return 1;
    }
    if (history.process != 0) {
        SayAs(kEventHistoryReading, "Reading the whole demo while CS2 starts.");
    }
    if (!InstallSession(paths, env, &error)) {
        SayAs(kEventRefused, "Error: " + error);
        StopHistory(&history);
        return std::max(Restore(paths, env), 1);
    }
    SayAs(kEventInstalled, "Added the HUD until CS2 closes.");
    LogTail log;
    log.path = paths.log;
    unlink(paths.log.c_str());
    unlink(paths.layerLog.c_str());

    pid_t child =
        g_stopRequested
            ? -1
            : LaunchGame(paths, runtime, copy.path.empty() ? demo : copy.path, options.extra, follow.steamId,
                         history.file, options.noSteamOptions ? "" : SteamLaunchOptions(steam, signedIn, "730"));
    if (child < 0) {
        SayAs(kEventRefused,
              g_stopRequested ? std::string("Stopped before CS2 started.") : "Error: can't start CS2: " + Errno());
        StopHistory(&history);
        return std::max(Restore(paths, env), 1);
    }
    SayAs(kEventRunning, std::string("CS2 is running.") +
                             (g_isEvents ? "" : " Keep this window open: it removes the HUD when CS2 closes."));

    WatchEnd end = WatchGame(paths, child, &log, &history);
    StopHistory(&history);
    if (end == WatchEnd::Stopped) {
        Say("Stopping. CS2 keeps running.");
        std::string problem;
        if (CleanUpGameFolder(paths, env, &problem)) {
            return 0;
        }
        Say("The HUD stays in CS2 until it closes. It's removed the next time hud-launcher starts, or run: "
            "hud-launcher --restore");
        return 2;
    }
    if (end == WatchEnd::NeverStarted) {
        SayAs(kEventWarning, "CS2 didn't start. Run hud-launcher in a terminal to see what the game printed.");
    } else {
        SayAs(kEventClosed, end == WatchEnd::Exited ? "CS2 closed. Removing the HUD." : "Removing the HUD.");
    }
    int code = Restore(paths, env);
    if (end == WatchEnd::NeverStarted || history.isFailed) {
        return std::max(code, 1);
    }
    std::string layerLog;
    if (!ReadFileBytes(paths.layerLog, &layerLog) || layerLog.find("Overlay initialized") == std::string::npos) {
        SayAs(kEventWarning, "The panel wasn't drawn: CS2 didn't load the Vulkan layer. See " + paths.layerLog + ".");
    }
    SaySummary(history.file, follow, demo, env);
    return code;
}

int Run(int argc, char** argv) {
    Options options = ParseOptions(argc, argv);
    g_isEvents = options.events;
    if (!options.error.empty()) {
        SayAs(kEventRefused, "Error: " + options.error + "\n");
        PrintUsage();
        return 1;
    }
    if (options.mode == Mode::Help || (options.mode == Mode::Session && options.demo.empty())) {
        PrintUsage();
        return options.mode == Mode::Help ? 0 : 1;
    }
    Say("cs-demo-ui " HUD_VERSION);
    if (options.mode == Mode::Version) {
        Say(std::string("hud-launcher accepts libserver.so with SHA-256 ") + HUD_PLUGIN_SHA256);
        Say(std::string("hud-launcher accepts libcsdm_vulkan_layer.so with SHA-256 ") + HUD_LAYER_SHA256);
        Say(std::string("hud-launcher runs hud-history with SHA-256 ") + HUD_HISTORY_SHA256);
        return 0;
    }
    if (geteuid() == 0) {
        SayAs(kEventRefused, "Error: don't run hud-launcher as root. Start it normally.");
        return 1;
    }

    SessionEnv env;
    env.dataFolder = Narrow(HudDataFolder());
    std::string error;
    if (env.dataFolder.empty() || !CreateFolderTree(Widen(env.dataFolder), &error)) {
        SayAs(kEventRefused, "Error: no data folder. " + error);
        return 1;
    }
    env.journalFolder = env.dataFolder + "/sessions";

    std::string text;
    LauncherConfig config;
    if (ReadFileBytes(ExecutableFolder() + "/hud-launcher.ini", &text)) {
        config = ParseLauncherConfig(text);
    }
    const char* home = getenv("HOME");
    env.recordingsFolder = !config.recordings.empty()
                               ? Narrow(FullPath(Widen(config.recordings)))
                               : std::string(home != nullptr ? home : ".") + "/Videos/cs-demo-ui";

    std::string steam = FindSteamFolder();
    std::string root = !options.game.empty() ? options.game : config.game;
    std::string source = !options.game.empty() ? "--game" : "hud-launcher.ini";
    if (root.empty()) {
        root = FindSteamApp(steam, "730", "Counter-Strike Global Offensive", "game/cs2.sh");
        source = "Steam";
    }
    GamePaths paths = MakeGamePaths(root.empty() ? "." : root);
    if (root.empty() || !Exists(paths.exe)) {
        SayAs(kEventRefused, root.empty() ? std::string("Error: CS2 isn't installed in any Steam library. Use --game.")
                                          : "Error: no game/bin/linuxsteamrt64/cs2 in " + paths.root);
        return 1;
    }
    Say("CS2 folder: " + paths.root + " (from " + source + ")");

    if (options.mode == Mode::Settings) {
        if (!RunningCs2().empty()) {
            Say("Close CS2 first: it writes " + paths.settings + " whenever a setting changes, over any edit.");
            return 1;
        }
        if (!Exists(paths.settings)) {
            Say("No settings yet: " + paths.settings + " is written once CS2 plays a demo with the HUD.");
            return 1;
        }
        Say("Opening " + paths.settings + ". Deleting the file puts every setting back to its default.");
        return Start({"/usr/bin/xdg-open", paths.settings}, {}, true, 0) > 0 ? 0 : 1;
    }
    if (!TakeSessionLock(env.dataFolder)) {
        SayAs(kEventRefused, "Error: another cs-demo-ui is running a session.");
        return 1;
    }
    if (options.mode == Mode::Restore) {
        if (!SweepLeftovers(paths, env)) {
            return 2;
        }
        SayAs(kEventClean, "CS2 is back to normal.");
        return 0;
    }
    return RunSession(options, config, steam, paths, env);
}

void OnSignal(int) { g_signalled = 1; }

}  // namespace

int main(int argc, char** argv) {
    struct sigaction action = {};
    action.sa_handler = OnSignal;
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGHUP, &action, nullptr);
    signal(SIGPIPE, SIG_IGN);
    return Run(argc, argv);
}
