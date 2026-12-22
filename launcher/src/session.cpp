#include "session.h"

#include <cstdio>

#include "events.h"
#include "gameinfo_session.h"
#include "hud_contract.h"
#include "journal.h"
#include "win.h"

namespace {

struct JournalFile {
    std::wstring path;
    Journal journal;
};

std::vector<JournalFile> ReadJournals(const SessionEnv& env) {
    std::vector<JournalFile> journals;
    for (const std::wstring& name : ListFolder(env.journalFolder)) {
        std::wstring path = env.journalFolder + L"\\" + name;
        if (!EndsWithIgnoreCase(name, L".journal") || !FileExists(path)) {
            continue;
        }
        std::string text, error;
        Journal journal;
        if (!ReadFileBytes(path, &text, &error)) {
            env.say("Can't read the session journal " + Narrow(path) + " now: " + error);
            continue;
        }
        if (!ParseJournal(text, &journal, &error)) {
            env.say("Set aside an unreadable session journal, " + Narrow(path) + ": " + error);
            MoveFileExW(path.c_str(), (path + L".bad").c_str(), MOVEFILE_REPLACE_EXISTING);
            continue;
        }
        journals.push_back({path, journal});
    }
    return journals;
}

std::vector<JournalFile> JournalsFor(const GamePaths& paths, const SessionEnv& env) {
    std::vector<JournalFile> matching;
    for (const JournalFile& file : ReadJournals(env)) {
        if (SamePath(Widen(file.journal.gameRoot), paths.root)) {
            matching.push_back(file);
        }
    }
    return matching;
}

bool LeftoversIn(const GamePaths& paths, const std::string& gameinfo) {
    return HasSessionLine(gameinfo) || PathExists(paths.pluginFolder) || FileExists(paths.gameinfoTemp);
}

}  // namespace

std::string MakeSessionId() {
    SYSTEMTIME time = {};
    GetLocalTime(&time);
    char id[64] = {};
    snprintf(id, sizeof(id), "%04u%02u%02u-%02u%02u%02u-%lu", time.wYear, time.wMonth, time.wDay, time.wHour,
             time.wMinute, time.wSecond, GetCurrentProcessId());
    return id;
}

std::vector<std::wstring> JournalPathsFor(const std::wstring& root, const SessionEnv& env) {
    std::vector<std::wstring> paths;
    for (const JournalFile& file : ReadJournals(env)) {
        if (SamePath(Widen(file.journal.gameRoot), root)) {
            paths.push_back(file.path);
        }
    }
    return paths;
}

GamePaths MakeGamePaths(const std::wstring& root) {
    GamePaths paths;
    paths.root = FullPath(root);
    std::wstring game = paths.root + L"\\game";
    paths.binFolder = game + L"\\bin\\win64";
    paths.exe = paths.binFolder + L"\\cs2.exe";
    paths.log = paths.binFolder + L"\\" + Widen(kHudLogFile);
    std::wstring csgo = game + L"\\csgo";
    paths.gameinfo = csgo + L"\\gameinfo.gi";
    paths.gameinfoTemp = paths.gameinfo + Widen(kGameinfoTempSuffix);
    paths.steamInf = csgo + L"\\steam.inf";
    paths.settings = csgo + L"\\cfg\\" + Widen(kHudSettingsFile);
    paths.pluginFolder = csgo + L"\\" + Widen(kSessionFolder);
    paths.pluginBin = paths.pluginFolder + L"\\bin";
    paths.pluginDll = paths.pluginBin + L"\\server.dll";
    paths.pluginDllTemp = paths.pluginDll + L".tmp";
    paths.pluginMovie = paths.pluginFolder + L"\\movie";
    return paths;
}

bool HasLeftovers(const GamePaths& paths) {
    std::string content, error;
    if (!ReadFileBytes(paths.gameinfo, &content, &error)) {
        content.clear();
    }
    return LeftoversIn(paths, content);
}

