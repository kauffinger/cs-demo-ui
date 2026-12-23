// cs-demo-ui for Linux: ../window/main.cpp on SDL3. Like it, the window only shows what hud-launcher says
// (--events) and draws with ../window/window_ui.cpp.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "demo_kind.h"
#include "events.h"
#include "game.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "recent.h"
#include "sha256.h"
#include "win_files.h"
#include "window_hash.generated.h"
#include "window_model.h"
#include "window_ui.h"

enum class Job { None, Session, Cleanup, Settings, About };

static constexpr Uint64 kChecksMilliseconds = 2000;

static SDL_Window* g_window = nullptr;
static SDL_Renderer* g_renderer = nullptr;
static int g_framesLeft = 3;

static Job g_job = Job::None;
static pid_t g_process = 0;
static int g_input = -1;
static int g_output = -1;
static std::string g_partial;
static std::vector<std::string> g_jobLines;

static WindowUi g_ui;
static SessionView g_session;
static std::wstring g_demo;
static std::vector<std::wstring> g_recent;
static std::vector<std::wstring> g_recentShown;
static std::wstring g_dataFolder;

static SDL_Mutex* g_pickedLock = nullptr;
static std::string g_picked;

static bool IsChildRunning() { return g_process != 0; }

static void Redraw() { g_framesLeft = 3; }

static std::string LauncherPath() { return ExecutableFolder() + "/hud-launcher"; }

// Runs the hud-launcher this window was built with, and no other.
static bool StartChild(Job job, std::vector<std::string> arguments, std::string* error) {
    std::string bytes;
    if (!ReadFileBytes(LauncherPath(), &bytes) || Sha256Hex(bytes) != HUD_LAUNCHER_SHA256) {
        *error = "hud-launcher is missing or isn't this version's. Unpack cs-demo-ui again.";
        return false;
    }
    const char* more = getenv("HUD_DEV_LAUNCHER_ARGS");
    if (more != nullptr && job != Job::About) {
        std::vector<std::string> added;
        std::string rest = more;
        for (size_t start = 0, end; start < rest.size(); start = end + 1) {
            end = rest.find('\n', start);
            end = end == std::string::npos ? rest.size() : end;
            added.push_back(rest.substr(start, end - start));
        }
        arguments.insert(arguments.begin(), added.begin(), added.end());
    }
    arguments.insert(arguments.begin(), LauncherPath());
    std::vector<char*> argv;
    for (const std::string& argument : arguments) {
        argv.push_back((char*)argument.c_str());
    }
    argv.push_back(nullptr);

    int input[2], output[2];
    if (pipe2(input, O_CLOEXEC) != 0 || pipe2(output, O_CLOEXEC) != 0) {
        *error = "can't start hud-launcher";
        return false;
    }
    pid_t child = fork();
    if (child == 0) {
        setpgid(0, 0);
        dup2(input[0], STDIN_FILENO);
        dup2(output[1], STDOUT_FILENO);
        execv(argv[0], argv.data());
        _exit(127);
    }
    close(input[0]);
    close(output[1]);
    if (child < 0) {
        close(input[1]);
        close(output[0]);
        *error = "can't start hud-launcher";
        return false;
    }
    fcntl(output[0], F_SETFL, O_NONBLOCK);
    g_job = job;
    g_process = child;
    g_input = input[1];
    g_output = output[0];
    g_partial.clear();
    g_jobLines.clear();
    return true;
}

static void SendCommand(const char* command) {
    if (g_input >= 0) {
        std::string line = std::string(command) + "\n";
        // A launcher that just ended is reported by its output closing.
        ssize_t written = write(g_input, line.data(), line.size());
        (void)written;
    }
}

static std::wstring RecentPath() { return g_dataFolder + L"/recent.txt"; }
static std::wstring WindowIniPath() { return g_dataFolder + L"/window.ini"; }

static void SaveText(const std::wstring& path, const std::string& text) {
    std::string error;
    if (CreateFolderTree(g_dataFolder, &error)) {
        WriteFileAtomic(path, path + L".tmp", text, &error);
    }
}

static std::string ReadStart(const std::wstring& path, size_t bytes) {
    std::string start;
    ReadFileBytes(Narrow(path), &start, bytes);
    return start;
}

