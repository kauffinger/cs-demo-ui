
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "gameinfo_session.h"
#include "journal.h"
#include "session.h"
#include "win.h"

namespace {

const char* kGameinfo =
    "\"GameInfo\"\r\n{\r\n\tFileSystem\r\n\t{\r\n\t\tSearchPaths\r\n\t\t{\r\n\t\t\tGame\tcsgo\r\n"
    "\t\t\tGame\tcore\r\n\t\t}\r\n\t}\r\n}\r\n";

void WriteFile(const std::wstring& path, const std::string& bytes) {
    std::string error;
    REQUIRE_MESSAGE(WriteFileAtomic(path, path + L".tmp", bytes, &error), error);
}

std::string ReadFile(const std::wstring& path) {
    std::string bytes, error;
    REQUIRE_MESSAGE(ReadFileBytes(path, &bytes, &error), error);
    return bytes;
}

struct Fixture {
    std::wstring base;
    GamePaths paths;
    SessionEnv env;
    std::wstring plugin;
    std::string pluginHash;
    std::vector<std::string> said;

    Fixture() {
        static int counter = 0;
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        base = std::wstring(temp) + L"hud_tests_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
               std::to_wstring(counter++);
        DeleteTree(base);
        std::wstring root = base + L"\\cs2 copy";
        for (const wchar_t* folder : {L"", L"\\cs2 copy", L"\\cs2 copy\\game", L"\\cs2 copy\\game\\bin",
                                      L"\\cs2 copy\\game\\bin\\win64", L"\\cs2 copy\\game\\csgo"}) {
            CreateDirectoryW((base + folder).c_str(), nullptr);
        }
        paths = MakeGamePaths(root);
        WriteFile(paths.exe, "not really cs2");
        WriteFile(paths.gameinfo, kGameinfo);
        plugin = base + L"\\server.dll";
        WriteFile(plugin, std::string("MZ plugin bytes \0\x01\x02", 19));
        pluginHash = Sha256Hex(ReadFile(plugin));
        env.journalFolder = base + L"\\appdata\\cs-demo-ui\\sessions";
        env.recordingsFolder = base + L"\\Videos\\cs-demo-ui";
        env.say = [this](const std::string& text) { said.push_back(text); };
    }

    ~Fixture() { DeleteTree(base); }

    std::string Install() {
        std::string id, error;
        REQUIRE_MESSAGE(InstallSession(paths, plugin, pluginHash, env, &id, &error), error);
        return id;
    }

