#pragma once
#include <string>

namespace aegis {

// Decides what an address-bar submission should load: a URL, a search, or an
// internal aegis:// page. Applies the HTTPS-first upgrade when enabled
// (except for localhost and private IP addresses, which stay on HTTP).
std::wstring resolveNavigation(const std::wstring& input,
                               const std::string& searchTemplate, bool httpsFirst);

bool isInternalPage(const std::wstring& url);
// Returns "newtab", "settings", "error", "help", or "" for non-internal URLs.
std::string internalPageName(const std::wstring& url);

} // namespace aegis
