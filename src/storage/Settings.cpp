#include "Settings.h"

#include "../util/Json.h"
#include "../util/WinUtil.h"

namespace aegis {

const std::vector<SearchEngine>& searchEngines() {
    static const std::vector<SearchEngine> kEngines = {
        {"google", "Google", "https://www.google.com/search?q={q}"},
        {"duckduckgo", "DuckDuckGo", "https://duckduckgo.com/?q={q}"},
        {"bing", "Bing", "https://www.bing.com/search?q={q}"},
        {"brave", "Brave Search", "https://search.brave.com/search?q={q}"},
        {"startpage", "Startpage", "https://www.startpage.com/sp/search?query={q}"},
        {"mojeek", "Mojeek", "https://www.mojeek.com/search?q={q}"},
    };
    return kEngines;
}

const SearchEngine* findSearchEngine(const std::string& id) {
    for (const auto& e : searchEngines())
        if (e.id == id) return &e;
    return &searchEngines()[0];
}

std::string Settings::searchTemplate() const {
    const SearchEngine* e = findSearchEngine(searchEngineId);
    return e ? e->templateUrl : searchEngines()[0].templateUrl;
}

std::string Settings::effectiveDownloadDir(const std::string& fallback) const {
    return downloadDir.empty() ? fallback : downloadDir;
}

std::wstring Settings::browserArguments() const {
    std::wstring args;
    if (blockThirdPartyCookies) args += L" --block-third-party-cookies";
    if (dnsOverHttps)
        args += L" --dns-over-https-mode=secure"
                L" --dns-over-https-templates=https://cloudflare-dns.com/dns-query";
    if (webrtcPolicy == 1) args += L" --force-webrtc-ip-handling-policy=proxy-only";
    if (webrtcPolicy == 2)
        args += L" --force-webrtc-ip-handling-policy=proxy-only --disable-webrtc";
    if (!userAgentOverride.empty()) {
        args += L" --user-agent=\"";
        args += win::toWide(userAgentOverride);
        args += L"\"";
    }
    return args;
}

bool Settings::load(const std::string& path) {
    std::string text;
    if (!win::readFileUtf8(path, text)) return false;
    Json j;
    if (!Json::parse(text, j)) return false;
    if (const Json* v = j.find("homepage")) homepage = v->asString(homepage);
    if (const Json* v = j.find("searchEngineId")) searchEngineId = v->asString(searchEngineId);
    // Apply the requested Google default once to existing profiles. Users can
    // select another engine afterwards and that choice will be retained.
    const Json* migrated = j.find("googleSearchDefault2026");
    bool needsMigration = !migrated || !migrated->asBool(false);
    if (needsMigration) searchEngineId = "google";
    if (const Json* v = j.find("toolbarOrder")) toolbarOrder = v->asString(toolbarOrder);
    if (const Json* v = j.find("homeBackground")) homeBackground = v->asString(homeBackground);
    if (const Json* v = j.find("homeColor")) homeColor = v->asString(homeColor);
    if (const Json* v = j.find("homeImageShade")) {
        auto shade = v->asInt(65);
        homeImageShade = shade < 0 ? 0 : shade > 90 ? 90 : static_cast<int>(shade);
    }
    if (const Json* v = j.find("homeImage")) homeImage = v->asString(homeImage);
    if (homeImage.size() > 550000) homeImage.clear();
    if (const Json* v = j.find("downloadDir")) downloadDir = v->asString(downloadDir);
    if (const Json* v = j.find("httpsFirst")) httpsFirst = v->asBool(httpsFirst);
    if (const Json* v = j.find("blockThirdPartyCookies"))
        blockThirdPartyCookies = v->asBool(blockThirdPartyCookies);
    if (const Json* v = j.find("trackingProtection"))
        trackingProtection = v->asBool(trackingProtection);
    if (const Json* v = j.find("referrerPolicy"))
        referrerPolicy = static_cast<int>(v->asInt(referrerPolicy));
    if (const Json* v = j.find("webrtcPolicy"))
        webrtcPolicy = static_cast<int>(v->asInt(webrtcPolicy));
    if (const Json* v = j.find("userAgentOverride"))
        userAgentOverride = v->asString(userAgentOverride);
    if (const Json* v = j.find("dnsOverHttps")) dnsOverHttps = v->asBool(dnsOverHttps);
    if (const Json* v = j.find("restoreSession")) restoreSession = v->asBool(restoreSession);
    if (const Json* v = j.find("devToolsEnabled")) devToolsEnabled = v->asBool(devToolsEnabled);
    if (const Json* v = j.find("confirmExternalApps"))
        confirmExternalApps = v->asBool(confirmExternalApps);
    if (const Json* v = j.find("clearCacheOnStart")) clearCacheOnStart = v->asBool(clearCacheOnStart);
    if (const Json* v = j.find("sitePermissions"); v && v->isObject()) {
        for (const auto& [k, val] : v->asObject())
            sitePermissions[k] = static_cast<int>(val.asInt());
    }
    if (const Json* v = j.find("window"); v && v->isObject()) {
        if (const Json* x = v->find("x")) winX = static_cast<int>(x->asInt(winX));
        if (const Json* y = v->find("y")) winY = static_cast<int>(y->asInt(winY));
        if (const Json* w = v->find("w")) winW = static_cast<int>(w->asInt(winW));
        if (const Json* h = v->find("h")) winH = static_cast<int>(h->asInt(winH));
        if (const Json* m = v->find("maximized")) winMaximized = m->asBool(winMaximized);
    }
    if (needsMigration) save(path);
    return true;
}

bool Settings::save(const std::string& path) const {
    Json j = Json::object();
    j.set("version", 1);
    j.set("googleSearchDefault2026", true);
    j.set("homepage", homepage);
    j.set("searchEngineId", searchEngineId);
    j.set("toolbarOrder", toolbarOrder);
    j.set("homeBackground", homeBackground);
    j.set("homeColor", homeColor);
    j.set("homeImage", homeImage);
    j.set("homeImageShade", homeImageShade);
    j.set("downloadDir", downloadDir);
    j.set("httpsFirst", httpsFirst);
    j.set("blockThirdPartyCookies", blockThirdPartyCookies);
    j.set("trackingProtection", trackingProtection);
    j.set("referrerPolicy", referrerPolicy);
    j.set("webrtcPolicy", webrtcPolicy);
    j.set("userAgentOverride", userAgentOverride);
    j.set("dnsOverHttps", dnsOverHttps);
    j.set("restoreSession", restoreSession);
    j.set("devToolsEnabled", devToolsEnabled);
    j.set("confirmExternalApps", confirmExternalApps);
    j.set("clearCacheOnStart", clearCacheOnStart);
    Json perms = Json::object();
    for (const auto& [k, v] : sitePermissions) perms.set(k, v);
    j.set("sitePermissions", perms);
    Json win = Json::object();
    win.set("x", winX);
    win.set("y", winY);
    win.set("w", winW);
    win.set("h", winH);
    win.set("maximized", winMaximized);
    j.set("window", win);
    return win::writeFileAtomicUtf8(path, j.dump(2));
}

} // namespace aegis