    bool Said(const std::string& part) const {
        for (const std::string& text : said) {
            if (text.find(part) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
};

}  // namespace

TEST_CASE("install, then clean up, leaves the folder exactly as before") {
    Fixture f;
    std::string id = f.Install();
    CHECK(ReadFile(f.paths.gameinfo).find("cs-demo-ui session " + id) != std::string::npos);
    CHECK(ReadFile(f.paths.pluginDll) == ReadFile(f.plugin));
    std::wstring journalPath = f.env.journalFolder + L"\\" + Widen(id) + L".journal";
    Journal journal;
    std::string error;
    REQUIRE(ParseJournal(ReadFile(journalPath), &journal, &error));
    CHECK(journal.gameinfoBefore == Sha256Hex(kGameinfo));
    CHECK(HasLeftovers(f.paths));
    REQUIRE(JournaledGameRoots(f.env).size() == 1);
    CHECK(SamePath(JournaledGameRoots(f.env)[0], f.paths.root));

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK(result.problem.empty());
    CHECK(f.Said("Removed the cs-demo-ui line from gameinfo.gi."));
    CHECK(f.Said("Removed the plugin folder"));
    CHECK_FALSE(f.Said("differs from before the session"));
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK_FALSE(DirectoryExists(f.paths.pluginFolder));
    CHECK_FALSE(FileExists(journalPath));
    CHECK_FALSE(HasLeftovers(f.paths));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a plugin that doesn't match the built-in hash is refused before anything changes") {
    Fixture f;
    std::string id, error;
    CHECK_FALSE(InstallSession(f.paths, f.plugin, std::string(64, '0'), f.env, &id, &error));
    CHECK(error.find("another cs-demo-ui version") != std::string::npos);
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK_FALSE(DirectoryExists(f.paths.pluginFolder));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("the hash check ignores case") {
    Fixture f;
    std::string id, error, upper = f.pluginHash;
    for (char& c : upper) {
        c = (char)toupper((unsigned char)c);
    }
    CHECK(InstallSession(f.paths, f.plugin, upper, f.env, &id, &error));
}

TEST_CASE("CS Demo Manager's install is seen") {
    Fixture f;
    CHECK_FALSE(HasCsdmInstall(f.paths));
    std::string csdm = kGameinfo;
    csdm.insert(csdm.find("\t\t\tGame\tcsgo"), "\t\t\tGame\tcsgo/csdm\r\n");
    WriteFile(f.paths.gameinfo, csdm);
    CHECK(HasCsdmInstall(f.paths));
    CHECK_FALSE(HasLeftovers(f.paths));
}

TEST_CASE("the plugin already removed the line in Connect") {
    Fixture f;
    f.Install();
    std::string withoutLine;
    RemoveSessionLines(ReadFile(f.paths.gameinfo), &withoutLine);
    WriteFile(f.paths.gameinfo, withoutLine);

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK_FALSE(f.Said("Removed the cs-demo-ui line"));
    CHECK_FALSE(f.Said("differs from before the session"));
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
}

TEST_CASE("S2: gameinfo.gi changed during the session; only our line goes") {
    Fixture f;
    f.Install();
    std::string updated = ReadFile(f.paths.gameinfo) + "// steam update\r\n";
    WriteFile(f.paths.gameinfo, updated);

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK(f.Said("differs from before the session, probably from a Steam update"));
    CHECK(ReadFile(f.paths.gameinfo) == std::string(kGameinfo) + "// steam update\r\n");
}

TEST_CASE("S1: a session that never finished is swept from its journal") {
    Fixture f;
    f.Install();
    std::vector<std::wstring> roots = JournaledGameRoots(f.env);
    REQUIRE(roots.size() == 1);
    GamePaths paths = MakeGamePaths(roots[0]);
    CHECK(HasLeftovers(paths));
    CHECK(CleanUpGameFolder(paths, f.env, 0).clean);
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a journal whose folder is gone is dropped") {
    Fixture f;
    f.Install();
    DeleteTree(f.paths.root);
    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(JournaledGameRoots(f.env).empty());
}

static HANDLE LockPluginDll(const Fixture& f) {
    return CreateFileW(f.paths.pluginDll.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

TEST_CASE("a locked server.dll keeps the journal until it can be deleted") {
    Fixture f;
    f.Install();
    HANDLE locked = LockPluginDll(f);
    REQUIRE(locked != INVALID_HANDLE_VALUE);
    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 1);
    CHECK_FALSE(result.clean);
    CHECK(result.dllLocked);
    CHECK(result.problem.find("is still in use") != std::string::npos);
    CHECK(JournaledGameRoots(f.env).size() == 1);
    CloseHandle(locked);

    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a locked server.dll still loses its gameinfo.gi line, so CS2 can't load the plugin again") {
    Fixture f;
    f.Install();
    HANDLE locked = LockPluginDll(f);
    REQUIRE(locked != INVALID_HANDLE_VALUE);
    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CloseHandle(locked);
    CHECK(result.dllLocked);
    CHECK(f.Said("Removed the cs-demo-ui line from gameinfo.gi."));
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
}

TEST_CASE("every problem of a clean-up is said, not only the last") {
    Fixture f;
    f.Install();
    WriteFile(f.paths.gameinfo, kGameinfo);
    WriteFile(f.paths.gameinfoTemp, "left over");
    HANDLE temp = CreateFileW(f.paths.gameinfoTemp.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE dll = CreateFileW(f.paths.pluginDll.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(temp != INVALID_HANDLE_VALUE);
    REQUIRE(dll != INVALID_HANDLE_VALUE);
    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CloseHandle(temp);
    CloseHandle(dll);
    CHECK_FALSE(result.clean);
    CHECK(result.problem.find("can't remove " + Narrow(f.paths.gameinfoTemp)) == 0);
    CHECK(result.problem.find("; " + Narrow(f.paths.pluginDll) + " is still in use") != std::string::npos);
    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
}

TEST_CASE("what CS2 writes into the plugin folder goes with it") {
    Fixture f;
    f.Install();
    WriteFile(f.paths.pluginFolder + L"\\ServerConfig.vdf", "\"ServerConfig\" {}");
    CreateDirectoryW((f.paths.pluginFolder + L"\\_iconcache").c_str(), nullptr);
    WriteFile(f.paths.pluginFolder + L"\\_iconcache\\a.png", "png");
    SetFileAttributesW((f.paths.pluginFolder + L"\\ServerConfig.vdf").c_str(), FILE_ATTRIBUTE_READONLY);

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK_FALSE(PathExists(f.paths.pluginFolder));
    CHECK(f.Said("with what CS2 wrote there (ServerConfig.vdf, _iconcache)"));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a link inside the plugin folder is removed, not followed") {
    Fixture f;
    f.Install();
    std::wstring outside = f.base + L"\\outside";
    CreateDirectoryW(outside.c_str(), nullptr);
    WriteFile(outside + L"\\keep.txt", "keep");
    std::wstring link = f.paths.pluginFolder + L"\\link";
    bool isLinked = CreateSymbolicLinkW(link.c_str(), outside.c_str(),
                                        SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
    if (!isLinked) {
        // A junction needs no symlink rights.
        std::wstring command = L"cmd /c mklink /J \"" + link + L"\" \"" + outside + L"\" >nul";
        isLinked = _wsystem(command.c_str()) == 0;
    }
    REQUIRE(isLinked);

    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK_FALSE(PathExists(f.paths.pluginFolder));
    CHECK(ReadFile(outside + L"\\keep.txt") == "keep");
}

static void WriteRecording(const Fixture& f, const std::wstring& folder, const std::wstring& file, const char* bytes) {
    CreateDirectoryW(f.paths.pluginMovie.c_str(), nullptr);
    CreateDirectoryW((f.paths.pluginMovie + L"\\" + folder).c_str(), nullptr);
    WriteFile(f.paths.pluginMovie + L"\\" + folder + L"\\" + file, bytes);
}

TEST_CASE("startmovie recordings are saved before the plugin folder goes") {
    Fixture f;
    f.Install();
    WriteRecording(f, L"2026_11_03_12_10_36", L"hudtest0000.jpg", "frame 0");
    WriteRecording(f, L"2026_11_03_12_10_36", L"hudtest0001.jpg", "frame 1");
    WriteFile(f.paths.pluginMovie + L"\\hudtest.wav", "audio");

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK_FALSE(PathExists(f.paths.pluginFolder));
    std::wstring saved = f.env.recordingsFolder + L"\\2026_11_03_12_10_36";
    CHECK(ReadFile(saved + L"\\hudtest0000.jpg") == "frame 0");
    CHECK(ReadFile(saved + L"\\hudtest0001.jpg") == "frame 1");
    CHECK(ReadFile(f.env.recordingsFolder + L"\\hudtest.wav") == "audio");
    CHECK(f.Said("Saved the startmovie recordings to"));
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a recording named like an earlier one gets a new name") {
    Fixture f;
    f.Install();
    std::string error;
    REQUIRE(CreateFolderTree(f.env.recordingsFolder + L"\\2026_11_03_12_10_36", &error));
    WriteFile(f.env.recordingsFolder + L"\\2026_11_03_12_10_36\\earlier.jpg", "earlier");
    WriteRecording(f, L"2026_11_03_12_10_36", L"later.jpg", "later");

    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(ReadFile(f.env.recordingsFolder + L"\\2026_11_03_12_10_36\\earlier.jpg") == "earlier");
    CHECK_FALSE(FileExists(f.env.recordingsFolder + L"\\2026_11_03_12_10_36\\later.jpg"));
    CHECK(ReadFile(f.env.recordingsFolder + L"\\2026_11_03_12_10_36 (2)\\later.jpg") == "later");
}

TEST_CASE("recordings that can't be saved keep the folder, but not the DLL or the line") {
    Fixture f;
    f.Install();
    WriteRecording(f, L"2026_11_03_12_10_36", L"hudtest0000.jpg", "frame 0");
    WriteFile(f.base + L"\\blocked", "a file");
    std::wstring wanted = f.env.recordingsFolder;
    f.env.recordingsFolder = f.base + L"\\blocked\\cs-demo-ui";

    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK_FALSE(result.clean);
    CHECK(result.problem.find("startmovie") != std::string::npos);
    CHECK(f.Said("Removed the cs-demo-ui line from gameinfo.gi."));
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    CHECK_FALSE(FileExists(f.paths.pluginDll));
    CHECK(ReadFile(f.paths.pluginMovie + L"\\2026_11_03_12_10_36\\hudtest0000.jpg") == "frame 0");
    CHECK(JournaledGameRoots(f.env).size() == 1);

    f.env.recordingsFolder = wanted;
    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(ReadFile(wanted + L"\\2026_11_03_12_10_36\\hudtest0000.jpg") == "frame 0");
    CHECK(JournaledGameRoots(f.env).empty());
}

TEST_CASE("a locked server.dll leaves the recordings, which CS2 may still be writing, where they are") {
    Fixture f;
    f.Install();
    WriteRecording(f, L"2026_11_03_12_10_36", L"hudtest0000.jpg", "frame 0");
    HANDLE locked = LockPluginDll(f);
    REQUIRE(locked != INVALID_HANDLE_VALUE);
    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CloseHandle(locked);
    CHECK(result.dllLocked);
    CHECK(ReadFile(f.paths.pluginMovie + L"\\2026_11_03_12_10_36\\hudtest0000.jpg") == "frame 0");
    CHECK_FALSE(PathExists(f.env.recordingsFolder));
}

TEST_CASE("without recordings, no recordings folder is created") {
    Fixture f;
    f.Install();
    CreateDirectoryW(f.paths.pluginMovie.c_str(), nullptr);
    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK_FALSE(PathExists(f.env.recordingsFolder));
}

TEST_CASE("a link inside the recordings is left behind, not followed") {
    Fixture f;
    f.Install();
    WriteRecording(f, L"clip", L"a.jpg", "a");
    std::wstring outside = f.base + L"\\outside";
    CreateDirectoryW(outside.c_str(), nullptr);
    WriteFile(outside + L"\\keep.txt", "keep");
    std::wstring link = f.paths.pluginMovie + L"\\link";
    std::wstring command = L"cmd /c mklink /J \"" + link + L"\" \"" + outside + L"\" >nul";
    REQUIRE(_wsystem(command.c_str()) == 0);

    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(ReadFile(f.env.recordingsFolder + L"\\clip\\a.jpg") == "a");
    CHECK_FALSE(PathExists(f.env.recordingsFolder + L"\\link"));
    CHECK(ReadFile(outside + L"\\keep.txt") == "keep");
}

TEST_CASE("MoveTree's walk to another drive, run on one: it skips links and removes what it moved") {
    Fixture f;
    std::wstring from = f.base + L"\\from";
    std::wstring to = f.base + L"\\to";
    std::string error;
    REQUIRE(CreateFolderTree(from + L"\\clip", &error));
    WriteFile(from + L"\\clip\\a.jpg", "a");
    WriteFile(from + L"\\b.wav", "b");

    SUBCASE("without links, the source goes") {
        REQUIRE_MESSAGE(MoveFolderContents(from, to, &error), error);
        CHECK_FALSE(PathExists(from));
    }
    SUBCASE("a link stays behind with the source folder, its target untouched") {
        std::wstring outside = f.base + L"\\outside";
        CreateDirectoryW(outside.c_str(), nullptr);
        WriteFile(outside + L"\\keep.txt", "keep");
        std::wstring command = L"cmd /c mklink /J \"" + from + L"\\link\" \"" + outside + L"\" >nul";
        REQUIRE(_wsystem(command.c_str()) == 0);
        REQUIRE_MESSAGE(MoveFolderContents(from, to, &error), error);
        CHECK(PathExists(from + L"\\link"));
        CHECK_FALSE(PathExists(to + L"\\link"));
        CHECK(ReadFile(outside + L"\\keep.txt") == "keep");
    }
    CHECK(ReadFile(to + L"\\clip\\a.jpg") == "a");
    CHECK(ReadFile(to + L"\\b.wav") == "b");
}

TEST_CASE("a playable copy left beside its demo goes at the next start, the demo about to play stays") {
    Fixture f;
    std::wstring copies = f.base + L"\\appdata\\cs-demo-ui\\playable";
    std::wstring demos = f.base + L"\\demos";
    std::string error;
    REQUIRE(CreateFolderTree(copies, &error));
    REQUIRE(CreateFolderTree(demos, &error));
    std::wstring left = demos + L"\\a.playable.dem";
    std::wstring playing = demos + L"\\b.playable.dem";
    WriteFile(demos + L"\\a.dem", "demo");
    WriteFile(left, "copy");
    WriteFile(left + L".json", "sequences");
    WriteFile(playing, "copy");
    WriteFile(copies + L"\\c.dem", "copy");
    REQUIRE_MESSAGE(NoteCopyBesideDemo(copies, left, &error), error);
    REQUIRE_MESSAGE(NoteCopyBesideDemo(copies, playing, &error), error);

    SweepPlayableCopies(copies, playing);
    CHECK_FALSE(FileExists(left));
    CHECK_FALSE(FileExists(left + L".json"));
    CHECK_FALSE(FileExists(copies + L"\\c.dem"));
    CHECK(FileExists(demos + L"\\a.dem"));
    CHECK(FileExists(playing));

    SweepPlayableCopies(copies, demos + L"\\a.dem");
    CHECK_FALSE(FileExists(playing));
    CHECK(ListFolder(copies).empty());
}

TEST_CASE("a playable copy beside its demo that can't be deleted yet stays noted, once") {
    Fixture f;
    std::wstring copies = f.base + L"\\appdata\\cs-demo-ui\\playable";
    std::wstring copy = f.base + L"\\a.playable.dem";
    std::string error;
    REQUIRE(CreateFolderTree(copies, &error));
    WriteFile(copy, "copy");
    REQUIRE_MESSAGE(NoteCopyBesideDemo(copies, copy, &error), error);
    REQUIRE_MESSAGE(NoteCopyBesideDemo(copies, copy, &error), error);
    CHECK(ReadFile(copies + L"\\beside-demos.txt") == Narrow(copy) + "\n");

    HANDLE held = CreateFileW(copy.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    SweepPlayableCopies(copies, f.base + L"\\a.dem");
    CHECK(FileExists(copy));
    CHECK(ReadFile(copies + L"\\beside-demos.txt") == Narrow(copy) + "\n");
    CloseHandle(held);

    SweepPlayableCopies(copies, f.base + L"\\a.dem");
    CHECK_FALSE(FileExists(copy));
    CHECK(ListFolder(copies).empty());
}

TEST_CASE("a playable copy beside its demo never takes the player's own file") {
    Fixture f;
    std::wstring copies = f.base + L"\\appdata\\cs-demo-ui\\playable";
    std::wstring demo = f.base + L"\\a.dem";
    std::string error;
    REQUIRE(CreateFolderTree(copies, &error));
    CHECK(UnusedCopyBesideDemo(demo) == f.base + L"\\a.playable.dem");
    WriteFile(f.base + L"\\a.playable.dem", "the player's own");
    CHECK(UnusedCopyBesideDemo(demo) == f.base + L"\\a.playable-2.dem");

    std::wstring other = f.base + L"\\b.playable.dem";
    REQUIRE_MESSAGE(NoteCopyBesideDemo(copies, f.base + L"\\a.playable-2.dem", &error), error);
    REQUIRE_MESSAGE(NoteCopyBesideDemo(copies, other, &error), error);
    ForgetCopyBesideDemo(copies, f.base + L"\\a.playable-2.dem");
    CHECK(ReadFile(copies + L"\\beside-demos.txt") == Narrow(other) + "\n");
    ForgetCopyBesideDemo(copies, other);
    CHECK(ListFolder(copies).empty());
}

TEST_CASE("a session journal that can't be opened now stays for the next start, a broken one is set aside") {
    Fixture f;
    std::string id = f.Install();
    std::wstring path = f.env.journalFolder + L"\\" + Widen(id) + L".journal";
    HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    CHECK(JournaledGameRoots(f.env).empty());
    CloseHandle(held);
    CHECK(FileExists(path));
    CHECK(JournaledGameRoots(f.env).size() == 1);

    WriteFile(path, "not a journal");
    CHECK(JournaledGameRoots(f.env).empty());
    CHECK_FALSE(FileExists(path));
    CHECK(FileExists(path + L".bad"));
}

TEST_CASE("UnusedPath counts up past what exists") {
    Fixture f;
    std::wstring path = f.base + L"\\clip";
    CHECK(UnusedPath(path) == path);
    CreateDirectoryW(path.c_str(), nullptr);
    CreateDirectoryW((path + L" (2)").c_str(), nullptr);
    CHECK(UnusedPath(path) == path + L" (3)");
}

TEST_CASE("a folder tree that can't be made says why: the file in the way, not the folders missing after it") {
    Fixture f;
    WriteFile(f.base + L"\\blocked", "a file");
    std::string error;
    CHECK_FALSE(CreateFolderTree(f.base + L"\\blocked\\a\\b", &error));
    CHECK(error.find("(error 183)") != std::string::npos);
    CHECK(CreateFolderTree(f.base + L"\\made\\a\\b", &error));
    CHECK(DirectoryExists(f.base + L"\\made\\a\\b"));
}

TEST_CASE("installing twice without cleaning up is refused") {
    Fixture f;
    f.Install();
    std::string id, error;
    CHECK_FALSE(InstallSession(f.paths, f.plugin, f.pluginHash, f.env, &id, &error));
}

TEST_CASE("an install that fails after its first step leaves a journal, so the next start sweeps the folder") {
    Fixture f;
    std::string id, error;
    HANDLE locked = INVALID_HANDLE_VALUE;
    SUBCASE("at server.dll") { REQUIRE_MESSAGE(CreateFolderTree(f.paths.pluginDll, &error), error); }
    SUBCASE("at the gameinfo.gi line") {
        locked = CreateFileW(f.paths.gameinfoTemp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                             nullptr);
        REQUIRE(locked != INVALID_HANDLE_VALUE);
    }
    CHECK_FALSE(InstallSession(f.paths, f.plugin, f.pluginHash, f.env, &id, &error));
    if (locked != INVALID_HANDLE_VALUE) {
        CloseHandle(locked);
    }
    CHECK(ReadFile(f.paths.gameinfo) == kGameinfo);
    GamePaths other = MakeGamePaths(f.base + L"\\other");
    std::vector<std::wstring> folders = FoldersToSweep(other, f.env);
    REQUIRE(folders.size() == 1);
    CHECK(SamePath(folders[0], f.paths.root));
}

TEST_CASE("the folders swept before a session: journaled ones, and this one with leftovers") {
    Fixture f;
    CHECK(FoldersToSweep(f.paths, f.env).empty());

    WriteFile(f.paths.gameinfoTemp, kGameinfo);
    CHECK(HasLeftovers(f.paths));
    std::vector<std::wstring> folders = FoldersToSweep(f.paths, f.env);
    REQUIRE(folders.size() == 1);
    CHECK(SamePath(folders[0], f.paths.root));
    CleanupResult result = CleanUpGameFolder(f.paths, f.env, 0);
    CHECK(result.clean);
    CHECK_FALSE(FileExists(f.paths.gameinfoTemp));
    CHECK(FoldersToSweep(f.paths, f.env).empty());

    f.Install();
    folders = FoldersToSweep(f.paths, f.env);
    REQUIRE(folders.size() == 1);
    CHECK(SamePath(folders[0], f.paths.root));

    GamePaths other = MakeGamePaths(f.base + L"\\other");
    folders = FoldersToSweep(other, f.env);
    REQUIRE(folders.size() == 1);
    CHECK(SamePath(folders[0], f.paths.root));
    CHECK(CleanUpGameFolder(f.paths, f.env, 0).clean);
    CHECK(FoldersToSweep(other, f.env).empty());
}

TEST_CASE("an executable starts only with the SHA-256 the launcher was built with") {
    Fixture fixture;
    wchar_t system[MAX_PATH] = {};
    REQUIRE(GetSystemDirectoryW(system, MAX_PATH) > 0);
    std::wstring tool = fixture.base + L"\\hud-history.exe";
    REQUIRE(CopyFileW((std::wstring(system) + L"\\cmd.exe").c_str(), tool.c_str(), TRUE));
    std::string hash = Sha256Hex(ReadFile(tool));
    std::string upper = hash;
    for (char& c : upper) {
        c = (char)toupper((unsigned char)c);
    }

    PROCESS_INFORMATION process = {};
    std::string error;
    REQUIRE_MESSAGE(StartVerifiedProcess(tool, upper, L"hud-history.exe /c exit 7", CREATE_NO_WINDOW, fixture.base,
                                         &process, &error),
                    error);
    CHECK(WaitForSingleObject(process.hProcess, 10000) == WAIT_OBJECT_0);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CHECK(code == 7);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);

    process = {};
    CHECK_FALSE(StartVerifiedProcess(tool, std::string(64, '0'), L"hud-history.exe /c exit 7", CREATE_NO_WINDOW,
                                     fixture.base, &process, &error));
    CHECK(error.find("has SHA-256 " + hash + ", not " + std::string(64, '0')) != std::string::npos);
    CHECK(process.hProcess == nullptr);
    CHECK_FALSE(StartVerifiedProcess(fixture.base + L"\\missing.exe", hash, L"missing.exe", CREATE_NO_WINDOW,
                                     fixture.base, &process, &error));
    CHECK(error.find("can't open") != std::string::npos);
}
