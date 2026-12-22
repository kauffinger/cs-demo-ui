#include "win.h"

#include <bcrypt.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <winevt.h>

#include <algorithm>

#include "text.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "wevtapi.lib")

bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
}

bool EndsWithIgnoreCase(const std::wstring& text, const std::wstring& end) {
    return text.size() >= end.size() && EqualsIgnoreCase(text.substr(text.size() - end.size()), end);
}

static uint64_t Join(DWORD high, DWORD low) { return (uint64_t)high << 32 | low; }

static bool ReadOpenFile(HANDLE file, const std::wstring& path, std::string* bytes, std::string* error) {
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart > 256LL * 1024 * 1024) {
        *error = "can't read the size of " + Narrow(path);
        return false;
    }
    bytes->assign((size_t)size.QuadPart, '\0');
    size_t done = 0;
    while (done < bytes->size()) {
        DWORD read = 0;
        DWORD chunk = (DWORD)std::min<size_t>(bytes->size() - done, 1 << 20);
        if (!ReadFile(file, bytes->data() + done, chunk, &read, nullptr) || read == 0) {
            *error = "can't read " + Narrow(path) + ": " + ErrorText(GetLastError());
            return false;
        }
        done += read;
    }
    return true;
}

bool ReadFileBytes(const std::wstring& path, std::string* bytes, std::string* error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = "can't open " + Narrow(path) + ": " + ErrorText(GetLastError());
        return false;
    }
    bool ok = ReadOpenFile(file, path, bytes, error);
    CloseHandle(file);
    return ok;
}

bool PathExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool FileSizeAndTime(const std::wstring& path, uint64_t* size, uint64_t* lastWriteFileTime) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    *size = Join(data.nFileSizeHigh, data.nFileSizeLow);
    *lastWriteFileTime = Join(data.ftLastWriteTime.dwHighDateTime, data.ftLastWriteTime.dwLowDateTime);
    return true;
}

uint64_t FileTimeNow() {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return Join(now.dwHighDateTime, now.dwLowDateTime);
}

std::vector<std::wstring> ListFolder(const std::wstring& path) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data = {};
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        return names;
    }
    do {
        std::wstring name = data.cFileName;
        if (name != L"." && name != L"..") {
            names.push_back(name);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return names;
}

bool MoveTree(const std::wstring& from, const std::wstring& to, std::string* error) {
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    DWORD failure = GetLastError();
    DWORD attributes = GetFileAttributesW(from.c_str());
    bool isFolder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
    if (failure != ERROR_NOT_SAME_DEVICE || !isFolder) {
        *error = "can't move " + Narrow(from) + " to " + Narrow(to) + ": " + ErrorText(failure);
        return false;
    }
    return MoveFolderContents(from, to, error);
}

bool MoveFolderContents(const std::wstring& from, const std::wstring& to, std::string* error) {
    if (!CreateDirectoryW(to.c_str(), nullptr)) {
        *error = "can't create " + Narrow(to) + ": " + ErrorText(GetLastError());
        return false;
    }
    for (const std::wstring& name : ListFolder(from)) {
        std::wstring child = from + L"\\" + name;
        DWORD childAttributes = GetFileAttributesW(child.c_str());
        if (childAttributes == INVALID_FILE_ATTRIBUTES || (childAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            continue;
        }
        if (!MoveTree(child, to + L"\\" + name, error)) {
            return false;
        }
    }
    RemoveDirectoryW(from.c_str());
    return true;
}

std::wstring UnusedPath(const std::wstring& path) {
    if (!PathExists(path)) {
        return path;
    }
    for (int n = 2;; n++) {
        std::wstring candidate = path + L" (" + std::to_wstring(n) + L")";
        if (!PathExists(candidate)) {
            return candidate;
        }
    }
}

std::wstring VideosFolder() {
    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DEFAULT, nullptr, &known)) && known != nullptr) {
        std::wstring path = known;
        CoTaskMemFree(known);
        return path;
    }
    CoTaskMemFree(known);
    return GetEnv(L"USERPROFILE") + L"\\Videos";
}