bool HasCsdmInstall(const GamePaths& paths) {
    std::string content, error;
    return ReadFileBytes(paths.gameinfo, &content, &error) && HasCsdmLine(content);
}

bool InstallSession(const GamePaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                    const SessionEnv& env, std::string* sessionId, std::string* error) {
    // The hashed bytes, not CopyFileW: it would copy alternate data streams and attributes too.
    std::string plugin;
    if (!ReadFileBytes(pluginSource, &plugin, error)) {
        return false;
    }
    std::string pluginHash;
    if (!Sha256Matches(plugin, expectedSha256, &pluginHash)) {
        *error = "server.dll is from another cs-demo-ui version, or was changed. Unzip cs-demo-ui again.";
        return false;
    }

    std::string original;
    if (!ReadFileBytes(paths.gameinfo, &original, error)) {
        return false;
    }
    std::string id = MakeSessionId();
    std::string patched;
    if (!InsertSessionLine(original, id, &patched, error)) {
        return false;
    }

    *sessionId = id;
    Journal journal;
    journal.gameRoot = Narrow(paths.root);
    journal.gameinfoBefore = Sha256Hex(original);
    std::wstring journalPath = env.journalFolder + L"\\" + Widen(id) + L".journal";
    if (!CreateFolderTree(env.journalFolder, error) ||
        !WriteFileAtomic(journalPath, journalPath + L".tmp", SerializeJournal(journal), error)) {
        return false;
    }

    if (!CreateFolderTree(paths.pluginBin, error) ||
        !WriteFileAtomic(paths.pluginDll, paths.pluginDllTemp, plugin, error)) {
        return false;
    }
    std::string copiedHash;
    if (!Sha256File(paths.pluginDll, &copiedHash, error)) {
        return false;
    }
    if (copiedHash != pluginHash) {
        *error = "the copied server.dll doesn't match the original";
        return false;
    }

    std::string current;
    if (!ReadFileBytes(paths.gameinfo, &current, error)) {
        return false;
    }
    if (current != original) {
        *error = "CS2's files changed while the HUD was added. If Steam is updating CS2, try again once it's done.";
        return false;
    }
    if (!WriteFileAtomic(paths.gameinfo, paths.gameinfoTemp, patched, error)) {
        return false;
    }
    std::string check;
    if (!ReadFileBytes(paths.gameinfo, &check, error)) {
        return false;
    }
    if (check != patched) {
        *error = "gameinfo.gi doesn't read back as written";
        return false;
    }
    return true;
}

static bool SaveRecordings(const GamePaths& paths, const SessionEnv& env, std::string* error) {
    DWORD attributes = GetFileAttributesW(paths.pluginMovie.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        return true;
    }

    std::vector<std::wstring> recordings;
    for (const std::wstring& name : ListFolder(paths.pluginMovie)) {
        DWORD entry = GetFileAttributesW((paths.pluginMovie + L"\\" + name).c_str());
        if (entry != INVALID_FILE_ATTRIBUTES && !(entry & FILE_ATTRIBUTE_REPARSE_POINT)) {
            recordings.push_back(name);
        }
    }
    if (recordings.empty()) {
        return true;
    }
    if (env.recordingsFolder.empty()) {
        *error = "no folder to save them to";
        return false;
    }
    if (!CreateFolderTree(env.recordingsFolder, error)) {
        return false;
    }

    std::string names;
    for (const std::wstring& name : recordings) {
        std::wstring target = UnusedPath(env.recordingsFolder + L"\\" + name);
        if (!MoveTree(paths.pluginMovie + L"\\" + name, target, error)) {
            return false;
        }
        size_t slash = target.find_last_of(L'\\');
        names += (names.empty() ? "" : ", ") + Narrow(target.substr(slash + 1));
    }
    std::string saved = "Saved the startmovie recording" + std::string(recordings.size() == 1 ? "" : "s") + " to " +
                        Narrow(env.recordingsFolder) + ": " + names + ".";
    if (env.sayAs) {
        env.sayAs(kEventRecordings, saved);
    } else {
        env.say(saved);
    }
    return true;
}

