#include "Navigation.h"

#include "../util/UrlParser.h"
#include "../util/WinUtil.h"

namespace aegis {

std::wstring resolveNavigation(const std::wstring& input,
                               const std::string& searchTemplate, bool httpsFirst) {
    std::string utf8 = win::toUtf8(input);
    std::string out;
    InputKind kind = classifyInput(utf8, searchTemplate, out);
    if (kind == InputKind::Url && httpsFirst) {
        ParsedUrl u;
        if (parseUrl(out, u) && u.scheme == "http" && !u.host.empty() &&
            !isPrivateIp(u.host) && u.host != "localhost") {
            out.replace(0, 4, "https");
        }
    }
    return win::toWide(out);
}

bool isInternalPage(const std::wstring& url) {
    return url.rfind(L"aegis://", 0) == 0;
}

std::string internalPageName(const std::wstring& url) {
    if (!isInternalPage(url)) return "";
    std::string u = win::toUtf8(url);
    std::string name = u.substr(8); // strip "aegis://"
    size_t slash = name.find('/');
    if (slash != std::string::npos) name = name.substr(0, slash);
    size_t q = name.find('?');
    if (q != std::string::npos) name = name.substr(0, q);
    if (name == "newtab" || name == "security" || name == "network" || name == "tools" || name == "downloads" || name == "settings" || name == "error" || name == "help")
        return name;
    return "";
}

} // namespace aegis