bool DeleteTree(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if (attributes & FILE_ATTRIBUTE_READONLY) {
        SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    }
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        DeleteFileW(path.c_str());
    } else {
        if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            for (const std::wstring& name : ListFolder(path)) {
                DeleteTree(path + L"\\" + name);
            }
        }
        RemoveDirectoryW(path.c_str());
    }
    return !PathExists(path);
}

bool SamePath(const std::wstring& a, const std::wstring& b) { return EqualsIgnoreCase(FullPath(a), FullPath(b)); }

bool ContainsPath(const std::vector<std::wstring>& paths, const std::wstring& path) {
    return std::any_of(paths.begin(), paths.end(), [&](const std::wstring& known) { return SamePath(known, path); });
}

std::wstring ExecutableFolder() {
    std::wstring path(MAX_PATH, L'\0');
    while (true) {
        DWORD length = GetModuleFileNameW(nullptr, path.data(), (DWORD)path.size());
        if (length < path.size()) {
            path.resize(length);
            break;
        }
        path.resize(path.size() * 2);
    }
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::string Sha256Hex(const std::string& bytes) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    UCHAR digest[32] = {};
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
    ok = ok && BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
    size_t done = 0;
    while (ok && done < bytes.size()) {
        ULONG chunk = (ULONG)std::min<size_t>(bytes.size() - done, 1 << 20);
        ok = BCRYPT_SUCCESS(BCryptHashData(hash, (PUCHAR)bytes.data() + done, chunk, 0));
        done += chunk;
    }
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash != nullptr) {
        BCryptDestroyHash(hash);
    }
    if (algorithm != nullptr) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    if (!ok) {
        return "";
    }
    static const char* digits = "0123456789abcdef";
    std::string hex;
    for (UCHAR b : digest) {
        hex += digits[b >> 4];
        hex += digits[b & 15];
    }
    return hex;
}

bool Sha256File(const std::wstring& path, std::string* hex, std::string* error) {
    std::string bytes;
    if (!ReadFileBytes(path, &bytes, error)) {
        return false;
    }
    *hex = Sha256Hex(bytes);
    if (hex->empty()) {
        *error = "can't hash " + Narrow(path);
        return false;
    }
    return true;
}

bool Sha256Matches(const std::string& bytes, const std::string& expectedHex, std::string* actual) {
    *actual = Sha256Hex(bytes);
    return !actual->empty() && *actual == Lower(expectedHex);
}

bool StartProcess(const std::wstring& application, const std::wstring& commandLine, DWORD creationFlags,
                  const std::wstring& workingFolder, PROCESS_INFORMATION* process, DWORD* errorCode) {
    std::vector<wchar_t> buffer(commandLine.begin(), commandLine.end());
    buffer.push_back(L'\0');
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    if (!CreateProcessW(application.empty() ? nullptr : application.c_str(), buffer.data(), nullptr, nullptr, FALSE,
                        creationFlags, nullptr, workingFolder.empty() ? nullptr : workingFolder.c_str(), &startup,
                        process)) {
        *errorCode = GetLastError();
        return false;
    }
    return true;
}

bool StartVerifiedProcess(const std::wstring& path, const std::string& expectedSha256, const std::wstring& commandLine,
                          DWORD creationFlags, const std::wstring& workingFolder, PROCESS_INFORMATION* process,
                          std::string* error) {
    // FILE_SHARE_READ alone: no one can write, rename or delete it while open, and CreateProcessW can still run it.
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = "can't open " + Narrow(path) + ": " + ErrorText(GetLastError());
        return false;
    }
    std::string bytes;
    if (!ReadOpenFile(file, path, &bytes, error)) {
        CloseHandle(file);
        return false;
    }
    std::string hash;
    if (!Sha256Matches(bytes, expectedSha256, &hash)) {
        CloseHandle(file);
        *error = Narrow(path) + " has SHA-256 " + (hash.empty() ? std::string("(unknown)") : hash) + ", not " +
                 Lower(expectedSha256) + ". Use the files of one release together.";
        return false;
    }
    DWORD startError = 0;
    bool isStarted = StartProcess(path, commandLine, creationFlags, workingFolder, process, &startError);
    CloseHandle(file);
    if (!isStarted) {
        *error = "can't start " + Narrow(path) + ": " + ErrorText(startError);
        return false;
    }
    return true;
}

