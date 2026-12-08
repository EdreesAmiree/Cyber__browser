#include "WinUtil.h"

#include <windows.h>

#include <cstdio>
#include <ctime>
#include <filesystem>

namespace aegis::win {

std::wstring toWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

std::string toUtf8(const std::wstring& wide) {
    if (wide.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n,
                        nullptr, nullptr);
    return out;
}

namespace {
std::filesystem::path toPath(const std::string& utf8) {
    return std::filesystem::path(toWide(utf8));
}
} // namespace

bool readFileUtf8(const std::string& path, std::string& out) {
    std::FILE* f = nullptr;
#ifdef _MSC_VER
    if (_wfopen_s(&f, toWide(path).c_str(), L"rb") != 0) return false;
#else
    f = _wfopen(toWide(path).c_str(), L"rb");
#endif
    if (!f) return false;
    out.clear();
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    bool ok = std::ferror(f) == 0;
    if (std::fclose(f) != 0) ok = false;
    return ok;
}

bool writeFileAtomicUtf8(const std::string& path, const std::string& data) {
    std::string tmp = path + ".tmp";
    std::FILE* f = nullptr;
#ifdef _MSC_VER
    if (_wfopen_s(&f, toWide(tmp).c_str(), L"wb") != 0) return false;
#else
    f = _wfopen(toWide(tmp).c_str(), L"wb");
#endif
    if (!f) return false;
    if (!data.empty() && std::fwrite(data.data(), 1, data.size(), f) != data.size()) {
        std::fclose(f);
        DeleteFileW(toWide(tmp).c_str());
        return false;
    }
    if (std::fclose(f) != 0) {
        DeleteFileW(toWide(tmp).c_str());
        return false;
    }
    std::wstring wpath = toWide(path), wtmp = toWide(tmp);
    if (!MoveFileExW(wtmp.c_str(), wpath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(wtmp.c_str());
        return false;
    }
    return true;
}

bool fileExistsUtf8(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(toPath(path), ec);
}

uint64_t fileSizeUtf8(const std::string& path) {
    std::error_code ec;
    auto s = std::filesystem::file_size(toPath(path), ec);
    return ec ? 0 : static_cast<uint64_t>(s);
}

uint64_t dirSizeUtf8(const std::string& path) {
    std::error_code ec;
    uint64_t total = 0;
    auto it = std::filesystem::recursive_directory_iterator(toPath(path), ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code ec2;
        if (it->is_regular_file(ec2)) total += static_cast<uint64_t>(it->file_size(ec2));
    }
    return total;
}

bool ensureDirUtf8(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(toPath(path), ec);
    return !ec;
}

bool deleteTreeUtf8(const std::string& path) {
    std::error_code ec;
    std::filesystem::remove_all(toPath(path), ec);
    return !ec;
}

std::string formatBytes(uint64_t bytes) {
    char buf[64];
    if (bytes < 1024) {
        std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024) {
        std::snprintf(buf, sizeof buf, "%.1f KB", bytes / 1024.0);
    } else if (bytes < 1024ull * 1024 * 1024) {
        std::snprintf(buf, sizeof buf, "%.1f MB", bytes / (1024.0 * 1024));
    } else {
        std::snprintf(buf, sizeof buf, "%.2f GB", bytes / (1024.0 * 1024 * 1024));
    }
    return buf;
}

int64_t nowUnix() {
    return static_cast<int64_t>(std::time(nullptr));
}

std::string formatTime(int64_t unixSeconds) {
    std::time_t t = static_cast<std::time_t>(unixSeconds);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    return buf;
}

std::string nowTimestamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

std::string lastErrorString(unsigned long err) {
    LPWSTR buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, err, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    std::string out;
    if (n && buf) {
        out = toUtf8(std::wstring(buf, n));
        while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' '))
            out.pop_back();
    }
    if (buf) LocalFree(buf);
    if (out.empty()) {
        char b[32];
        std::snprintf(b, sizeof b, "error %lu", err);
        out = b;
    }
    return out;
}

} // namespace aegis::win