static std::string DayOf(time_t when) {
    time_t now = time(nullptr);
    tm day = {}, today = {};
    localtime_r(&when, &day);
    localtime_r(&now, &today);
    if (day.tm_year == today.tm_year && day.tm_yday == today.tm_yday) {
        return "today";
    }
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string text = std::to_string(day.tm_mday) + " " + kMonths[day.tm_mon % 12];
    if (day.tm_year != today.tm_year) {
        text += " " + std::to_string(day.tm_year + 1900);
    }
    return text;
}

static void RefreshRecent() {
    g_ui.recent.clear();
    g_recentShown.clear();
    for (const std::wstring& demo : g_recent) {
        struct stat info;
        if (stat(Narrow(demo).c_str(), &info) != 0) {
            continue;
        }
        std::string map = MapDisplayName(DemoMapName(ReadStart(demo, kDemoMapBytes)));
        std::string day = DayOf(info.st_mtime);
        g_ui.recent.push_back({FileName(Narrow(demo)), map.empty() ? day : map + "  \xC2\xB7  " + day});
        g_recentShown.push_back(demo);
    }
}

static void Remember(const std::wstring& demo) {
    AddRecent(&g_recent, demo);
    SaveText(RecentPath(), FormatRecent(g_recent));
    RefreshRecent();
}

// Text that isn't a setting, e.g. a SteamID64 half typed, stays as it is: hud-launcher refuses it and says why.
static std::string FollowText() {
    FollowSetting follow = {g_ui.follow, 0};
    std::string error;
    if (g_ui.follow == FollowMode::Player && !ParseFollow(g_ui.player, &follow, &error)) {
        return g_ui.player;
    }
    return FormatFollow(follow);
}

static void LoadFollow() {
    std::string text, error;
    LauncherConfig config;
    if (ReadFileBytes(Narrow(WindowIniPath()), &text) ||
        ReadFileBytes(ExecutableFolder() + "/hud-launcher.ini", &text)) {
        config = ParseLauncherConfig(text);
    }
    FollowSetting follow;
    bool isSetting = ParseFollow(config.player, &follow, &error);
    g_ui.follow = isSetting ? follow.mode : FollowMode::Player;
    if (g_ui.follow == FollowMode::Player) {
        std::string player = isSetting ? FormatFollow(follow) : config.player;
        snprintf(g_ui.player, sizeof(g_ui.player), "%s", player.c_str());
    }
}

static void RefreshChecks() {
    WindowChecks checks;
    checks.isKnown = true;
    checks.isSteamRunning = IsSteamRunning();
    checks.isCs2Running = !FindProcesses("cs2").empty();
    if (checks.isSteamRunning != g_ui.checks.isSteamRunning || checks.isCs2Running != g_ui.checks.isCs2Running ||
        !g_ui.checks.isKnown) {
        Redraw();
    }
    g_ui.checks = checks;
}

static void ShowPhase(WindowPhase phase, bool isCleanup) {
    g_ui.isCleanup = isCleanup;
    g_ui.isDetailsOpen = false;
    g_ui.about.clear();
    g_ui.note.clear();
    g_session = SessionView();
    g_ui.session = &g_session;
    g_ui.phase = phase;
}

static void Refused(const std::string& error) {
    g_session.Apply({kEventRefused, error});
    g_session.Finish(1);
    g_ui.phase = WindowPhase::Done;
}

static void StartSession(const std::wstring& demo) {
    if (IsChildRunning()) {
        return;
    }
    g_demo = demo;
    Remember(demo);
    std::string start = ReadStart(demo, kDemoMapBytes > kDemoHeaderBytes ? kDemoMapBytes : kDemoHeaderBytes);
    g_ui.game = DemoGameOf(start) == DemoGame::Csgo ? "CS:GO" : "CS2";
    g_ui.mapName = MapDisplayName(DemoMapName(start));
    g_ui.demoName = FileName(Narrow(demo));
    ShowPhase(WindowPhase::Busy, false);
    std::string error;
    if (!StartChild(Job::Session, {"--events", "--wait", "--player", FollowText(), Narrow(demo)}, &error)) {
        Refused(error);
    }
}