namespace {

std::wstring ImagePath(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        return L"";
    }
    std::wstring path(32768, L'\0');
    DWORD length = (DWORD)path.size();
    bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &length);
    CloseHandle(process);
    path.resize(ok ? length : 0);
    return path;
}

std::vector<ProcessInfo> ListProcesses() {
    std::vector<ProcessInfo> processes;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return processes;
    }
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        processes.push_back({entry.th32ProcessID, entry.szExeFile, L""});
    }
    CloseHandle(snapshot);
    return processes;
}

}  // namespace

std::vector<ProcessInfo> FindProcesses(const std::vector<std::wstring>& names) {
    std::vector<ProcessInfo> found;
    for (ProcessInfo& process : ListProcesses()) {
        for (const std::wstring& name : names) {
            if (EqualsIgnoreCase(process.name, name)) {
                process.imagePath = ImagePath(process.pid);
                found.push_back(process);
                break;
            }
        }
    }
    return found;
}

using NtQueryInformationProcessFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
static NtQueryInformationProcessFn g_queryInformationProcess = nullptr;
static constexpr ULONG kProcessCommandLineInformation = 60;

bool GetProcessCommandLine(HANDLE process, std::wstring* commandLine, std::string* error) {
    if (g_queryInformationProcess == nullptr) {
        g_queryInformationProcess = reinterpret_cast<NtQueryInformationProcessFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    }
    NtQueryInformationProcessFn query = g_queryInformationProcess;
    if (query == nullptr) {
        *error = "NtQueryInformationProcess not found";
        return false;
    }
    struct UnicodeString {
        USHORT length;
        USHORT maximumLength;
        PWSTR buffer;
    };
    ULONG size = 0;
    query(process, kProcessCommandLineInformation, nullptr, 0, &size);
    if (size < sizeof(UnicodeString) || size > 1024 * 1024) {
        *error = "can't read the process command line: " + ErrorText(GetLastError());
        return false;
    }
    std::vector<unsigned char> buffer(size);
    LONG status = query(process, kProcessCommandLineInformation, buffer.data(), size, &size);
    if (status < 0) {
        *error = "can't read the process command line (status " + std::to_string(status) + ")";
        return false;
    }
    const UnicodeString* text = reinterpret_cast<const UnicodeString*>(buffer.data());
    commandLine->assign(text->buffer, text->length / sizeof(wchar_t));
    return true;
}

bool GetProcessCommandLineById(DWORD pid, std::wstring* commandLine, std::string* error) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        *error = "can't open process " + std::to_string(pid) + ": " + ErrorText(GetLastError());
        return false;
    }
    bool ok = GetProcessCommandLine(process, commandLine, error);
    CloseHandle(process);
    return ok;
}

Elevation GetProcessElevation(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        return GetLastError() == ERROR_ACCESS_DENIED ? Elevation::Yes : Elevation::Unknown;
    }
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) {
        DWORD error = GetLastError();
        CloseHandle(process);
        return error == ERROR_ACCESS_DENIED ? Elevation::Yes : Elevation::Unknown;
    }
    TOKEN_ELEVATION elevation = {};
    DWORD length = 0;
    bool ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &length);
    CloseHandle(token);
    CloseHandle(process);
    if (!ok) {
        return Elevation::Unknown;
    }
    return elevation.TokenIsElevated ? Elevation::Yes : Elevation::No;
}

bool IsCurrentProcessElevated() { return GetProcessElevation(GetCurrentProcessId()) == Elevation::Yes; }