CleanupResult CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds) {
    CleanupResult result;
    auto addProblem = [&](const std::string& problem) {
        result.problem += (result.problem.empty() ? "" : "; ") + problem;
    };
    std::vector<JournalFile> journals = JournalsFor(paths, env);
    std::string error;

    std::string content;
    bool hasGameinfo = FileExists(paths.gameinfo);
    if (hasGameinfo) {
        if (!ReadFileBytes(paths.gameinfo, &content, &error)) {
            result.problem = error;
            return result;
        }
        std::string cleaned;
        if (RemoveSessionLines(content, &cleaned) > 0) {
            if (!WriteFileAtomic(paths.gameinfo, paths.gameinfoTemp, cleaned, &error)) {
                result.problem = error;
                return result;
            }
            content = cleaned;
            env.say("Removed the cs-demo-ui line from gameinfo.gi.");
        }
    }
    if (FileExists(paths.gameinfoTemp) && !DeleteFileW(paths.gameinfoTemp.c_str())) {
        DWORD code = GetLastError();
        addProblem("can't remove " + Narrow(paths.gameinfoTemp) + ": " + ErrorText(code));
    }

    if (PathExists(paths.pluginFolder)) {
        ULONGLONG deadline = GetTickCount64() + (ULONGLONG)lockWaitSeconds * 1000;
        bool isWaiting = false;
        while (true) {
            DeleteFileW(paths.pluginDllTemp.c_str());
            if (!FileExists(paths.pluginDll) || DeleteFileW(paths.pluginDll.c_str())) {
                break;
            }
            if (GetTickCount64() >= deadline) {
                result.dllLocked = true;
                break;
            }
            if (!isWaiting) {
                env.say("server.dll is still in use; retrying for up to " + std::to_string(lockWaitSeconds) + " s.");
                isWaiting = true;
            }
            Sleep(500);
        }
        if (result.dllLocked) {
            addProblem(Narrow(paths.pluginDll) + " is still in use. Is CS2 still running?");
        } else if (!SaveRecordings(paths, env, &error)) {
            addProblem("couldn't save the startmovie recordings in " + Narrow(paths.pluginMovie) + " (" + error +
                       "). They stay there, and hud-launcher tries again the next time it starts.");
        } else {
            std::string written;
            for (const std::wstring& name : ListFolder(paths.pluginFolder)) {
                if (!EqualsIgnoreCase(name, L"bin") && !EqualsIgnoreCase(name, L"movie")) {
                    written += (written.empty() ? "" : ", ") + Narrow(name);
                }
            }
            if (DeleteTree(paths.pluginFolder)) {
                env.say("Removed the plugin folder " + Narrow(paths.pluginFolder) +
                        (written.empty() ? "" : ", with what CS2 wrote there (" + written + ")") + ".");
            } else {
                addProblem("can't remove " + Narrow(paths.pluginFolder) + ": " + ErrorText(GetLastError()));
            }
        }
    }

    if (hasGameinfo && !journals.empty()) {
        std::string hash = Sha256Hex(content);
        bool matchesOriginal = false;
        for (const JournalFile& file : journals) {
            matchesOriginal = matchesOriginal || file.journal.gameinfoBefore == hash;
        }
        if (!matchesOriginal) {
            env.say(
                "Note: gameinfo.gi differs from before the session, probably from a Steam update meanwhile. "
                "Only the cs-demo-ui line was removed.");
        }
    }

    result.clean = !LeftoversIn(paths, content);
    if (result.clean) {
        for (const JournalFile& file : journals) {
            DeleteFileW(file.path.c_str());
        }
    }
    return result;
}

