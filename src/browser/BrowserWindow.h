#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <WebView2.h>

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../storage/Profile.h"
#include "../storage/Settings.h"
#include "../storage/Stores.h"
#include "../ui/IconButton.h"
#include "../ui/PanelPage.h"
#include "AddressBar.h"
#include "Tab.h"
#include "TabStrip.h"

namespace aegis {

class Json;
class SidePanel;
class DownloadManager;

class BrowserWindow {
public:
    static constexpr UINT WM_AEGIS_DOWNLOAD_DONE = WM_APP + 50;
    static constexpr UINT WM_AEGIS_TABS_SCROLLED = WM_APP + 51;

    BrowserWindow(HINSTANCE hInst, Profile& profile, Settings& settings);
    ~BrowserWindow();

    bool create();
    void run();
    void shutdown();

    // --- Tabs ---
    Tab* newTab(const std::wstring& url, bool priv = false, bool activate = true);
    void closeTab(Tab* tab);
    void activateTab(Tab* tab);
    void moveTab(Tab* tab, int newIndex);
    void reopenClosedTab();
    Tab* activeTab() const { return active_; }
    const std::vector<std::unique_ptr<Tab>>& tabs() const { return tabs_; }
    int tabIndex(Tab* t) const;

    // --- Navigation ---
    void navigateActive(const std::wstring& url);
    void goBack();
    void goForward();
    void reload();
    void stop();
    void goHome();
    void onAddressEnter();

    // --- Chrome ---
    void updateChrome();
    void setFullscreen(bool on);
    void setZoom(double z);
    void zoomIn();
    void zoomOut();
    void zoomReset();
    void openPanel(PanelPage page);
    void closePanel();
    void showMainMenu();
    void showTabMenu(Tab* tab);
    void toggleBookmark();
    void showFindBar(bool show);
    bool confirmDialog(const std::wstring& title, const std::wstring& text,
                       bool defaultNo = true);
    void refreshPanel();

    // --- Accessors for panels ---
    Profile& profile() { return profile_; }
    Settings& settings() { return settings_; }
    HistoryStore& history() { return history_; }
    BookmarkStore& bookmarks() { return bookmarks_; }
    DownloadStore& downloadStore() { return downloadStore_; }
    EventLog& events() { return events_; }
    DownloadManager& downloads();
    HWND hwnd() const { return hwnd_; }
    HINSTANCE hInst() const { return hInst_; }
    HFONT fontUi() const { return fontUi_; }
    HFONT fontMono() const { return fontMono_; }
    int dpi() const { return dpi_; }
    std::string browserVersion() const;
    bool envReady() const { return envReady_; }
    void saveSettings() { settings_.save(profile_.settingsPath()); }
    // Re-applies live WebView2 settings (e.g. dev tools) to all open tabs.
    void applySettingsToTabs();

private:
    // WebView2 setup
    void initWebView2();
    void ensurePrivateEnv(std::function<void()> then);
    void createTabController(Tab* tab, const std::wstring& initialUrl);
    void wireTabEvents(Tab* tab);
    void unwireTabEvents(Tab* tab);
    void applyWebSettings(Tab* tab);
    void updateTabBounds();
    std::vector<Tab*> snapshot() const;

    // WebView2 event handlers
    void onNavStarting(Tab* tab, ICoreWebView2NavigationStartingEventArgs* args);
    void onNavCompleted(Tab* tab, ICoreWebView2NavigationCompletedEventArgs* args);
    void onSourceChanged(Tab* tab);
    void onTitleChanged(Tab* tab);
    void onFaviconChanged(Tab* tab);
    void onDownloadStarting(Tab* tab, ICoreWebView2DownloadStartingEventArgs* args);
    void onPermissionRequested(Tab* tab, ICoreWebView2PermissionRequestedEventArgs* args);
    void onCertError(Tab* tab, ICoreWebView2ServerCertificateErrorDetectedEventArgs* args);
    void onWebResourceRequested(Tab* tab, ICoreWebView2WebResourceRequestedEventArgs* args);
    void onNewWindowRequested(Tab* tab, ICoreWebView2NewWindowRequestedEventArgs* args);
    void onWebMessage(Tab* tab, ICoreWebView2WebMessageReceivedEventArgs* args);
    void onProcessFailed(Tab* tab, ICoreWebView2ProcessFailedEventArgs* args);

    // Internal pages
    void showInternalPage(Tab* tab, const std::wstring& url);
    void showErrorPage(Tab* tab, int webError, const std::wstring& url);
    void handleInternalMessage(Tab* tab, const std::string& json);
    void sendDownloadSnapshot(Tab* tab);
    void applySettingsFromJson(const Json& j);
    void clearAllCookies();
    void exportBookmarksDialog();
    void importBookmarksDialog();
    void deleteAllData();

    // Session
    void saveSession();
    void restoreSession();
    void scheduleSessionSave();

    // Layout / painting / input
    void layout();
    void paint();
    void updateTitleBar();
    void updateSecurityIndicator(Tab* tab);
    void updateZoomLabel();
    void drawCaptionButtons(HDC hdc, const RECT& rc, int titleH);
    int captionButtonAt(POINT pt) const; // 0 none, 1 min, 2 max, 3 close
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK FindEditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    bool handleShortcut(WPARAM vk, bool ctrl, bool shift, bool alt);
    void handleMenuCommand(int id);
    void findInPage(const std::wstring& text, bool backward);
    int certErrorDialog(const std::wstring& host, int status);
    int permissionDialog(const std::wstring& origin, const std::wstring& kind);
    int S(int px) const { return MulDiv(px, dpi_, 96); }

    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    HINSTANCE hInst_;
    HWND hwnd_ = nullptr;
    Profile& profile_;
    Settings& settings_;
    HistoryStore history_;
    BookmarkStore bookmarks_;
    DownloadStore downloadStore_;
    EventLog events_;

    std::vector<std::unique_ptr<Tab>> tabs_;
    Tab* active_ = nullptr;
    std::vector<SessionTab> closedStack_;
    int nextTabId_ = 1;

    Microsoft::WRL::ComPtr<ICoreWebView2Environment> env_;
    Microsoft::WRL::ComPtr<ICoreWebView2Environment> privateEnv_;
    bool envReady_ = false;
    bool privateEnvReady_ = false;
    bool privateEnvStarting_ = false;
    std::vector<std::function<void()>> privateEnvPending_;
    std::wstring privateDataDir_;

    TabStrip tabStrip_;
    AddressBar addrBar_;
    ui::IconButton btnBack_, btnFwd_, btnReload_, btnHome_, btnPanel_, btnDownloads_, btnAccount_, btnNewTab_, btnMenu_;
    ui::IconButton btnMinimize_, btnMaximize_, btnCloseWindow_;
    HWND zoomLabel_ = nullptr;
    HWND findBar_ = nullptr;
    HWND findEdit_ = nullptr;
    ui::IconButton findPrev_, findNext_, findClose_;
    SidePanel* panel_ = nullptr;
    std::unique_ptr<DownloadManager> downloads_;

    bool fullscreen_ = false;
    bool closing_ = false;
    RECT savedRect_{};
    bool savedMaximized_ = false;
    RECT contentRect_{};
    std::chrono::steady_clock::time_point navStart_{};
    bool sessionDirty_ = false;
    HFONT fontUi_ = nullptr;
    HFONT fontMono_ = nullptr;
    HICON appIcon_ = nullptr;
    int dpi_ = 96;
    int captionHover_ = 0;
    int captionDown_ = 0;
};

} // namespace aegis