bool EndProcess(HANDLE process) {
    return TerminateProcess(process, 1) && WaitForSingleObject(process, 10000) == WAIT_OBJECT_0;
}

bool EndProcess(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    if (process == nullptr) {
        return false;
    }
    bool ok = EndProcess(process);
    CloseHandle(process);
    return ok;
}

static BOOL CALLBACK CloseWindowOf(HWND window, LPARAM pid) {
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner == (DWORD)pid && IsWindowVisible(window) && GetWindow(window, GW_OWNER) == nullptr) {
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

void AskToClose(DWORD pid) { EnumWindows(CloseWindowOf, (LPARAM)pid); }

void SetOrRemoveEnv(const std::wstring& name, const std::wstring& value) {
    SetEnvironmentVariableW(name.c_str(), value.empty() ? nullptr : value.c_str());
}

bool ReadRegistryDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD* value) {
    DWORD size = sizeof(*value);
    return RegGetValueW(root, subKey, valueName, RRF_RT_REG_DWORD, nullptr, value, &size) == ERROR_SUCCESS;
}

bool ReadRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, std::wstring* value) {
    DWORD size = 0;
    if (RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return false;
    }
    std::wstring buffer(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, buffer.data(), &size) != ERROR_SUCCESS) {
        return false;
    }
    buffer.resize(wcsnlen(buffer.c_str(), buffer.size()));
    *value = buffer;
    return true;
}

std::vector<BlockedLoad> BlockedLoadsSince(uint64_t fileTime) {
    std::vector<BlockedLoad> blocks;
    FILETIME since = {(DWORD)fileTime, (DWORD)(fileTime >> 32)};
    SYSTEMTIME utc;
    if (!FileTimeToSystemTime(&since, &utc)) {
        return blocks;
    }
    // Event 3077: an enforced policy refused the load.
    wchar_t query[160];
    swprintf(query, 160, L"*[System[EventID=3077 and TimeCreated[@SystemTime>='%04u-%02u-%02uT%02u:%02u:%02u.%03uZ']]]",
             utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, utc.wMilliseconds);
    EVT_HANDLE results = EvtQuery(nullptr, L"Microsoft-Windows-CodeIntegrity/Operational", query,
                                  EvtQueryChannelPath | EvtQueryForwardDirection);
    if (results == nullptr) {
        return blocks;
    }
    const wchar_t* fields[] = {L"Event/EventData/Data[@Name='File Name']", L"Event/EventData/Data[@Name='PolicyName']"};
    EVT_HANDLE context = EvtCreateRenderContext(2, fields, EvtRenderContextValues);
    EVT_HANDLE event = nullptr;
    DWORD returned = 0;
    while (context != nullptr && EvtNext(results, 1, &event, 1000, 0, &returned)) {
        std::vector<EVT_VARIANT> values(64);
        DWORD used = 0;
        DWORD count = 0;
        DWORD size = (DWORD)(values.size() * sizeof(EVT_VARIANT));
        if (!EvtRender(context, event, EvtRenderEventValues, size, values.data(), &used, &count) &&
            GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            values.resize(used / sizeof(EVT_VARIANT) + 1);
            size = (DWORD)(values.size() * sizeof(EVT_VARIANT));
            if (!EvtRender(context, event, EvtRenderEventValues, size, values.data(), &used, &count)) {
                count = 0;
            }
        }
        if (count == 2 && values[0].Type == EvtVarTypeString) {
            blocks.push_back({values[0].StringVal, values[1].Type == EvtVarTypeString ? values[1].StringVal : L""});
        }
        EvtClose(event);
    }
    if (context != nullptr) {
        EvtClose(context);
    }
    EvtClose(results);
    return blocks;
}

bool IsDevicePathOf(const std::wstring& devicePath, const std::wstring& path) {
    return path.size() > 2 && path[1] == L':' && devicePath.rfind(L"\\Device\\", 0) == 0 &&
           EndsWithIgnoreCase(devicePath, path.substr(2));
}