std::vector<std::wstring> JournaledGameRoots(const SessionEnv& env) {
    std::vector<std::wstring> roots;
    for (const JournalFile& file : ReadJournals(env)) {
        std::wstring root = Widen(file.journal.gameRoot);
        if (!ContainsPath(roots, root)) {
            roots.push_back(root);
        }
    }
    return roots;
}

std::vector<std::wstring> FoldersToSweep(const GamePaths& current, const SessionEnv& env) {
    std::vector<std::wstring> folders = JournaledGameRoots(env);
    if (!ContainsPath(folders, current.root) && HasLeftovers(current)) {
        folders.push_back(current.root);
    }
    return folders;
}

static const wchar_t kCopiesBesideDemosName[] = L"beside-demos.txt";

static std::wstring CopiesBesideDemosPath(const std::wstring& copiesFolder) {
    return copiesFolder + L"\\" + kCopiesBesideDemosName;
}

static std::vector<std::wstring> CopiesBesideDemos(const std::wstring& copiesFolder) {
    std::vector<std::wstring> copies;
    std::string text, error;
    if (!ReadFileBytes(CopiesBesideDemosPath(copiesFolder), &text, &error)) {
        return copies;
    }
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end;
        if (end > start) {
            copies.push_back(Widen(text.substr(start, end - start)));
        }
        start = end + 1;
    }
    return copies;
}

static bool WriteCopiesBesideDemos(const std::wstring& copiesFolder, const std::vector<std::wstring>& copies,
                                   std::string* error) {
    std::wstring path = CopiesBesideDemosPath(copiesFolder);
    if (copies.empty()) {
        DeleteFileW(path.c_str());
        return true;
    }
    std::string text;
    for (const std::wstring& copy : copies) {
        text += Narrow(copy) + "\n";
    }
    return WriteFileAtomic(path, path + L".tmp", text, error);
}

static bool DeleteCopy(const std::wstring& copy) {
    if (!DeleteFileW(copy.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        return false;
    }
    DeleteFileW((copy + L".partial").c_str());
    for (const wchar_t* suffix : kDemoSideFiles) {
        DeleteFileW((copy + suffix).c_str());
    }
    return true;
}

bool NoteCopyBesideDemo(const std::wstring& copiesFolder, const std::wstring& copy, std::string* error) {
    std::vector<std::wstring> copies = CopiesBesideDemos(copiesFolder);
    if (!ContainsPath(copies, copy)) {
        copies.push_back(copy);
    }
    return WriteCopiesBesideDemos(copiesFolder, copies, error);
}

void ForgetCopyBesideDemo(const std::wstring& copiesFolder, const std::wstring& copy) {
    std::vector<std::wstring> kept;
    for (const std::wstring& noted : CopiesBesideDemos(copiesFolder)) {
        if (!SamePath(noted, copy)) {
            kept.push_back(noted);
        }
    }
    std::string error;
    WriteCopiesBesideDemos(copiesFolder, kept, &error);
}

std::wstring UnusedCopyBesideDemo(const std::wstring& demo) {
    std::wstring stem = demo.substr(0, demo.size() - 4) + L".playable";
    std::wstring path = stem + L".dem";
    for (int n = 2; PathExists(path); n++) {
        path = stem + L"-" + std::to_wstring(n) + L".dem";
    }
    return path;
}

void SweepPlayableCopies(const std::wstring& copiesFolder, const std::wstring& demo) {
    std::vector<std::wstring> kept;
    for (const std::wstring& copy : CopiesBesideDemos(copiesFolder)) {
        if (SamePath(copy, demo) || !DeleteCopy(copy)) {
            kept.push_back(copy);
        }
    }
    for (const std::wstring& old : ListFolder(copiesFolder)) {
        if (!EqualsIgnoreCase(old, kCopiesBesideDemosName)) {
            DeleteFileW((copiesFolder + L"\\" + old).c_str());
        }
    }
    std::string error;
    WriteCopiesBesideDemos(copiesFolder, kept, &error);
}