static void StartCleanup() {
    if (IsChildRunning()) {
        return;
    }
    g_ui.mapName.clear();
    ShowPhase(WindowPhase::Busy, true);
    std::string error;
    if (!StartChild(Job::Cleanup, {"--events", "--restore"}, &error)) {
        Refused(error);
    }
}

static void StartTool(Job job, const std::vector<std::string>& arguments) {
    if (IsChildRunning()) {
        return;
    }
    std::string error;
    if (!StartChild(job, arguments, &error)) {
        g_ui.note = error;
    }
}

static void OnChildEnded() {
    int status = 0;
    waitpid(g_process, &status, 0);
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    g_process = 0;
    close(g_input);
    close(g_output);
    g_input = g_output = -1;
    Job job = g_job;
    g_job = Job::None;
    switch (job) {
        case Job::Session:
        case Job::Cleanup:
            g_session.Finish(code);
            g_ui.phase = WindowPhase::Done;
            if ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS) == 0) {
                SDL_FlashWindow(g_window, SDL_FLASH_UNTIL_FOCUSED);
            }
            break;
        case Job::Settings:
            g_ui.note = code == 0 || g_jobLines.empty() ? "" : ParseEventLine(g_jobLines.back()).text;
            break;
        case Job::About: {
            std::string about;
            for (size_t i = 0; i < g_jobLines.size(); i++) {
                about += ParseEventLine(g_jobLines[i]).text + "\n";
                if (i == 0) {
                    about += "cs-demo-ui runs hud-launcher with SHA-256 " HUD_LAUNCHER_SHA256 "\n";
                }
            }
            g_ui.about = about;
            break;
        }
        case Job::None:
            break;
    }
    RefreshChecks();
}

static void OnLine(const std::string& line) {
    g_jobLines.push_back(line);
    if (g_job == Job::Session || g_job == Job::Cleanup) {
        g_session.Apply(ParseEventLine(line));
    }
    Redraw();
}

static void ReadOutput() {
    if (!IsChildRunning()) {
        return;
    }
    char buffer[4096];
    ssize_t count;
    while ((count = read(g_output, buffer, sizeof(buffer))) > 0) {
        g_partial.append(buffer, (size_t)count);
        for (size_t end = g_partial.find('\n'); end != std::string::npos; end = g_partial.find('\n')) {
            OnLine(g_partial.substr(0, end));
            g_partial.erase(0, end + 1);
        }
    }
    if (count == 0) {
        if (!g_partial.empty()) {
            OnLine(g_partial);
            g_partial.clear();
        }
        OnChildEnded();
        Redraw();
    }
}

static void SDLCALL OnPicked(void*, const char* const* files, int) {
    if (files != nullptr && files[0] != nullptr) {
        SDL_LockMutex(g_pickedLock);
        g_picked = files[0];
        SDL_UnlockMutex(g_pickedLock);
    }
}

static void PickDemo() {
    static const SDL_DialogFileFilter types[] = {{"Demos", "dem"}, {"All files", "*"}};
    static std::string folder;
    folder = g_recent.empty() ? "" : FolderOf(Narrow(g_recent[0])) + "/";
    SDL_ShowOpenFileDialog(OnPicked, nullptr, g_window, types, 2, folder.empty() ? nullptr : folder.c_str(), false);
}

static void OpenPath(const std::string& path) {
    pid_t child = fork();
    if (child == 0) {
        // Twice, so no process is left to wait for.
        if (fork() == 0) {
            execlp("xdg-open", "xdg-open", path.c_str(), (char*)nullptr);
        }
        _exit(0);
    }
    if (child > 0) {
        waitpid(child, nullptr, 0);
    }
}

static std::string RecordingsFolder() {
    std::string text;
    if (ReadFileBytes(ExecutableFolder() + "/hud-launcher.ini", &text)) {
        LauncherConfig config = ParseLauncherConfig(text);
        if (!config.recordings.empty()) {
            return Narrow(FullPath(Widen(config.recordings)));
        }
    }
    const char* home = getenv("HOME");
    return std::string(home != nullptr ? home : ".") + "/Videos/cs-demo-ui";
}

