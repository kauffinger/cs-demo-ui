// win_files.h for Linux. wchar_t is UTF-32 there.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "hud_contract.h"
#include "win_files.h"

std::wstring Widen(const std::string& utf8) {
    std::wstring wide;
    for (size_t i = 0; i < utf8.size();) {
        unsigned char lead = (unsigned char)utf8[i];
        int length = lead < 0x80 ? 1 : (lead >> 5) == 6 ? 2 : (lead >> 4) == 14 ? 3 : (lead >> 3) == 30 ? 4 : 0;
        uint32_t code = length == 1 ? lead : lead & (0x7F >> length);
        bool isValid = length > 0 && i + length <= utf8.size();
        for (int j = 1; isValid && j < length; j++) {
            unsigned char next = (unsigned char)utf8[i + j];
            isValid = (next >> 6) == 2;
            code = code << 6 | (next & 0x3F);
        }
        // A byte that is no UTF-8 stays itself, as a lone surrogate Narrow turns back: a path is only bytes here.
        wide += isValid ? (wchar_t)code : (wchar_t)(0xDC00 | lead);
        i += isValid ? length : 1;
    }
    return wide;
}

std::wstring WidenCLibraryPath(const std::string& path) { return Widen(path); }

std::string Narrow(const std::wstring& wide) {
    std::string utf8;
    for (wchar_t c : wide) {
        uint32_t code = (uint32_t)c;
        if (code >= 0xDC80 && code <= 0xDCFF) {
            utf8 += (char)(code & 0xFF);
        } else if (code < 0x80) {
            utf8 += (char)code;
        } else if (code < 0x800) {
            utf8 += (char)(0xC0 | code >> 6);
            utf8 += (char)(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            utf8 += (char)(0xE0 | code >> 12);
            utf8 += (char)(0x80 | (code >> 6 & 0x3F));
            utf8 += (char)(0x80 | (code & 0x3F));
        } else {
            utf8 += (char)(0xF0 | code >> 18);
            utf8 += (char)(0x80 | (code >> 12 & 0x3F));
            utf8 += (char)(0x80 | (code >> 6 & 0x3F));
            utf8 += (char)(0x80 | (code & 0x3F));
        }
    }
    return utf8;
}

std::string ErrorText(unsigned long error) {
    return std::string(std::strerror((int)error)) + " (error " + std::to_string(error) + ")";
}

std::wstring GetEnv(const wchar_t* name) {
    const char* value = std::getenv(Narrow(name).c_str());
    return value != nullptr ? Widen(value) : L"";
}

std::wstring HudDataFolder() {
    std::wstring data = GetEnv(L"XDG_DATA_HOME");
    if (data.empty() || data[0] != L'/') {
        std::wstring home = GetEnv(L"HOME");
        if (home.empty()) {
            return L"";
        }
        data = home + L"/.local/share";
    }
    return data + L"/" + Widen(kHudDataFolder);
}

bool FileExists(const std::wstring& path) {
    struct stat info;
    return stat(Narrow(path).c_str(), &info) == 0 && !S_ISDIR(info.st_mode);
}

bool DirectoryExists(const std::wstring& path) {
    struct stat info;
    return stat(Narrow(path).c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

std::wstring FullPath(const std::wstring& path) {
    std::error_code code;
    std::string full = std::filesystem::absolute(Narrow(path), code).lexically_normal().string();
    if (code || path.empty()) {
        return path;
    }
    while (full.size() > 1 && full.back() == '/') {
        full.pop_back();
    }
    return Widen(full);
}

bool CreateFolderTree(const std::wstring& path, std::string* error) {
    std::error_code code;
    std::filesystem::create_directories(Narrow(path), code);
    if (!DirectoryExists(path)) {
        *error = "can't create " + Narrow(path) + ": " + ErrorText(code ? code.value() : ENOTDIR);
        return false;
    }
    return true;
}

static bool WriteAndRename(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                           bool isReplacing, bool* alreadyThere, std::string* error) {
    std::string target = Narrow(path);
    std::string temp = Narrow(tempPath);
    struct stat old;
    mode_t mode = stat(target.c_str(), &old) == 0 ? old.st_mode & 0777 : 0644;
    int file = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, mode);
    if (file < 0) {
        *error = "can't create " + temp + ": " + ErrorText(errno);
        return false;
    }
    size_t done = 0;
    bool ok = true;
    while (ok && done < bytes.size()) {
        ssize_t written = write(file, bytes.data() + done, bytes.size() - done);
        ok = written > 0;
        done += ok ? (size_t)written : 0;
    }
    ok = ok && fsync(file) == 0;
    int writeError = errno;
    close(file);
    if (!ok) {
        unlink(temp.c_str());
        *error = "can't write " + temp + ": " + ErrorText(writeError);
        return false;
    }
    // link() fails when the target is there, rename() replaces it.
    int result = isReplacing ? rename(temp.c_str(), target.c_str()) : link(temp.c_str(), target.c_str());
    int moveError = errno;
    if (!isReplacing || result != 0) {
        unlink(temp.c_str());
    }
    if (result != 0) {
        if (alreadyThere != nullptr) {
            *alreadyThere = moveError == EEXIST;
        }
        *error = (isReplacing ? "can't replace " : "can't create ") + target + ": " + ErrorText(moveError);
        return false;
    }
    return true;
}

bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error) {
    return WriteAndRename(path, tempPath, bytes, true, nullptr, error);
}

bool WriteNewFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                        bool* alreadyThere, std::string* error) {
    *alreadyThere = false;
    return WriteAndRename(path, tempPath, bytes, false, alreadyThere, error);
}
