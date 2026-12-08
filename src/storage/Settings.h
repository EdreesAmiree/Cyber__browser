#pragma once
#include <map>
#include <string>
#include <vector>

namespace aegis {

struct SearchEngine {
    std::string id;
    std::string name;
    std::string templateUrl; // contains "{q}"
};

const std::vector<SearchEngine>& searchEngines();
const SearchEngine* findSearchEngine(const std::string& id);

struct Settings {
    std::string homepage = "aegis://newtab";
    std::string searchEngineId = "google";
    // Ordered toolbar items; address is mandatory and menu remains available.
    std::string toolbarOrder = "back,forward,reload,home,address,security,downloads";
    std::string homeBackground = "aurora";
    std::string homeColor = "#101c28";
    int homeImageShade = 65; // percentage, home image overlay only
    std::string homeImage; // user-selected data URL, bounded for NavigateToString
    std::string downloadDir; // empty = %USERPROFILE%\Downloads
    bool httpsFirst = true;
    bool blockThirdPartyCookies = true;
    bool trackingProtection = true;
    int referrerPolicy = 1; // 0 = default, 1 = strict (strip cross-origin), 2 = never send
    int webrtcPolicy = 1;   // 0 = allow, 1 = hide local IPs, 2 = block
    std::string userAgentOverride; // empty = default
    bool dnsOverHttps = false;
    bool restoreSession = true;
    bool devToolsEnabled = false;
    bool confirmExternalApps = true;
    bool clearCacheOnStart = false;
    // Per-site permission decisions: key "origin|kind" -> 1 = allow, 2 = deny.
    std::map<std::string, int> sitePermissions;
    // Window state.
    int winX = 100, winY = 100, winW = 1280, winH = 800;
    bool winMaximized = false;

    bool load(const std::string& path);
    bool save(const std::string& path) const;
    std::string searchTemplate() const;
    std::string effectiveDownloadDir(const std::string& fallback) const;
    // Chromium switches applied at environment creation (require restart).
    std::wstring browserArguments() const;
};

} // namespace aegis