static void BackToReady() {
    g_ui.phase = WindowPhase::Ready;
    g_ui.note.clear();
    g_ui.session = nullptr;
    g_ui.isDetailsOpen = false;
    RefreshRecent();
    RefreshChecks();
}

static void Do(const UiResult& result) {
    switch (result.action) {
        case UiAction::OpenDemo:
            PickDemo();
            break;
        case UiAction::PlayRecent:
            if (result.index >= 0 && result.index < (int)g_recentShown.size()) {
                StartSession(g_recentShown[result.index]);
            }
            break;
        case UiAction::PlayAgain:
            StartSession(g_demo);
            break;
        case UiAction::Back:
            BackToReady();
            break;
        case UiAction::RetryCleanup:
        case UiAction::CleanUp:
            StartCleanup();
            break;
        case UiAction::Cancel:
            SendCommand(kCommandStop);
            break;
        case UiAction::AnswerYes:
            SendCommand(kCommandYes);
            g_session.question.clear();
            break;
        case UiAction::AnswerNo:
            SendCommand(kCommandNo);
            g_session.question.clear();
            break;
        case UiAction::FollowChanged:
            SaveText(WindowIniPath(), "player = " + FollowText() + "\n");
            break;
        case UiAction::PanelSettings:
            StartTool(Job::Settings, {"--events", "--settings"});
            break;
        case UiAction::OpenDataFolder: {
            std::string error;
            CreateFolderTree(g_dataFolder, &error);
            OpenPath(Narrow(g_dataFolder));
            break;
        }
        case UiAction::About:
            StartTool(Job::About, {"--version"});
            break;
        case UiAction::OpenRecordings:
            OpenPath(RecordingsFolder());
            break;
        case UiAction::CopyLog: {
            std::string text;
            for (const std::string& line : g_session.log) {
                text += line + "\n";
            }
            SDL_SetClipboardText(text.c_str());
            break;
        }
        case UiAction::OpenYouTube:
            OpenPath("https://www.youtube.com/@HOUNGOUNGAGNE69");
            break;
        case UiAction::OpenX:
            OpenPath("https://x.com/kauffinger");
            break;
        case UiAction::None:
            break;
    }
}

static void OnDemoGiven(const std::string& path) {
    if (path.empty()) {
        return;
    }
    std::wstring demo = FullPath(Widen(path));
    if (IsChildRunning()) {
        Remember(demo);
        g_ui.note = "One demo at a time: " + FileName(Narrow(demo)) + " waits in Recent.";
        return;
    }
    StartSession(demo);
}

// Window units per 96 dpi unit. On Wayland the pixel density carries the scale, on X11 the content scale.
static float UiScale() {
    float display = SDL_GetWindowDisplayScale(g_window);
    float density = SDL_GetWindowPixelDensity(g_window);
    return display > 0.f && density > 0.f ? display / density : 1.f;
}

static void FitWindow() {
    float scale = UiScale();
    SetUpWindowStyle(scale);
    SDL_SetWindowSize(g_window, (int)(kWindowWidthDips * scale), (int)(kWindowHeightDips * scale));
}

static void Render(const char* shot) {
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    UiResult result = DrawWindowUi(&g_ui);
    ImGui::Render();
    ImGuiIO& io = ImGui::GetIO();
    SDL_SetRenderScale(g_renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    SDL_SetRenderDrawColor(g_renderer, 14, 16, 19, 255);
    SDL_RenderClear(g_renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), g_renderer);
    if (shot != nullptr) {
        if (SDL_Surface* surface = SDL_RenderReadPixels(g_renderer, nullptr)) {
            SDL_SaveBMP(surface, shot);
            SDL_DestroySurface(surface);
        }
    }
    SDL_RenderPresent(g_renderer);
    Do(result);
}

