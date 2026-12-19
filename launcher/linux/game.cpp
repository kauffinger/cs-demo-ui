#include "game.h"

#include <dirent.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>

#include "config.h"
#include "text.h"
#include "vdf.h"

bool ReadFileBytes(const std::string& path, std::string* bytes, size_t limit) {
    FILE* file = fopen(path.c_str(), "rbe");
    if (file == nullptr) {
        return false;
    }
    bytes->clear();
    char buffer[65536];
    size_t read;
    while (bytes->size() < limit && (read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        bytes->append(buffer, read);
    }
    bool ok = !ferror(file);
    fclose(file);
    if (bytes->size() > limit) {
        bytes->resize(limit);
    }
    return ok;
}

bool Exists(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

std::string FileName(const std::string& path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string FolderOf(const std::string& path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
}

std::string ExecutableFolder() {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    return length > 0 ? FolderOf(std::string(path, (size_t)length)) : ".";
}

std::vector<Process> FindProcesses(const std::string& name) {
    std::vector<Process> found;
    DIR* proc = opendir("/proc");
    if (proc == nullptr) {
        return found;
    }
    while (dirent* entry = readdir(proc)) {
        pid_t pid = (pid_t)atoi(entry->d_name);
        std::string comm;
        std::string folder = std::string("/proc/") + entry->d_name;
        if (pid <= 0 || !ReadFileBytes(folder + "/comm", &comm) || Trim(comm) != name) {
            continue;
        }
        Process process = {pid, name, {}};
        std::string line;
        ReadFileBytes(folder + "/cmdline", &line);
        for (size_t start = 0; start < line.size();) {
            size_t end = line.find('\0', start);
            end = end == std::string::npos ? line.size() : end;
            process.arguments.push_back(line.substr(start, end - start));
            start = end + 1;
        }
        // A process that exited but wasn't waited for has no command line left.
        if (!process.arguments.empty()) {
            found.push_back(process);
        }
    }
    closedir(proc);
    return found;
}

bool IsSteamRunning() { return !FindProcesses("steam").empty(); }

std::string FindSteamFolder() {
    const char* home = getenv("HOME");
    if (home == nullptr) {
        return "";
    }
    for (const char* folder : {"/.local/share/Steam", "/.steam/steam", "/.steam/root",
                               "/.var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
        std::string path = std::string(home) + folder;
        if (Exists(path + "/steamapps")) {
            return path;
        }
    }
    return "";
}

std::string FindSteamApp(const std::string& steam, const char* appId, const char* installDir, const char* file) {
    std::vector<std::string> libraries;
    std::string text, ignored;
    VdfNode folders;
    if (ReadFileBytes(steam + "/steamapps/libraryfolders.vdf", &text) && ParseVdf(text, &folders, &ignored)) {
        libraries = FindSteamLibraries(folders, appId);
    }
    libraries.push_back(steam);
    for (const std::string& library : libraries) {
        std::string folder = installDir;
        VdfNode manifest;
        if (ReadFileBytes(library + "/steamapps/appmanifest_" + appId + ".acf", &text) &&
            ParseVdf(text, &manifest, &ignored)) {
            const VdfNode* state = FindVdfChild(manifest, "AppState");
            const VdfNode* name = state != nullptr ? FindVdfChild(*state, "installdir") : nullptr;
            if (name != nullptr && !name->isBlock && !name->value.empty()) {
                folder = name->value;
            }
        }
        std::string candidate = library + "/steamapps/common/" + folder;
        if (Exists(candidate + "/" + file)) {
            return candidate;
        }
    }
    return "";
}

unsigned long long SignedInSteamId(const std::string& steam) {
    std::string text, error;
    VdfNode root;
    if (!ReadFileBytes(steam + "/config/loginusers.vdf", &text) || !ParseVdf(text, &root, &error)) {
        return 0;
    }
    const VdfNode* users = FindVdfChild(root, "users");
    if (users == nullptr) {
        return 0;
    }
    // The account Steam logs in by itself ("MostRecent" in older Steam versions), else the one seen last.
    unsigned long long chosen = 0;
    unsigned long long latest = 0;
    for (const VdfNode& user : users->children) {
        unsigned long long id = strtoull(user.key.c_str(), nullptr, 10);
        if (id <= kSteamId64Base) {
            continue;
        }
        for (const char* key : {"AutoLogin", "MostRecent"}) {
            const VdfNode* flag = FindVdfChild(user, key);
            if (flag != nullptr && flag->value == "1") {
                return id;
            }
        }
        // VDF keys are case-insensitive; Steam has written both.
        const VdfNode* seen = FindVdfChild(user, "Timestamp");
        unsigned long long time = seen != nullptr ? strtoull(seen->value.c_str(), nullptr, 10) : 0;
        if (chosen == 0 || time > latest) {
            chosen = id;
            latest = time;
        }
    }
    return chosen;
}

std::string SteamLaunchOptions(const std::string& steam, unsigned long long steamId, const char* appId) {
    std::string text, error;
    VdfNode root;
    if (steamId <= kSteamId64Base ||
        !ReadFileBytes(steam + "/userdata/" + std::to_string(steamId - kSteamId64Base) + "/config/localconfig.vdf",
                       &text) ||
        !ParseVdf(text, &root, &error)) {
        return "";
    }
    const VdfNode* node = &root;
    for (const char* key : {"UserLocalConfigStore", "Software", "Valve", "Steam", "apps", appId, "LaunchOptions"}) {
        node = FindVdfChild(*node, key);
        if (node == nullptr) {
            return "";
        }
    }
    return Trim(node->value);
}
