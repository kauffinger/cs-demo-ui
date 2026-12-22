#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "win_files.h"

bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b);
bool EndsWithIgnoreCase(const std::wstring& text, const std::wstring& end);

bool ReadFileBytes(const std::wstring& path, std::string* bytes, std::string* error);
bool PathExists(const std::wstring& path);
bool FileSizeAndTime(const std::wstring& path, uint64_t* size, uint64_t* lastWriteFileTime);
uint64_t FileTimeNow();
bool DeleteTree(const std::wstring& path);
std::vector<std::wstring> ListFolder(const std::wstring& path);
bool MoveTree(const std::wstring& from, const std::wstring& to, std::string* error);
bool MoveFolderContents(const std::wstring& from, const std::wstring& to, std::string* error);
std::wstring UnusedPath(const std::wstring& path);
std::wstring VideosFolder();
bool SamePath(const std::wstring& a, const std::wstring& b);
bool ContainsPath(const std::vector<std::wstring>& paths, const std::wstring& path);
std::wstring ExecutableFolder();

std::string Sha256Hex(const std::string& bytes);
bool Sha256File(const std::wstring& path, std::string* hex, std::string* error);
bool Sha256Matches(const std::string& bytes, const std::string& expectedHex, std::string* actual);

bool StartProcess(const std::wstring& application, const std::wstring& commandLine, DWORD creationFlags,
                  const std::wstring& workingFolder, PROCESS_INFORMATION* process, DWORD* errorCode);
bool StartVerifiedProcess(const std::wstring& path, const std::string& expectedSha256, const std::wstring& commandLine,
                          DWORD creationFlags, const std::wstring& workingFolder, PROCESS_INFORMATION* process,
                          std::string* error);
struct ProcessInfo {
    DWORD pid;
    std::wstring name;
    std::wstring imagePath;
};
std::vector<ProcessInfo> FindProcesses(const std::vector<std::wstring>& names);
bool GetProcessCommandLine(HANDLE process, std::wstring* commandLine, std::string* error);
bool GetProcessCommandLineById(DWORD pid, std::wstring* commandLine, std::string* error);

enum class Elevation { No, Yes, Unknown };
Elevation GetProcessElevation(DWORD pid);
bool IsCurrentProcessElevated();
bool EndProcess(HANDLE process);
bool EndProcess(DWORD pid);
// As its close button does.
void AskToClose(DWORD pid);

void SetOrRemoveEnv(const std::wstring& name, const std::wstring& value);
bool ReadRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, std::wstring* value);
bool ReadRegistryDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD* value);

// A file Windows kept a process from loading, as a device path (\Device\HarddiskVolume4\...), and the code integrity
// policy that refused it.
struct BlockedLoad {
    std::wstring file;
    std::wstring policy;
};
std::vector<BlockedLoad> BlockedLoadsSince(uint64_t fileTime);
bool IsDevicePathOf(const std::wstring& devicePath, const std::wstring& path);