int main(int argc, char** argv) {
    std::vector<std::string> demos;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("cs-demo-ui " HUD_VERSION "\ncs-demo-ui runs hud-launcher with SHA-256 " HUD_LAUNCHER_SHA256 "\n");
            return 0;
        }
        if (argv[i][0] != '-') {
            demos.push_back(argv[i]);
        }
    }
    signal(SIGPIPE, SIG_IGN);
    g_dataFolder = HudDataFolder();

    SDL_SetAppMetadata("cs-demo-ui", HUD_VERSION, "cs-demo-ui");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "cs-demo-ui: %s\n", SDL_GetError());
        return 1;
    }
    g_window =
        SDL_CreateWindow("cs-demo-ui", (int)kWindowWidthDips, (int)kWindowHeightDips, SDL_WINDOW_HIGH_PIXEL_DENSITY);
    g_renderer = g_window != nullptr ? SDL_CreateRenderer(g_window, nullptr) : nullptr;
    if (g_renderer == nullptr) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "cs-demo-ui", SDL_GetError(), g_window);
        return 1;
    }
    SDL_SetRenderVSync(g_renderer, 1);
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    g_pickedLock = SDL_CreateMutex();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    SetUpWindowFonts();
    FitWindow();
    ImGui_ImplSDL3_InitForSDLRenderer(g_window, g_renderer);
    ImGui_ImplSDLRenderer3_Init(g_renderer);

    std::string recentText;
    if (ReadFileBytes(Narrow(RecentPath()), &recentText)) {
        g_recent = ParseRecent(recentText);
    }
    LoadFollow();
    RefreshRecent();
    RefreshChecks();
    for (size_t i = demos.size(); i-- > 1;) {
        AddRecent(&g_recent, FullPath(Widen(demos[i])));
    }
    if (!demos.empty()) {
        OnDemoGiven(demos[0]);
    }

    // Development: write the frame drawn after this many milliseconds to a BMP file, then quit.
    const char* shot = getenv("HUD_DEV_WINDOW_SHOT");
    const char* after = getenv("HUD_DEV_WINDOW_SHOT_MS");
    Uint64 shotAt = shot != nullptr ? SDL_GetTicks() + (after != nullptr ? atoi(after) : 500) : 0;

    Uint64 checkedAt = SDL_GetTicks();
    bool isRunning = true;
    std::string dropped;
    while (isRunning) {
        SDL_Event event;
        int timeout = g_framesLeft > 0 ? 0 : io.WantTextInput ? 50 : IsChildRunning() ? 100 : 250;
        bool hasEvent = SDL_WaitEventTimeout(&event, timeout);
        while (hasEvent) {
            Redraw();
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                // A session needs the launcher to take the HUD out again, so it stays.
                if (g_job == Job::Session || g_job == Job::Cleanup) {
                    SDL_MinimizeWindow(g_window);
                } else {
                    isRunning = false;
                }
            } else if (event.type == SDL_EVENT_QUIT) {
                isRunning = false;
            } else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr) {
                if (dropped.empty()) {
                    dropped = event.drop.data;
                } else {
                    Remember(FullPath(Widen(event.drop.data)));
                }
            } else if (event.type == SDL_EVENT_DROP_COMPLETE) {
                OnDemoGiven(dropped);
                dropped.clear();
            } else if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                FitWindow();
            }
            hasEvent = SDL_PollEvent(&event);
        }

        SDL_LockMutex(g_pickedLock);
        std::string picked;
        picked.swap(g_picked);
        SDL_UnlockMutex(g_pickedLock);
        if (!picked.empty()) {
            OnDemoGiven(picked);
            Redraw();
        }
        ReadOutput();
        if (SDL_GetTicks() - checkedAt >= kChecksMilliseconds) {
            checkedAt = SDL_GetTicks();
            if (g_ui.phase == WindowPhase::Ready && !IsChildRunning()) {
                RefreshChecks();
            }
        }
        if (shotAt != 0 && SDL_GetTicks() >= shotAt) {
            Render(shot);
            Render(shot);
            isRunning = false;
        } else if (isRunning && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MINIMIZED) == 0 &&
                   (g_framesLeft > 0 || io.WantTextInput)) {
            g_framesLeft = g_framesLeft > 0 ? g_framesLeft - 1 : 0;
            Render(nullptr);
        }
    }

    // Ended by a signal (logout, shutdown) during a session: the launcher takes the HUD out.
    if (IsChildRunning()) {
        SendCommand(kCommandStop);
    }
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(g_window);
    SDL_Quit();
    return 0;
}
