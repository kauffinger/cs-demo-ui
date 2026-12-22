#pragma once

#include <functional>
#include <string>
#include <vector>

struct GamePaths {
    std::wstring root;
    std::wstring binFolder;
    std::wstring exe;
    std::wstring log;
    std::wstring gameinfo;
    std::wstring gameinfoTemp;
    std::wstring steamInf;
    std::wstring settings;
    std::wstring pluginFolder;
    std::wstring pluginBin;
    std::wstring pluginDll;
    std::wstring pluginDllTemp;
    std::wstring pluginMovie;
};

GamePaths MakeGamePaths(const std::wstring& root);

using SayFn = std::function<void(const std::string&)>;
using SayAsFn = std::function<void(const char* kind, const std::string&)>;

struct SessionEnv {
    std::wstring journalFolder;
    std::wstring recordingsFolder;
    SayFn say;
    SayAsFn sayAs;
};

std::string MakeSessionId();

std::vector<std::wstring> JournalPathsFor(const std::wstring& root, const SessionEnv& env);

bool HasLeftovers(const GamePaths& paths);

bool HasCsdmInstall(const GamePaths& paths);

bool InstallSession(const GamePaths& paths, const std::wstring& pluginSource, const std::string& expectedSha256,
                    const SessionEnv& env, std::string* sessionId, std::string* error);

struct CleanupResult {
    bool clean = false;
    bool dllLocked = false;
    std::string problem;
};

CleanupResult CleanUpGameFolder(const GamePaths& paths, const SessionEnv& env, int lockWaitSeconds);

std::vector<std::wstring> JournaledGameRoots(const SessionEnv& env);

std::vector<std::wstring> FoldersToSweep(const GamePaths& current, const SessionEnv& env);

// CS Demo Manager's files, which its plugin reads next to the demo CS2 plays.
inline constexpr const wchar_t* kDemoSideFiles[] = {L".json", L".timeline.json", L".cameras.json"};

bool NoteCopyBesideDemo(const std::wstring& copiesFolder, const std::wstring& copy, std::string* error);

void ForgetCopyBesideDemo(const std::wstring& copiesFolder, const std::wstring& copy);
// <demo>.playable.dem, or a numbered name when the player has a file of that name.
std::wstring UnusedCopyBesideDemo(const std::wstring& demo);

void SweepPlayableCopies(const std::wstring& copiesFolder, const std::wstring& demo);
