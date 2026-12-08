#pragma once
#include <cstdint>
#include <string>

namespace aegis {

// Owns the on-disk profile directory (%LOCALAPPDATA%\AEGIS\Profile) and DPAPI
// protection for sensitive data. The session file (which contains browsing
// URLs) is encrypted with DPAPI current-user scope; everything else is plain
// JSON owned by the user. No passwords are stored anywhere.
class Profile {
public:
    bool init(); // resolves + creates directories; false on failure

    const std::string& dir() const { return dir_; }
    std::string settingsPath() const { return dir_ + "\\settings.json"; }
    std::string historyPath() const { return dir_ + "\\history.json"; }
    std::string bookmarksPath() const { return dir_ + "\\bookmarks.json"; }
    std::string sessionPath() const { return dir_ + "\\session.dat"; } // DPAPI-encrypted
    std::string downloadsPath() const { return dir_ + "\\downloads.json"; }
    std::string eventsPath() const { return dir_ + "\\security-events.log"; }
    std::string webViewDataDir() const { return dir_ + "\\EBWebView"; }
    std::string privateDataDir() const;    // temp dir for private windows
    std::string defaultDownloadDir() const; // %USERPROFILE%\Downloads

    bool dpapiProtect(const std::string& plain, std::string& out) const;
    bool dpapiUnprotect(const std::string& cipher, std::string& out) const;
    uint64_t totalSize() const;

private:
    std::string dir_;
};

} // namespace aegis
