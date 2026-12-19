#pragma once

// What the Linux launcher and its window both need: files, processes and where Steam put things.
#include <sys/types.h>

#include <string>
#include <vector>

bool ReadFileBytes(const std::string& path, std::string* bytes, size_t limit = (size_t)-1);
bool Exists(const std::string& path);
std::string FileName(const std::string& path);
std::string FolderOf(const std::string& path);
std::string ExecutableFolder();

struct Process {
    pid_t pid;
    std::string name;  // /proc/<pid>/comm
    std::vector<std::string> arguments;
};

std::vector<Process> FindProcesses(const std::string& name);

bool IsSteamRunning();

// The Steam folder, empty when there is none.
std::string FindSteamFolder();

// The folder of an app in any Steam library, empty when it isn't installed.
std::string FindSteamApp(const std::string& steam, const char* appId, const char* installDir, const char* file);

// An app's launch options as set in Steam by this account, empty when it has none.
std::string SteamLaunchOptions(const std::string& steam, unsigned long long steamId, const char* appId);

// The SteamID64 of the account Steam signed in last, 0 if unknown.
unsigned long long SignedInSteamId(const std::string& steam);
