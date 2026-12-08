#pragma once
#include <cstdint>
#include <string>

namespace aegis::win {

// UTF-8 <-> UTF-16 conversions (CP_UTF8).
std::wstring toWide(const std::string& utf8);
std::string toUtf8(const std::wstring& wide);

// File helpers. Paths are UTF-8 on the C++ side.
bool readFileUtf8(const std::string& path, std::string& out);
// Writes via a temporary file + rename so a crash cannot corrupt the original.
bool writeFileAtomicUtf8(const std::string& path, const std::string& data);
bool fileExistsUtf8(const std::string& path);
uint64_t fileSizeUtf8(const std::string& path);
uint64_t dirSizeUtf8(const std::string& path); // recursive, 0 on error
bool ensureDirUtf8(const std::string& path);
bool deleteTreeUtf8(const std::string& path);

std::string formatBytes(uint64_t bytes);
int64_t nowUnix();
std::string formatTime(int64_t unixSeconds); // "2026-12-07 14:32" local
std::string nowTimestamp();                  // "2026-12-07 14:32:05" local
std::string lastErrorString(unsigned long err); // FormatMessage, trimmed

} // namespace aegis::win
