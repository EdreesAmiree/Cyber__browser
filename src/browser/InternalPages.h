#pragma once
#include <string>

#include "../storage/Settings.h"
#include "../storage/Stores.h"

namespace aegis::pages {

// HTML for internal aegis:// pages, rendered with NavigateToString. Pages
// communicate back to the shell via chrome.webview.postMessage (JSON).
std::string newTabPage(const Settings& settings, const BookmarkStore& bookmarks,
                       bool isPrivate);
std::string downloadsPage();
std::string toolsPage();
std::string securityDashboard(const Settings& settings);
std::string settingsPage(const Settings& settings);
std::string errorPage(const std::wstring& url, int webError, const std::string& description);
std::string helpPage();
std::string errorDescription(int webError);

} // namespace aegis::pages
