#include "BrowserWindow.h"

#include <algorithm>
#include <cctype>
#include <commctrl.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <functional>
#include <set>
#include <sstream>
#include <cstring>
#include <wrl/event.h>
#include <WebView2EnvironmentOptions.h>
#include <commdlg.h>
#include <shellapi.h>
#include <utility>

#include "../ui/Icons.h"
#include "../network/NetworkPanel.h"
#include "../ui/SidePanel.h"
#include "../ui/Theme.h"
#include "../util/Html.h"
#include "../util/Json.h"
#include "../util/UrlParser.h"
#include "../util/WinUtil.h"
#include "DownloadManager.h"
#include "InternalPages.h"
#include "Navigation.h"

namespace aegis {
namespace {

constexpr wchar_t kWindowClass[] = L"AEGISBrowserWindow";
constexpr int kIconId = 101; // IDI_AEGIS (resources/aegis.rc)
constexpr int kTitleH = 36;
constexpr int kTabH = 38;
constexpr int kToolbarH = 46;
constexpr int kFindH = 36;

enum {
    IDC_BACK = 100, IDC_FWD, IDC_RELOAD, IDC_HOME, IDC_PANEL, IDC_DOWNLOADS, IDC_NEWTAB, IDC_MENU,
    IDC_FINDPREV, IDC_FINDNEXT, IDC_FINDCLOSE, IDC_MINIMIZE, IDC_MAXIMIZE, IDC_CLOSEWINDOW, IDC_ACCOUNT,
    TIMER_SESSION = 1, TIMER_PROGRESS = 2,
    IDM_NEW_TAB = 1000, IDM_NEW_PRIVATE, IDM_REOPEN_CLOSED, IDM_CLOSE_TAB, IDM_CLOSE_OTHERS,
    IDM_CLOSE_RIGHT, IDM_DUPLICATE, IDM_PIN, IDM_RELOAD_TAB, IDM_COPY_URL,
    IDM_HISTORY, IDM_DOWNLOADS, IDM_BOOKMARKS, IDM_SECURITY, IDM_NETWORK, IDM_INSPECTOR,
    IDM_DIAGNOSTICS, IDM_SETTINGS, IDM_HELP, IDM_ABOUT, IDM_EXIT, IDM_TOOLS, IDM_ZOOM_IN, IDM_ZOOM_OUT,
    IDM_ZOOM_RESET, IDM_FULLSCREEN, IDM_FIND
};

// Small built-in tracker domain list for tracking protection. This is a
// conservative starter list of well-known tracking/advertising domains, not a
// comprehensive filter list. Matching is by registrable suffix.
bool isTrackerHost(const std::string& host) {
    static const char* kTrackers[] = {
        "google-analytics.com", "googletagmanager.com", "googlesyndication.com",
        "doubleclick.net", "facebook.net", "connect.facebook.net", "hotjar.com",
        "mixpanel.com", "amplitude.com", "segment.io", "segment.com", "criteo.com",
        "adsrvr.org", "matomo.cloud", "fullstory.com", "mouseflow.com", "clarity.ms",
        "mc.yandex.ru", "mc.yandex.com", "hm.baidu.com", "taboola.com", "outbrain.com",
        "amazon-adsystem.com", "scorecardresearch.com", "quantserve.com", "nr-data.net",
        "browser-intake-datadoghq.com", "sentry-cdn.com", "intercom.io", "drift.com",
        "hubspot.com", "munchkin.marketo.net", "snap.licdn.com", "analytics.tiktok.com",
        "bat.bing.com", "c.amazon-adsystem.com", "static.cloudflareinsights.com",
        "googletagservices.com", "partner.googleadservices.com", "adnxs.com",
        "ads.yahoo.com", "analytics.yahoo.com"
    };
    for (const char* t : kTrackers) {
        size_t n = std::string(t).size();
        if (host.size() >= n && host.compare(host.size() - n, n, t) == 0 &&
            (host.size() == n || host[host.size() - n - 1] == '.'))
            return true;
    }
    return false;
}

std::string permissionKindName(COREWEBVIEW2_PERMISSION_KIND kind) {
    switch (kind) {
        case COREWEBVIEW2_PERMISSION_KIND_MICROPHONE: return "microphone";
        case COREWEBVIEW2_PERMISSION_KIND_CAMERA: return "camera";
        case COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION: return "geolocation";
        case COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS: return "notifications";
        case COREWEBVIEW2_PERMISSION_KIND_CLIPBOARD_READ: return "clipboard-read";
        case COREWEBVIEW2_PERMISSION_KIND_LOCAL_FONTS: return "local-fonts";
        default: return "other-sensors";
    }
}

// WebView2 reports NavigateToString's NavigationStarting URI as the UTF-8
// HTML encoded in a data URL. Match the complete payload, not just a prefix.
std::wstring internalDataUri(const std::string& html) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string encoded;
    encoded.reserve(((html.size() + 2) / 3) * 4);
    for (size_t i = 0; i < html.size(); i += 3) {
        unsigned a = static_cast<unsigned char>(html[i]);
        unsigned b = i + 1 < html.size() ? static_cast<unsigned char>(html[i + 1]) : 0;
        unsigned c = i + 2 < html.size() ? static_cast<unsigned char>(html[i + 2]) : 0;
        encoded.push_back(alphabet[a >> 2]);
        encoded.push_back(alphabet[((a & 3) << 4) | (b >> 4)]);
        encoded.push_back(i + 1 < html.size() ? alphabet[((b & 15) << 2) | (c >> 6)] : '=');
        encoded.push_back(i + 2 < html.size() ? alphabet[c & 63] : '=');
    }
    return L"data:text/html;charset=utf-8;base64," + std::wstring(encoded.begin(), encoded.end());
}

void copyText(HWND hwnd, const std::wstring& text) {
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        std::memcpy(GlobalLock(h), text.c_str(), bytes);
        GlobalUnlock(h);
        SetClipboardData(CF_UNICODETEXT, h);
    }
    CloseClipboard();
}

} // namespace

BrowserWindow::BrowserWindow(HINSTANCE hInst, Profile& profile, Settings& settings)
    : hInst_(hInst), profile_(profile), settings_(settings),
      history_(profile.historyPath()), bookmarks_(profile.bookmarksPath()),
      downloadStore_(profile.downloadsPath()), events_(profile.eventsPath()) {}

BrowserWindow::~BrowserWindow() {
    lifetime_.reset();
    if (fontUi_) DeleteObject(fontUi_);
    if (fontMono_) DeleteObject(fontMono_);
}

bool BrowserWindow::create() {
    WNDCLASSW wc{};
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst_;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(hInst_, MAKEINTRESOURCEW(kIconId));
    if (!RegisterClassW(&wc)) return false;

    hwnd_ = CreateWindowExW(0, kWindowClass, L"AEGIS Browser",
                            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            settings_.winX, settings_.winY, settings_.winW, settings_.winH,
                            nullptr, nullptr, hInst_, this);
    if (!hwnd_) return false;

    // Keep the resizable system window style while extending our tab row into
    // the caption area. Caption controls are supplied by the client chrome.
    BOOL darkTitle = TRUE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkTitle, sizeof darkTitle);

    dpi_ = GetDpiForWindow(hwnd_);
    fontUi_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    fontMono_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, FIXED_PITCH | FF_DONTCARE, L"Consolas");
    appIcon_ = LoadIcon(hInst_, MAKEINTRESOURCEW(kIconId));

    history_.load();
    bookmarks_.load();
    downloadStore_.load();

    tabStrip_.create(hwnd_, this, hInst_);
    addrBar_.create(hwnd_, this, hInst_);
    btnBack_.create(hwnd_, hInst_, IDC_BACK, ui::Icon::Back, L"Back (Alt+Left)");
    btnFwd_.create(hwnd_, hInst_, IDC_FWD, ui::Icon::Forward, L"Forward (Alt+Right)");
    btnReload_.create(hwnd_, hInst_, IDC_RELOAD, ui::Icon::Reload, L"Reload (Ctrl+R)");
    btnHome_.create(hwnd_, hInst_, IDC_HOME, ui::Icon::Home, L"Home");
    btnPanel_.create(hwnd_, hInst_, IDC_PANEL, ui::Icon::Shield, L"Security & tools panel");
    btnDownloads_.create(hwnd_, hInst_, IDC_DOWNLOADS, ui::Icon::Download, L"Downloads (Ctrl+J)");
    btnAccount_.create(hwnd_, hInst_, IDC_ACCOUNT, ui::Icon::Account, L"Open Google account (website sign-in)");
    btnNewTab_.create(hwnd_, hInst_, IDC_NEWTAB, ui::Icon::Plus, L"New tab (Ctrl+T)");
    btnMenu_.create(hwnd_, hInst_, IDC_MENU, ui::Icon::Menu, L"Menu");
    btnMinimize_.create(hwnd_, hInst_, IDC_MINIMIZE, ui::Icon::Minimize, L"Minimize");
    btnMaximize_.create(hwnd_, hInst_, IDC_MAXIMIZE, ui::Icon::Maximize, L"Maximize or restore");
    btnCloseWindow_.create(hwnd_, hInst_, IDC_CLOSEWINDOW, ui::Icon::Close, L"Close window");
    btnCloseWindow_.setDestructive(true);

    zoomLabel_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTER, 0, 0,
                                 48, 20, hwnd_, nullptr, hInst_, nullptr);
    SendMessageW(zoomLabel_, WM_SETFONT, reinterpret_cast<WPARAM>(fontUi_), TRUE);

    findBar_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 100, 36,
                               hwnd_, nullptr, hInst_, nullptr);
    findEdit_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, findBar_,
                                nullptr, hInst_, nullptr);
    SendMessageW(findEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(fontUi_), TRUE);
    SetWindowSubclass(findEdit_, FindEditSubclass, 0, reinterpret_cast<DWORD_PTR>(this));
    findPrev_.create(hwnd_, hInst_, IDC_FINDPREV, ui::Icon::Back, L"Previous match");
    findNext_.create(hwnd_, hInst_, IDC_FINDNEXT, ui::Icon::Forward, L"Next match");
    findClose_.create(hwnd_, hInst_, IDC_FINDCLOSE, ui::Icon::Close, L"Close find bar");
    findPrev_.setVisible(false);
    findNext_.setVisible(false);
    findClose_.setVisible(false);

    panel_ = new SidePanel();
    panel_->create(hwnd_, this, hInst_);
    panel_->hide();

    downloads_ = std::make_unique<DownloadManager>(this);

    layout();
    if (settings_.winMaximized) ShowWindow(hwnd_, SW_MAXIMIZE);
    initWebView2();
    return true;
}

void BrowserWindow::run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) &&
            (msg.hwnd == hwnd_ || IsChild(hwnd_, msg.hwnd))) {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (handleShortcut(msg.wParam, ctrl, shift, alt)) continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void BrowserWindow::shutdown() {
    privateEnv_.Reset();
    env_.Reset();
    if (!privateDataDir_.empty() && !win::deleteTreeUtf8(win::toUtf8(privateDataDir_)))
        MessageBoxW(nullptr, (std::wstring(L"Could not remove the private profile. Delete this folder manually:\n\n")
                    + privateDataDir_).c_str(), L"AEGIS", MB_ICONWARNING);
}

// ------------------------------------------------------------- WebView2 ---

void BrowserWindow::initWebView2() {
    if (settings_.clearCacheOnStart) {
        std::string base = profile_.webViewDataDir();
        win::deleteTreeUtf8(base + "\\Default\\Cache");
        win::deleteTreeUtf8(base + "\\Default\\Code Cache");
        win::deleteTreeUtf8(base + "\\Default\\GPUCache");
    }
    auto opts = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    if (!opts) {
        MessageBoxW(hwnd_, L"Failed to initialize WebView2.", L"AEGIS Browser", MB_ICONERROR);
        return;
    }
    opts->put_AdditionalBrowserArguments(settings_.browserArguments().c_str());
    std::wstring dataDir = win::toWide(profile_.webViewDataDir());
    std::weak_ptr<int> guard = lifetime_;
    CreateCoreWebView2EnvironmentWithOptions(
        nullptr, dataDir.c_str(), opts.Get(),
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, guard](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
                if (guard.expired()) return S_OK;
                if (FAILED(hr) || !env) {
                    MessageBoxW(hwnd_,
                                L"The WebView2 runtime is not available.\n\n"
                                L"AEGIS Browser uses the Microsoft Edge WebView2 runtime, which "
                                L"is included with Windows 10 (version 1803+) and Windows 11. "
                                L"If it is missing, install the WebView2 Evergreen Runtime "
                                L"from Microsoft.",
                                L"AEGIS Browser", MB_ICONERROR);
                    return S_OK;
                }
                env_ = env;
                envReady_ = true;
                if (settings_.restoreSession) restoreSession();
                if (tabs_.empty()) newTab(win::toWide(settings_.homepage));
                updateChrome();
                return S_OK;
            }).Get());
}

void BrowserWindow::ensurePrivateEnv(std::function<void()> then) {
    if (privateEnvReady_) { then(); return; }
    privateEnvPending_.push_back(std::move(then));
    if (privateEnvStarting_) return;
    privateEnvStarting_ = true;
    privateDataDir_ = win::toWide(profile_.privateDataDir());
    if (privateDataDir_.empty() || !CreateDirectoryW(privateDataDir_.c_str(), nullptr)) {
        privateEnvStarting_ = false;
        privateEnvPending_.clear();
        MessageBoxW(hwnd_, L"Unable to create an isolated temporary profile.", L"AEGIS", MB_ICONERROR);
        return;
    }
    auto opts = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    if (!opts) {
        privateEnvStarting_ = false;
        privateEnvPending_.clear();
        return;
    }
    opts->put_AdditionalBrowserArguments(settings_.browserArguments().c_str());
    std::weak_ptr<int> guard = lifetime_;
    HRESULT start = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, privateDataDir_.c_str(), opts.Get(),
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, guard](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
                if (guard.expired()) return S_OK;
                privateEnvStarting_ = false;
                if (FAILED(hr) || !env) {
                    privateEnvPending_.clear();
                    MessageBoxW(hwnd_, L"Failed to create a private browsing environment.",
                                L"AEGIS Browser", MB_ICONERROR);
                    return S_OK;
                }
                privateEnv_ = env;
                privateEnvReady_ = true;
                auto pending = std::move(privateEnvPending_);
                privateEnvPending_.clear();
                for (auto& callback : pending) callback();
                return S_OK;
            }).Get());
    if (FAILED(start)) {
        privateEnvStarting_ = false;
        privateEnvPending_.clear();
        MessageBoxW(hwnd_, L"Failed to start a private browsing environment.", L"AEGIS", MB_ICONERROR);
    }
}

void BrowserWindow::createTabController(Tab* tab, const std::wstring& initialUrl) {
    auto env = tab->isPrivate() ? privateEnv_ : env_;
    if (!env) return;
    std::weak_ptr<int> guard = lifetime_;
    const int tabId = tab->id();
    env->CreateCoreWebView2Controller(
        hwnd_,
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this, guard, tabId, initialUrl](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
                if (guard.expired()) { if (c) c->Close(); return S_OK; }
                Tab* tab = nullptr;
                for (auto& t : tabs_) if (t->id() == tabId) { tab = t.get(); break; }
                if (!tab) { if (c) c->Close(); return S_OK; }
                if (FAILED(hr) || !c) return S_OK;
                Microsoft::WRL::ComPtr<ICoreWebView2> web;
                if (FAILED(c->get_CoreWebView2(&web))) return S_OK;
                tab->controller = c;
                tab->web = web;
                applyWebSettings(tab);
                wireTabEvents(tab);
                updateTabBounds();
                if (!initialUrl.empty()) {
                    if (isInternalPage(initialUrl))
                        showInternalPage(tab, initialUrl);
                    else
                        tab->web->Navigate(initialUrl.c_str());
                }
                return S_OK;
            }).Get());
}

void BrowserWindow::applyWebSettings(Tab* tab) {
    Microsoft::WRL::ComPtr<ICoreWebView2Settings> s;
    if (!tab->web || FAILED(tab->web->get_Settings(&s)) || !s) return;
    s->put_AreDefaultContextMenusEnabled(TRUE);
    s->put_AreDevToolsEnabled(settings_.devToolsEnabled ? TRUE : FALSE);
    s->put_IsStatusBarEnabled(TRUE);
    Microsoft::WRL::ComPtr<ICoreWebView2Settings3> s3;
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(TRUE);
    s->put_IsBuiltInErrorPageEnabled(FALSE);        // AEGIS shows its own error pages
    s->put_IsZoomControlEnabled(FALSE);             // zoom handled by the shell
    s->put_AreDefaultScriptDialogsEnabled(TRUE);
}

void BrowserWindow::wireTabEvents(Tab* tab) {
    auto* web = tab->web.Get();
    std::weak_ptr<int> guard = lifetime_;
    const int tabId = tab->id();
    web->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    web->add_NavigationStarting(
        Microsoft::WRL::Callback<ICoreWebView2NavigationStartingEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onNavStarting(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokNavStart);
    web->add_NavigationCompleted(
        Microsoft::WRL::Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onNavCompleted(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokNavDone);
    web->add_SourceChanged(
        Microsoft::WRL::Callback<ICoreWebView2SourceChangedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onSourceChanged(tab);
                return S_OK;
            }).Get(),
        &tab->tokSource);
    web->add_DocumentTitleChanged(
        Microsoft::WRL::Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, IUnknown*) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onTitleChanged(tab);
                return S_OK;
            }).Get(),
        &tab->tokTitle);
    Microsoft::WRL::ComPtr<ICoreWebView2_15> web15;
    if (SUCCEEDED(tab->web.As(&web15))) web15->add_FaviconChanged(
        Microsoft::WRL::Callback<ICoreWebView2FaviconChangedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, IUnknown*) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onFaviconChanged(tab);
                return S_OK;
            }).Get(),
        &tab->tokFavicon);
    Microsoft::WRL::ComPtr<ICoreWebView2_4> web4;
    if (SUCCEEDED(tab->web.As(&web4))) web4->add_DownloadStarting(
        Microsoft::WRL::Callback<ICoreWebView2DownloadStartingEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onDownloadStarting(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokDownload);
    web->add_PermissionRequested(
        Microsoft::WRL::Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onPermissionRequested(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokPermission);
    Microsoft::WRL::ComPtr<ICoreWebView2_14> web14;
    if (SUCCEEDED(tab->web.As(&web14))) web14->add_ServerCertificateErrorDetected(
        Microsoft::WRL::Callback<ICoreWebView2ServerCertificateErrorDetectedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2ServerCertificateErrorDetectedEventArgs* args)
                -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onCertError(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokCert);
    web->add_WebResourceRequested(
        Microsoft::WRL::Callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onWebResourceRequested(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokResource);
    web->add_NewWindowRequested(
        Microsoft::WRL::Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onNewWindowRequested(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokNewWindow);
    web->add_WebMessageReceived(
        Microsoft::WRL::Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onWebMessage(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokMessage);
    web->add_ProcessFailed(
        Microsoft::WRL::Callback<ICoreWebView2ProcessFailedEventHandler>(
            [this, guard, tabId](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                if (guard.expired()) return S_OK;
                Tab* tab = nullptr;
                for (auto& current : tabs_) if (current->id() == tabId) { tab = current.get(); break; }
                if (!tab) return S_OK;
                onProcessFailed(tab, args);
                return S_OK;
            }).Get(),
        &tab->tokProcessFailed);
}

void BrowserWindow::unwireTabEvents(Tab* tab) {
    if (!tab->web) return;
    auto* web = tab->web.Get();
    web->remove_NavigationStarting(tab->tokNavStart);
    web->remove_NavigationCompleted(tab->tokNavDone);
    web->remove_SourceChanged(tab->tokSource);
    web->remove_DocumentTitleChanged(tab->tokTitle);
    Microsoft::WRL::ComPtr<ICoreWebView2_15> web15;
    if (SUCCEEDED(tab->web.As(&web15))) web15->remove_FaviconChanged(tab->tokFavicon);
    Microsoft::WRL::ComPtr<ICoreWebView2_4> web4;
    if (SUCCEEDED(tab->web.As(&web4))) web4->remove_DownloadStarting(tab->tokDownload);
    web->remove_PermissionRequested(tab->tokPermission);
    Microsoft::WRL::ComPtr<ICoreWebView2_14> web14;
    if (SUCCEEDED(tab->web.As(&web14))) web14->remove_ServerCertificateErrorDetected(tab->tokCert);
    web->remove_WebResourceRequested(tab->tokResource);
    web->remove_NewWindowRequested(tab->tokNewWindow);
    web->remove_WebMessageReceived(tab->tokMessage);
    web->remove_ProcessFailed(tab->tokProcessFailed);
}

void BrowserWindow::updateTabBounds() {
    for (auto& t : tabs_) {
        if (t->nativePage && t->nativePage->hwnd()) {
            if (t.get() == active_) {
                t->nativePage->setBounds(contentRect_);
                ShowWindow(t->nativePage->hwnd(), SW_SHOW);
            } else ShowWindow(t->nativePage->hwnd(), SW_HIDE);
        }
        if (!t->controller) continue;
        if (t.get() == active_) {
            t->controller->put_Bounds(contentRect_);
            t->controller->put_IsVisible(TRUE);
        } else {
            RECT zero{};
            t->controller->put_Bounds(zero);
            t->controller->put_IsVisible(FALSE);
        }
    }
}

std::vector<Tab*> BrowserWindow::snapshot() const {
    std::vector<Tab*> out;
    for (auto& t : tabs_) out.push_back(t.get());
    return out;
}

// ----------------------------------------------------------------- Tabs ---

Tab* BrowserWindow::newTab(const std::wstring& url, bool priv, bool activate) {
    if (priv && !privateEnvReady_) {
        ensurePrivateEnv([this, url, activate]() { newTab(url, true, activate); });
        return nullptr;
    }
    auto tab = std::make_unique<Tab>(nextTabId_++, priv);
    Tab* raw = tab.get();
    tabs_.push_back(std::move(tab));
    if (internalPageName(url) == "network") {
        auto page = std::make_unique<NetworkPanel>();
        page->create(hwnd_, this, hInst_);
        raw->nativePage = std::move(page);
        raw->setUrl(url);
        raw->setTitle(L"Network tools");
        if (!activate && raw->nativePage->hwnd()) ShowWindow(raw->nativePage->hwnd(), SW_HIDE);
    }
    if (activate) activateTab(raw);
    if (!raw->nativePage) createTabController(raw, url);
    tabStrip_.refresh(snapshot(), active_);
    scheduleSessionSave();
    layout();
    return raw;
}

void BrowserWindow::closeTab(Tab* tab) {
    int idx = tabIndex(tab);
    if (idx < 0) return;
    if (!tab->isPrivate() && !tab->url().empty() && !isInternalPage(tab->url())) {
        closedStack_.push_back(
            SessionTab{win::toUtf8(tab->url()), win::toUtf8(tab->title())});
        if (closedStack_.size() > 25) closedStack_.erase(closedStack_.begin());
    }
    bool wasActive = (tab == active_);
    bool wasPrivate = tab->isPrivate();
    unwireTabEvents(tab);
    if (tab->controller) tab->controller->Close();
    tabs_.erase(tabs_.begin() + idx);
    if (wasActive) {
        active_ = nullptr;
        if (!tabs_.empty()) {
            size_t next = std::min<size_t>(static_cast<size_t>(idx), tabs_.size() - 1);
            activateTab(tabs_[next].get());
        } else {
            newTab(L"aegis://newtab", wasPrivate);
        }
    }
    tabStrip_.refresh(snapshot(), active_);
    updateChrome();
    scheduleSessionSave();
    layout();
}

void BrowserWindow::activateTab(Tab* tab) {
    if (!tab) return;
    active_ = tab;
    updateTabBounds();
    updateChrome();
}

void BrowserWindow::moveTab(Tab* tab, int newIndex) {
    int old = tabIndex(tab);
    if (old < 0) return;
    newIndex = std::clamp(newIndex, 0, static_cast<int>(tabs_.size()) - 1);
    if (old == newIndex) return;
    auto held = std::move(tabs_[old]);
    tabs_.erase(tabs_.begin() + old);
    tabs_.insert(tabs_.begin() + newIndex, std::move(held));
    tabStrip_.refresh(snapshot(), active_);
    scheduleSessionSave();
}

void BrowserWindow::reopenClosedTab() {
    if (closedStack_.empty()) return;
    SessionTab t = closedStack_.back();
    closedStack_.pop_back();
    newTab(win::toWide(t.url));
}

int BrowserWindow::tabIndex(Tab* t) const {
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i)
        if (tabs_[i].get() == t) return i;
    return -1;
}

// ----------------------------------------------------------- Navigation ---

void BrowserWindow::navigateActive(const std::wstring& url) {
    Tab* t = active_;
    if (!t) return;
    if (internalPageName(url) == "network") {
        newTab(url, t->isPrivate());
        return;
    }
    if (t->nativePage) {
        if (t->nativePage->hwnd() && IsWindow(t->nativePage->hwnd())) DestroyWindow(t->nativePage->hwnd());
        t->nativePage.reset();
        createTabController(t, url);
        updateTabBounds();
        return;
    }
    if (!t->web) return;
    if (isInternalPage(url)) {
        showInternalPage(t, url);
        return;
    }
    t->internalDocumentAuthorized = false;
    t->pendingInternalDataUri.clear();
    t->internalNavigationPending = false;
    t->web->Navigate(url.c_str());
}

void BrowserWindow::goBack() {
    if (active_ && active_->web) active_->web->GoBack();
}
void BrowserWindow::goForward() {
    if (active_ && active_->web) active_->web->GoForward();
}
void BrowserWindow::reload() {
    if (!active_ || !active_->web) return;
    if (isInternalPage(active_->url())) showInternalPage(active_, active_->url());
    else active_->web->Reload();
}
void BrowserWindow::stop() {
    if (active_ && active_->web) active_->web->Stop();
}
void BrowserWindow::goHome() {
    navigateActive(win::toWide(settings_.homepage));
}

void BrowserWindow::onAddressEnter() {
    std::wstring url =
        resolveNavigation(addrBar_.text(), settings_.searchTemplate(), settings_.httpsFirst);
    navigateActive(url);
}

void BrowserWindow::onNavStarting(Tab* tab, ICoreWebView2NavigationStartingEventArgs* args) {
    LPWSTR uriRaw = nullptr;
    if (FAILED(args->get_Uri(&uriRaw)) || !uriRaw) return;
    std::wstring uri(uriRaw);
    CoTaskMemFree(uriRaw);

    tab->internalDocumentAuthorized = false;
    if (!tab->pendingInternalDataUri.empty() && uri == tab->pendingInternalDataUri) {
        tab->pendingInternalDataUri.clear();
        UINT64 id = 0;
        if (SUCCEEDED(args->get_NavigationId(&id))) {
            tab->internalNavigationId = id;
            tab->internalNavigationPending = true;
        }
        return;
    }
    tab->pendingInternalDataUri.clear();
    tab->internalNavigationPending = false;
    if (isInternalPage(uri)) {
        args->put_Cancel(TRUE);
        showInternalPage(tab, uri);
        return;
    }
    tab->setUrl(uri); // revoke internal-page privilege before external navigation
    std::string scheme = schemeOf(win::toUtf8(uri));
    if (scheme != "http" && scheme != "https" && scheme != "file" && scheme != "about" &&
        scheme != "data" && scheme != "blob") {
        // External protocol handler (mailto:, tel:, magnet:, ...).
        args->put_Cancel(TRUE);
        if (settings_.confirmExternalApps) {
            std::wstring text = L"Open this link with another application?\n\n" + uri;
            if (!confirmDialog(L"External application", text)) return;
        }
        ShellExecuteW(hwnd_, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (!tab->isPrivate()) events_.log("INFO", "External protocol launched: " + win::toUtf8(uri));
        return;
    }
    // HTTPS-first upgrade (except localhost / private IPs).
    if (settings_.httpsFirst && scheme == "http") {
        std::string host = hostOf(win::toUtf8(uri));
        if (!host.empty() && host != "localhost" && !isPrivateIp(host)) {
            args->put_Cancel(TRUE);
            std::wstring httpsUri = uri;
            httpsUri.replace(0, 4, L"https");
            if (!tab->isPrivate()) events_.log("INFO", "HTTPS-first upgrade: " + win::toUtf8(uri));
            if (tab->web) tab->web->Navigate(httpsUri.c_str());
            return;
        }
    }
    tab->setState(Tab::State::Loading);
    navStart_ = std::chrono::steady_clock::now();
    if (tab == active_) {
        addrBar_.setLoading(true);
        SetTimer(hwnd_, TIMER_PROGRESS, 100, nullptr);
        btnReload_.setIcon(ui::Icon::Stop);
    }
}

void BrowserWindow::onNavCompleted(Tab* tab,
                                   ICoreWebView2NavigationCompletedEventArgs* args) {
    BOOL success = FALSE;
    args->get_IsSuccess(&success);
    UINT64 completedId = 0;
    if (tab->internalNavigationPending && SUCCEEDED(args->get_NavigationId(&completedId)) &&
        completedId == tab->internalNavigationId) {
        tab->internalNavigationPending = false;
        tab->internalDocumentAuthorized = success && isInternalPage(tab->url());
    }
    COREWEBVIEW2_WEB_ERROR_STATUS err = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    args->get_WebErrorStatus(&err);
    LPWSTR uriRaw = nullptr;
    if (tab->web) tab->web->get_Source(&uriRaw);
    std::wstring uri = uriRaw ? uriRaw : L"";
    if (uriRaw) CoTaskMemFree(uriRaw);

    tab->setLoadMs(std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - navStart_)
                       .count());

    if (uri == L"about:blank") {
        // Our own NavigateToString content (internal/error page) finished.
        if (tab == active_) {
            addrBar_.setLoading(false);
            KillTimer(hwnd_, TIMER_PROGRESS);
            updateChrome();
        }
        return;
    }

    if (success) {
        tab->setState(Tab::State::Idle);
        tab->setErrorCode(0);
        if (!tab->isPrivate()) {
            std::string u = win::toUtf8(uri);
            if (u.rfind("http", 0) == 0 || u.rfind("file", 0) == 0) {
                history_.add(u, win::toUtf8(tab->title()));
                history_.save();
            }
        }
    } else {
        tab->setState(Tab::State::Error);
        tab->setErrorCode(static_cast<int>(err));
        showErrorPage(tab, static_cast<int>(err), uri);
        if (!tab->isPrivate()) events_.log("WARN", "Navigation failed (" + std::to_string(static_cast<int>(err)) +
                                "): " + win::toUtf8(uri));
    }
    if (tab == active_) {
        addrBar_.setLoading(false);
        KillTimer(hwnd_, TIMER_PROGRESS);
        updateChrome();
    }
    scheduleSessionSave();
}

void BrowserWindow::onSourceChanged(Tab* tab) {
    LPWSTR src = nullptr;
    if (!tab->web || FAILED(tab->web->get_Source(&src)) || !src) return;
    std::wstring source(src);
    CoTaskMemFree(src);
    if (source == L"about:blank") return; // internal content; URL managed by the shell
    tab->setUrl(source);
    if (tab == active_) {
        addrBar_.setText(source);
        updateSecurityIndicator(tab);
        addrBar_.setBookmarked(bookmarks_.contains(win::toUtf8(source)));
        updateChrome();
    }
    tabStrip_.refresh(snapshot(), active_);
}

void BrowserWindow::onTitleChanged(Tab* tab) {
    LPWSTR t = nullptr;
    if (!tab->web || FAILED(tab->web->get_DocumentTitle(&t)) || !t) return;
    tab->setTitle(t);
    CoTaskMemFree(t);
    if (tab == active_) {
        RECT tr{0, 0, 0, S(kTitleH)};
        GetClientRect(hwnd_, &tr);
        tr.bottom = S(kTitleH);
        InvalidateRect(hwnd_, &tr, FALSE);
    }
    tabStrip_.refresh(snapshot(), active_);
}

void BrowserWindow::onFaviconChanged(Tab* tab) {
    Microsoft::WRL::ComPtr<ICoreWebView2_15> web15;
    if (!tab->web || FAILED(tab->web.As(&web15))) return;
    const int tabId = tab->id();
    std::weak_ptr<int> guard = lifetime_;
    web15->GetFavicon(COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG,
        Microsoft::WRL::Callback<ICoreWebView2GetFaviconCompletedHandler>(
            [this, guard, tabId](HRESULT hr, IStream* stream) -> HRESULT {
                if (guard.expired() || FAILED(hr) || !stream) return S_OK;
                Tab* target = nullptr;
                for (auto& t : tabs_) if (t->id() == tabId) { target = t.get(); break; }
                if (!target) return S_OK;
                STATSTG stat{};
                if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) ||
                    stat.cbSize.QuadPart == 0 || stat.cbSize.QuadPart > 1024 * 1024) return S_OK;
                std::vector<uint8_t> bytes(static_cast<size_t>(stat.cbSize.QuadPart));
                ULONG read = 0;
                if (FAILED(stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read))) return S_OK;
                bytes.resize(read);
                if (HICON icon = decodePngIcon(bytes)) {
                    target->setFavicon(icon);
                    tabStrip_.refresh(snapshot(), active_);
                }
                return S_OK;
            }).Get());
}

void BrowserWindow::onDownloadStarting(Tab* tab,
                                       ICoreWebView2DownloadStartingEventArgs* args) {
    downloads_->onDownloadStarting(tab, args);
}

void BrowserWindow::onPermissionRequested(Tab* tab,
                                          ICoreWebView2PermissionRequestedEventArgs* args) {
    const bool privateTab = tab->isPrivate();
    COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_OTHER_SENSORS;
    args->get_PermissionKind(&kind);
    LPWSTR uriRaw = nullptr;
    args->get_Uri(&uriRaw);
    std::wstring uri = uriRaw ? uriRaw : L"";
    if (uriRaw) CoTaskMemFree(uriRaw);
    std::string origin = win::toUtf8(uri);
    ParsedUrl u;
    if (parseUrl(origin, u)) origin = u.scheme + "://" + u.host;
    std::string kindName = permissionKindName(kind);
    std::string key = origin + "|" + kindName;

    COREWEBVIEW2_PERMISSION_STATE state = COREWEBVIEW2_PERMISSION_STATE_DEFAULT;
    auto it = settings_.sitePermissions.find(key);
    if (!privateTab && it != settings_.sitePermissions.end()) {
        state = (it->second == 1) ? COREWEBVIEW2_PERMISSION_STATE_ALLOW
                                  : COREWEBVIEW2_PERMISSION_STATE_DENY;
    } else {
        int choice = permissionDialog(win::toWide(origin), win::toWide(kindName));
        state = (choice == 0 || choice == 1) ? COREWEBVIEW2_PERMISSION_STATE_ALLOW
                                             : COREWEBVIEW2_PERMISSION_STATE_DENY;
        if (!privateTab && (choice == 1 || choice == 3)) {
            settings_.sitePermissions[key] = (choice == 1) ? 1 : 2;
            saveSettings();
        }
        if (!privateTab) events_.log("INFO", "Permission " + kindName + " for " + origin + ": " +
                                (state == COREWEBVIEW2_PERMISSION_STATE_ALLOW ? "allowed"
                                                                               : "denied"));
    }
    args->put_State(state);
}

void BrowserWindow::onCertError(Tab* tab, ICoreWebView2ServerCertificateErrorDetectedEventArgs* args) {
    COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    args->get_ErrorStatus(&status);
    std::string host = hostOf(win::toUtf8(tab->url()));
    if (!tab->isPrivate()) events_.log("WARN", "Certificate error (" + std::to_string(static_cast<int>(status)) +
                            ") for " + host);
    int choice = certErrorDialog(win::toWide(host), static_cast<int>(status));
    args->put_Action(choice == IDYES ? COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_ALWAYS_ALLOW
                                     : COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_CANCEL);
}

void BrowserWindow::onWebResourceRequested(Tab* tab,
                                           ICoreWebView2WebResourceRequestedEventArgs* args) {
    Microsoft::WRL::ComPtr<ICoreWebView2WebResourceRequest> req;
    if (FAILED(args->get_Request(&req)) || !req) return;
    LPWSTR uriRaw = nullptr;
    if (FAILED(req->get_Uri(&uriRaw)) || !uriRaw) return;
    std::wstring reqUri(uriRaw);
    CoTaskMemFree(uriRaw);
    std::string reqHost = hostOf(win::toUtf8(reqUri));
    std::string pageHost = hostOf(win::toUtf8(tab->url()));
    std::string reqScheme = schemeOf(win::toUtf8(reqUri));
    bool crossOrigin = !reqHost.empty() && !pageHost.empty() && reqHost != pageHost;

    // Mixed content detection: HTTPS page loading an HTTP subresource.
    if (schemeOf(win::toUtf8(tab->url())) == "https" && reqScheme == "http" &&
        !tab->mixedContentSeen()) {
        tab->setMixedContent();
        if (!tab->isPrivate()) events_.log("WARN", "Mixed content on " + pageHost + ": " + win::toUtf8(reqUri));
        if (tab == active_) updateSecurityIndicator(tab);
    }

    // Tracking protection: block known third-party trackers.
    if (settings_.trackingProtection && crossOrigin && isTrackerHost(reqHost)) {
        auto env = tab->isPrivate() ? privateEnv_ : env_;
        Microsoft::WRL::ComPtr<ICoreWebView2WebResourceResponse> response;
        if (!env || FAILED(env->CreateWebResourceResponse(nullptr, 403, L"Blocked", L"", &response)) || !response) return;
        if (FAILED(args->put_Response(response.Get()))) return;
        tab->incBlocked();
        return;
    }

    // Referrer policy.
    if (settings_.referrerPolicy > 0 && crossOrigin) {
        Microsoft::WRL::ComPtr<ICoreWebView2HttpRequestHeaders> headers;
        if (SUCCEEDED(req->get_Headers(&headers)) && headers) {
            if (settings_.referrerPolicy == 2) {
                headers->RemoveHeader(L"Referer");
            } else {
                LPWSTR ref = nullptr;
                if (SUCCEEDED(headers->GetHeader(L"Referer", &ref)) && ref) {
                    std::string origin =
                        schemeOf(win::toUtf8(tab->url())) + "://" + pageHost;
                    headers->SetHeader(L"Referer", win::toWide(origin).c_str());
                    CoTaskMemFree(ref);
                }
            }
        }
    }
}

void BrowserWindow::onNewWindowRequested(Tab* tab,
                                         ICoreWebView2NewWindowRequestedEventArgs* args) {
    LPWSTR uriRaw = nullptr;
    if (FAILED(args->get_Uri(&uriRaw)) || !uriRaw) return;
    std::wstring uri(uriRaw);
    CoTaskMemFree(uriRaw);
    args->put_Handled(TRUE);
    newTab(uri, tab->isPrivate());
}

void BrowserWindow::onWebMessage(Tab* tab, ICoreWebView2WebMessageReceivedEventArgs* args) {
    // Internal pages use NavigateToString and are represented as about:blank.
    // Require both a shell-tracked internal page and the source reported by WebView2.
    if (!tab || !tab->internalDocumentAuthorized || !isInternalPage(tab->url())) return;
    LPWSTR source = nullptr;
    if (FAILED(args->get_Source(&source)) || !source) return;
    std::wstring origin(source);
    CoTaskMemFree(source);
    if (origin != L"about:blank") return;
    LPWSTR jsonRaw = nullptr;
    if (FAILED(args->TryGetWebMessageAsString(&jsonRaw)) || !jsonRaw) return;
    std::string json = win::toUtf8(jsonRaw);
    CoTaskMemFree(jsonRaw);
    handleInternalMessage(tab, json);
}

void BrowserWindow::onProcessFailed(Tab* tab, ICoreWebView2ProcessFailedEventArgs* args) {
    COREWEBVIEW2_PROCESS_FAILED_KIND kind =
        COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
    args->get_ProcessFailedKind(&kind);
    events_.log("ERROR",
                "WebView2 process failed: kind=" + std::to_string(static_cast<int>(kind)));
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED)
        showErrorPage(tab, -1, tab->url());
    else if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED ||
             kind == COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED)
        showErrorPage(tab, -2, tab->url());
}

// ---------------------------------------------------------- Internal pages ---

void BrowserWindow::showInternalPage(Tab* tab, const std::wstring& url) {
    std::string name = internalPageName(url);
    std::string html;
    std::wstring title = L"New Tab";
    if (name == "security") {
        html = pages::securityDashboard(settings_);
        title = L"Security Dashboard";
    } else if (name == "tools") {
        html = pages::toolsPage();
        title = L"Local Tools";
    } else if (name == "downloads") {
        html = pages::downloadsPage();
        title = L"Downloads";
    } else if (name == "settings") {
        html = pages::settingsPage(settings_);
        title = L"Settings";
    } else if (name == "help") {
        html = pages::helpPage();
        title = L"Help";
    } else {
        html = pages::newTabPage(settings_, bookmarks_, tab->isPrivate());
    }
    tab->internalDocumentAuthorized = false;
    tab->internalNavigationPending = false;
    tab->pendingInternalDataUri = internalDataUri(html);
    tab->setUrl(url);
    tab->setTitle(title);
    tab->setState(Tab::State::Idle);
    if (tab->web && FAILED(tab->web->NavigateToString(win::toWide(html).c_str())))
        tab->pendingInternalDataUri.clear();
    if (tab == active_) updateChrome();
}

void BrowserWindow::showErrorPage(Tab* tab, int webError, const std::wstring& url) {
    std::string html = pages::errorPage(url, webError, pages::errorDescription(webError));
    tab->internalDocumentAuthorized = false;
    tab->internalNavigationPending = false;
    tab->pendingInternalDataUri = internalDataUri(html);
    tab->setUrl(url);
    tab->setTitle(L"Error");
    tab->setState(Tab::State::Error);
    if (tab->web && FAILED(tab->web->NavigateToString(win::toWide(html).c_str())))
        tab->pendingInternalDataUri.clear();
    if (tab == active_) updateChrome();
}

void BrowserWindow::handleInternalMessage(Tab* tab, const std::string& json) {
    Json j;
    if (!Json::parse(json, j)) return;
    std::string action = j.find("action") ? j.find("action")->asString() : "";
    if (tab != active_ && action != "downloadsRefresh") return;
    if (action == "homeAppearance" && internalPageName(tab->url()) == "newtab") {
        const std::string mode = j.find("mode") ? j.find("mode")->asString() : "";
        const std::string color = j.find("color") ? j.find("color")->asString() : "";
        if (mode != "aurora" && mode != "slate" && mode != "offensive" &&
            mode != "defensive" && mode != "solid" && mode != "image") return;
        if (color.size() != 7 || color[0] != '#') return;
        for (size_t i = 1; i < color.size(); ++i)
            if (!std::isxdigit(static_cast<unsigned char>(color[i]))) return;
        std::string image = settings_.homeImage;
        if (const Json* value = j.find("image")) {
            image = value->asString();
            size_t comma = image.find(',');
            if (comma == std::string::npos || image.size() > 550000 || comma + 1 == image.size()) return;
            std::string prefix = image.substr(0, comma + 1);
            if (prefix != "data:image/png;base64," && prefix != "data:image/jpeg;base64," &&
                prefix != "data:image/webp;base64,") return;
            for (size_t i = comma + 1; i < image.size(); ++i) {
                unsigned char c = static_cast<unsigned char>(image[i]);
                if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=')) return;
            }
        }
        if (mode == "image" && image.empty()) return;
        if (const Json* shade = j.find("shade")) {
            if (!shade->isNumber()) return;
            auto value = shade->asInt(-1);
            if (value < 0 || value > 90) return;
            settings_.homeImageShade = static_cast<int>(value);
        }
        settings_.homeBackground = mode;
        settings_.homeColor = color;
        settings_.homeImage = std::move(image);
        saveSettings();
        showInternalPage(tab, L"aegis://newtab");
    } else if (action == "shortcutSave" && internalPageName(tab->url()) == "newtab") {
        if (tab->isPrivate()) return;
        std::string name = j.find("name") ? trim(j.find("name")->asString()) : "";
        std::string url = j.find("url") ? trim(j.find("url")->asString()) : "";
        std::string old = j.find("old") ? j.find("old")->asString() : "";
        ParsedUrl parsed;
        if (name.empty() || name.size() > 200 || url.size() > 2048 ||
            !parseUrl(url, parsed) || (parsed.scheme != "http" && parsed.scheme != "https") ||
            parsed.host.empty()) return;
        Bookmark b{name, url, "", win::nowUnix()};
        if (!old.empty()) bookmarks_.update(old, std::move(b));
        else if (!bookmarks_.contains(url)) bookmarks_.add(std::move(b));
        showInternalPage(tab, L"aegis://newtab");
    } else if (action == "shortcutDelete" && internalPageName(tab->url()) == "newtab") {
        if (tab->isPrivate()) return;
        std::string url = j.find("url") ? j.find("url")->asString() : "";
        if (!url.empty()) bookmarks_.remove(url);
        showInternalPage(tab, L"aegis://newtab");
    } else if (action == "search") {
        std::string q = j.find("q") ? j.find("q")->asString() : "";
        if (!q.empty())
            navigateActive(resolveNavigation(win::toWide(q), settings_.searchTemplate(),
                                             settings_.httpsFirst));
    } else if (action == "open") {
        std::string url = j.find("url") ? j.find("url")->asString() : "";
        if (!url.empty()) navigateActive(win::toWide(url));
    } else if (action == "retry") {
        if (tab->web) tab->web->Reload();
    } else if (action == "openHttp") {
        std::string url = j.find("url") ? j.find("url")->asString() : "";
        if (url.rfind("https://", 0) == 0) url.replace(0, 5, "http");
        if (!url.empty()) navigateActive(win::toWide(url));
    } else if (action == "tools") {
        newTab(L"aegis://tools", tab->isPrivate());
    } else if (action == "networkTool") {
        const Json* index = j.find("index");
        int64_t requested = index && index->isNumber() ? index->asInt(-1) : -1;
        if (requested >= 0 && requested < NetworkPanel::toolCount()) {
            int i = static_cast<int>(requested);
            Tab* target = newTab(L"aegis://network", tab->isPrivate());
            if (target && target->nativePage) {
                auto* network = static_cast<NetworkPanel*>(target->nativePage.get());
                network->selectTool(i);
                target->setTitle(win::toWide(NetworkPanel::toolName(i)));
                updateChrome();
            }
        }
    } else if (action == "network") {
        newTab(L"aegis://network", tab->isPrivate());
    } else if (action == "security") {
        newTab(L"aegis://security", tab->isPrivate());
    } else if (action == "downloads") {
        newTab(L"aegis://downloads", tab->isPrivate());
    } else if (action == "downloadsRefresh" && internalPageName(tab->url()) == "downloads") {
        sendDownloadSnapshot(tab);
    } else if (action == "downloadControl" && internalPageName(tab->url()) == "downloads") {
        const Json* index = j.find("index");
        const Json* command = j.find("command");
        if (!index || !index->isNumber() || !command || !command->isString()) return;
        int64_t i = index->asInt(-1);
        const auto& active = downloads_->active();
        if (i < 0 || static_cast<size_t>(i) >= active.size()) return;
        ActiveDownload* item = active[static_cast<size_t>(i)].get();
        if (item->hidden || item->privateDownload != tab->isPrivate()) return;
        const std::string op = command->asString();
        if (op == "pause") downloads_->pause(item);
        else if (op == "resume") downloads_->resume(item);
        else if (op == "cancel") downloads_->cancel(item);
        else if (op == "folder") downloads_->openFolder(item);
        else if (op == "remove" && item->state != 0) {
            item->hidden = true;
            if (!item->privateDownload) downloadStore_.removePath(win::toUtf8(item->path));
        }
        sendDownloadSnapshot(tab);
    } else if (action == "downloadHistoryControl" && internalPageName(tab->url()) == "downloads" && !tab->isPrivate()) {
        const Json* index = j.find("index");
        const Json* command = j.find("command");
        if (!index || !index->isNumber() || !command || !command->isString()) return;
        int64_t i = index->asInt(-1);
        const auto& entries = downloadStore_.entries();
        if (i < 0 || static_cast<size_t>(i) >= entries.size()) return;
        const std::string path = entries[static_cast<size_t>(i)].path;
        const Json* requestedPath = j.find("path");
        if (!requestedPath || !requestedPath->isString() || requestedPath->asString() != path) return;
        if (command->asString() == "remove") downloadStore_.removePath(path);
        else if (command->asString() == "folder") {
            ActiveDownload temporary;
            temporary.path = win::toWide(path);
            downloads_->openFolder(&temporary);
        }
        sendDownloadSnapshot(tab);
    } else if (action == "settings") {
        navigateActive(L"aegis://settings");
    } else if (action == "saveSettings") {
        applySettingsFromJson(j);
    } else if (action == "clearHistory") {
        history_.clear();
    } else if (action == "clearCookies") {
        clearAllCookies();
    } else if (action == "exportBookmarks") {
        exportBookmarksDialog();
    } else if (action == "importBookmarks") {
        importBookmarksDialog();
    } else if (action == "deleteAllData") {
        deleteAllData();
    }
}

void BrowserWindow::sendDownloadSnapshot(Tab* tab) {
    if (!tab || !tab->web || !tab->internalDocumentAuthorized ||
        internalPageName(tab->url()) != "downloads" || !downloads_) return;
    Json message = Json::object();
    message.set("kind", "downloads");
    Json current = Json::array();
    const auto& active = downloads_->active();
    for (size_t i = 0; i < active.size(); ++i) {
        const auto& d = active[i];
        if (d->hidden || d->privateDownload != tab->isPrivate()) continue;
        Json item = Json::object();
        item.set("index", static_cast<int64_t>(i));
        item.set("path", win::toUtf8(d->path));
        item.set("received", d->received);
        item.set("total", d->total);
        item.set("state", d->state);
        item.set("paused", d->paused);
        item.set("sha256", d->sha256);
        current.push(std::move(item));
    }
    message.set("active", std::move(current));
    Json history = Json::array();
    if (!tab->isPrivate()) {
        // Newest record per path; active entries are already shown above.
        std::set<std::string> paths;
        for (const auto& d : active) if (!d->privateDownload && !d->hidden) paths.insert(win::toUtf8(d->path));
        const auto& entries = downloadStore_.entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& d = entries[i];
            if (!paths.insert(d.path).second) continue;
            Json item = Json::object();
            item.set("index", static_cast<int64_t>(i));
            item.set("path", d.path);
            item.set("size", static_cast<double>(d.size));
            item.set("status", d.status);
            item.set("sha256", d.sha256);
            history.push(std::move(item));
        }
    }
    message.set("history", std::move(history));
    std::wstring payload = win::toWide(message.dump());
    tab->web->PostWebMessageAsJson(payload.c_str());
}

void BrowserWindow::applySettingsFromJson(const Json& j) {
    const Json* s = j.find("settings");
    if (!s) return;
    if (const Json* v = s->find("homepage")) settings_.homepage = v->asString(settings_.homepage);
    if (const Json* v = s->find("searchEngineId"))
        settings_.searchEngineId = v->asString(settings_.searchEngineId);
    if (const Json* v = s->find("toolbarOrder")) {
        std::string order = v->asString();
        const std::set<std::string> allowed = {"back", "forward", "reload", "home", "address", "security", "downloads"};
        std::set<std::string> seen;
        std::istringstream input(order);
        std::string part, normalized;
        bool valid = true;
        while (std::getline(input, part, ',')) {
            part = trim(part);
            if (!allowed.count(part) || !seen.insert(part).second) { valid = false; break; }
            if (!normalized.empty()) normalized += ",";
            normalized += part;
        }
        if (valid && seen.count("address")) settings_.toolbarOrder = normalized;
        else MessageBoxW(hwnd_, L"Toolbar order is invalid. Use each listed name once and include address.", L"AEGIS settings", MB_OK | MB_ICONWARNING);
    }
    if (const Json* v = s->find("downloadDir"))
        settings_.downloadDir = v->asString(settings_.downloadDir);
    if (const Json* v = s->find("httpsFirst")) settings_.httpsFirst = v->asBool(settings_.httpsFirst);
    if (const Json* v = s->find("blockThirdPartyCookies"))
        settings_.blockThirdPartyCookies = v->asBool(settings_.blockThirdPartyCookies);
    if (const Json* v = s->find("trackingProtection"))
        settings_.trackingProtection = v->asBool(settings_.trackingProtection);
    if (const Json* v = s->find("dnsOverHttps")) settings_.dnsOverHttps = v->asBool(settings_.dnsOverHttps);
    if (const Json* v = s->find("restoreSession"))
        settings_.restoreSession = v->asBool(settings_.restoreSession);
    if (const Json* v = s->find("devToolsEnabled"))
        settings_.devToolsEnabled = v->asBool(settings_.devToolsEnabled);
    if (const Json* v = s->find("confirmExternalApps"))
        settings_.confirmExternalApps = v->asBool(settings_.confirmExternalApps);
    if (const Json* v = s->find("clearCacheOnStart"))
        settings_.clearCacheOnStart = v->asBool(settings_.clearCacheOnStart);
    if (const Json* v = s->find("referrerPolicy"))
        settings_.referrerPolicy = static_cast<int>(v->asInt(settings_.referrerPolicy));
    if (const Json* v = s->find("webrtcPolicy"))
        settings_.webrtcPolicy = static_cast<int>(v->asInt(settings_.webrtcPolicy));
    if (const Json* v = s->find("userAgentOverride"))
        settings_.userAgentOverride = v->asString(settings_.userAgentOverride);
    saveSettings();
    for (auto& t : tabs_) applyWebSettings(t.get());
    layout();
}

void BrowserWindow::clearAllCookies() {
    Tab* t = active_;
    if (!t || !t->web) return;
    Microsoft::WRL::ComPtr<ICoreWebView2CookieManager> cm;
    Microsoft::WRL::ComPtr<ICoreWebView2_2> web2;
    if (FAILED(t->web.As(&web2)) || FAILED(web2->get_CookieManager(&cm)) || !cm) return;
    cm->DeleteAllCookies();
    events_.log("INFO", "All cookies cleared by user");
}

void BrowserWindow::exportBookmarksDialog() {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameW(&ofn)) bookmarks_.exportTo(win::toUtf8(path));
}

void BrowserWindow::importBookmarksDialog() {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"JSON files (*.json)\0*.json\0All files (*.*)\0*.*\0";
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) bookmarks_.importFrom(win::toUtf8(path));
}

void BrowserWindow::deleteAllData() {
    if (!confirmDialog(L"Delete all data",
                       L"Delete all AEGIS data (history, bookmarks, downloads, session, "
                       L"settings, security log)?\n\nThis cannot be undone."))
        return;
    history_.clear();
    win::writeFileAtomicUtf8(profile_.bookmarksPath(), "[]");
    bookmarks_.load();
    win::writeFileAtomicUtf8(profile_.downloadsPath(), "[]");
    downloadStore_.load();
    DeleteFileW(win::toWide(profile_.sessionPath()).c_str());
    DeleteFileW(win::toWide(profile_.eventsPath()).c_str());
    settings_ = Settings{};
    saveSettings();
    events_.log("WARN", "All AEGIS data deleted by user");
    MessageBoxW(hwnd_, L"All AEGIS data has been deleted. Please restart AEGIS.",
                L"AEGIS Browser", MB_OK | MB_ICONINFORMATION);
}

// ---------------------------------------------------------------- Session ---

void BrowserWindow::saveSession() {
    SessionStore store(profile_.sessionPath());
    store.data.tabs.clear();
    for (auto& t : tabs_) {
        if (t->isPrivate()) continue;
        std::string u = win::toUtf8(t->url());
        if (u.empty()) continue;
        store.data.tabs.push_back(SessionTab{u, win::toUtf8(t->title())});
    }
    store.data.closedTabs = closedStack_;
    std::string cipher;
    if (profile_.dpapiProtect(store.dump(), cipher))
        win::writeFileAtomicUtf8(profile_.sessionPath(), cipher);
    sessionDirty_ = false;
}

void BrowserWindow::restoreSession() {
    std::string cipher;
    if (!win::readFileUtf8(profile_.sessionPath(), cipher)) return;
    std::string plain;
    if (!profile_.dpapiUnprotect(cipher, plain)) return;
    SessionStore store(profile_.sessionPath());
    if (!store.load(plain)) return;
    closedStack_ = store.data.closedTabs;
    for (auto& st : store.data.tabs) newTab(win::toWide(st.url));
    if (!tabs_.empty()) activateTab(tabs_.front().get());
}

void BrowserWindow::scheduleSessionSave() {
    sessionDirty_ = true;
    SetTimer(hwnd_, TIMER_SESSION, 800, nullptr);
}

// ----------------------------------------------------------------- Chrome ---

void BrowserWindow::updateChrome() {
    Tab* t = active_;
    if (t) {
        BOOL canBack = FALSE, canForward = FALSE;
        if (t->web) {
            t->web->get_CanGoBack(&canBack);
            t->web->get_CanGoForward(&canForward);
        }
        t->setNav(canBack != FALSE, canForward != FALSE);
        addrBar_.setText(t->url());
        addrBar_.setBookmarked(bookmarks_.contains(win::toUtf8(t->url())));
        updateSecurityIndicator(t);
        btnBack_.setEnabled(t->canGoBack());
        btnFwd_.setEnabled(t->canGoForward());
        btnReload_.setIcon(t->state() == Tab::State::Loading ? ui::Icon::Stop
                                                             : ui::Icon::Reload);
    }
    updateZoomLabel();
    RECT tr{0, 0, 0, S(kTitleH)};
    GetClientRect(hwnd_, &tr);
    tr.bottom = S(kTitleH);
    InvalidateRect(hwnd_, &tr, FALSE);
    tabStrip_.refresh(snapshot(), active_);
}

void BrowserWindow::updateSecurityIndicator(Tab* tab) {
    std::string url = win::toUtf8(tab->url());
    AddressBar::SecurityState s;
    if (tab->state() == Tab::State::Error)
        s = AddressBar::SecurityState::Error;
    else if (tab->isPrivate())
        s = AddressBar::SecurityState::Private;
    else if (isInternalPage(tab->url()))
        s = AddressBar::SecurityState::Internal;
    else if (schemeOf(url) == "https")
        s = AddressBar::SecurityState::Secure;
    else if (schemeOf(url) == "http")
        s = AddressBar::SecurityState::Insecure;
    else
        s = AddressBar::SecurityState::Internal;
    addrBar_.setSecurityState(s);
}

void BrowserWindow::updateZoomLabel() {
    if (!zoomLabel_) return;
    Tab* t = active_;
    if (t && t->zoom() != 1.0) {
        std::wstring text = std::to_wstring(static_cast<int>(t->zoom() * 100)) + L"%";
        SetWindowTextW(zoomLabel_, text.c_str());
        ShowWindow(zoomLabel_, SW_SHOW);
    } else {
        ShowWindow(zoomLabel_, SW_HIDE);
    }
}

void BrowserWindow::setFullscreen(bool on) {
    if (on == fullscreen_) return;
    fullscreen_ = on;
    if (on) {
        GetWindowRect(hwnd_, &savedRect_);
        savedMaximized_ = IsZoomed(hwnd_) != FALSE;
        HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoW(mon, &mi);
        SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOACTIVATE);
    } else {
        SetWindowPos(hwnd_, HWND_TOP, savedRect_.left, savedRect_.top,
                     savedRect_.right - savedRect_.left, savedRect_.bottom - savedRect_.top,
                     SWP_NOACTIVATE);
        if (savedMaximized_) ShowWindow(hwnd_, SW_MAXIMIZE);
    }
    layout();
}

void BrowserWindow::setZoom(double z) {
    z = std::clamp(z, 0.25, 5.0);
    Tab* t = active_;
    if (!t) return;
    t->setZoom(z);
    if (t->controller) t->controller->put_ZoomFactor(z);
    updateZoomLabel();
}
void BrowserWindow::zoomIn() {
    if (active_) setZoom(active_->zoom() + 0.1);
}
void BrowserWindow::zoomOut() {
    if (active_) setZoom(active_->zoom() - 0.1);
}
void BrowserWindow::zoomReset() {
    setZoom(1.0);
}

void BrowserWindow::openPanel(PanelPage page) {
    if (!panel_) return;
    panel_->showPage(page);
    layout();
}
void BrowserWindow::closePanel() {
    if (!panel_) return;
    panel_->hide();
    layout();
}
void BrowserWindow::refreshPanel() {
    if (panel_ && panel_->visible()) panel_->refresh();
}

void BrowserWindow::showFindBar(bool show) {
    if (!findBar_) return;
    ShowWindow(findBar_, show ? SW_SHOW : SW_HIDE);
    findPrev_.setVisible(show);
    findNext_.setVisible(show);
    findClose_.setVisible(show);
    layout();
    if (show) SetFocus(findEdit_);
}

void BrowserWindow::findInPage(const std::wstring& text, bool backward) {
    Tab* t = active_;
    if (!t || !t->web || text.empty()) return;
    std::string js = "window.find(" + html::jsString(win::toUtf8(text)) + ", false, " +
                     (backward ? "true" : "false") + ", true);";
    t->web->ExecuteScript(win::toWide(js).c_str(), nullptr);
}

void BrowserWindow::toggleBookmark() {
    Tab* t = active_;
    if (!t) return;
    std::string url = win::toUtf8(t->url());
    if (url.empty() || isInternalPage(t->url())) return;
    if (bookmarks_.contains(url))
        bookmarks_.remove(url);
    else
        bookmarks_.add(Bookmark{win::toUtf8(t->title()), url, "", win::nowUnix()});
    addrBar_.setBookmarked(bookmarks_.contains(url));
}

bool BrowserWindow::confirmDialog(const std::wstring& title, const std::wstring& text,
                                  bool defaultNo) {
    int r = MessageBoxW(hwnd_, text.c_str(), title.c_str(),
                        MB_YESNO | MB_ICONQUESTION |
                            (defaultNo ? MB_DEFBUTTON2 : MB_DEFBUTTON1));
    return r == IDYES;
}

int BrowserWindow::certErrorDialog(const std::wstring& host, int status) {
    std::wstring desc = win::toWide(pages::errorDescription(status));
    std::wstring text = L"Certificate problem for " + host + L".\n\n" + desc +
                        L"\n\nContinuing may expose you to a man-in-the-middle attack. "
                        L"The runtime may remember this certificate exception for later requests.\n"
                        L"Continue anyway?";
    return MessageBoxW(hwnd_, text.c_str(), L"Certificate warning",
                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
}

int BrowserWindow::permissionDialog(const std::wstring& origin, const std::wstring& kind) {
    std::wstring q = L"Allow " + origin + L" to use " + kind + L"?";
    int r = MessageBoxW(hwnd_, q.c_str(), L"Site permission",
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    if (r != IDYES) return 2; // block once
    std::wstring q2 = L"Always allow " + origin + L" to use " + kind + L"?";
    int r2 = MessageBoxW(hwnd_, q2.c_str(), L"Site permission",
                         MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    return r2 == IDYES ? 1 : 0; // always allow / allow once
}

std::string BrowserWindow::browserVersion() const {
    if (!env_) return "not ready";
    LPWSTR v = nullptr;
    if (FAILED(env_->get_BrowserVersionString(&v)) || !v) return "unknown";
    std::string out = win::toUtf8(v);
    CoTaskMemFree(v);
    return out;
}

DownloadManager& BrowserWindow::downloads() {
    return *downloads_;
}

void BrowserWindow::applySettingsToTabs() {
    for (auto& t : tabs_) applyWebSettings(t.get());
}

// ------------------------------------------------------------------ Menus ---

void BrowserWindow::showMainMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_NEW_TAB, L"New Tab\tCtrl+T");
    AppendMenuW(menu, MF_STRING, IDM_NEW_PRIVATE, L"New Private Window\tCtrl+Shift+N");
    AppendMenuW(menu, MF_STRING, IDM_REOPEN_CLOSED, L"Reopen Closed Tab\tCtrl+Shift+T");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_HISTORY, L"History\tCtrl+H");
    AppendMenuW(menu, MF_STRING, IDM_DOWNLOADS, L"Downloads\tCtrl+J");
    AppendMenuW(menu, MF_STRING, IDM_BOOKMARKS, L"Bookmarks\tCtrl+Shift+O");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    HMENU tools = CreatePopupMenu();
    AppendMenuW(tools, MF_STRING, IDM_TOOLS, L"Local Utilities");
    AppendMenuW(tools, MF_STRING, IDM_SECURITY, L"Security Dashboard\tCtrl+Shift+S");
    AppendMenuW(tools, MF_STRING, IDM_NETWORK, L"Network Tools");
    AppendMenuW(tools, MF_STRING, IDM_INSPECTOR, L"Website Inspector");
    AppendMenuW(tools, MF_STRING, IDM_DIAGNOSTICS, L"Diagnostics");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(tools), L"Security & tools");
    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING, IDM_ZOOM_IN, L"Zoom In\tCtrl++");
    AppendMenuW(view, MF_STRING, IDM_ZOOM_OUT, L"Zoom Out\tCtrl+-");
    AppendMenuW(view, MF_STRING, IDM_ZOOM_RESET, L"Reset Zoom\tCtrl+0");
    AppendMenuW(view, MF_STRING, IDM_FULLSCREEN, L"Full Screen\tF11");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(view), L"View");
    AppendMenuW(menu, MF_STRING, IDM_FIND, L"Find in Page\tCtrl+F");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_SETTINGS, L"Settings");
    AppendMenuW(menu, MF_STRING, IDM_HELP, L"Keyboard Shortcuts");
    AppendMenuW(menu, MF_STRING, IDM_ABOUT, L"About AEGIS Browser");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit");
    RECT br{};
    GetWindowRect(btnMenu_.hwnd(), &br);
    int id = TrackPopupMenuEx(menu, TPM_LEFTALIGN | TPM_RETURNCMD, br.left, br.bottom, hwnd_,
                              nullptr);
    DestroyMenu(menu);
    if (id) handleMenuCommand(id);
}

void BrowserWindow::showTabMenu(Tab* tab) {
    if (!tab) return;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_NEW_TAB, L"New Tab");
    AppendMenuW(menu, MF_STRING, IDM_DUPLICATE, L"Duplicate Tab");
    AppendMenuW(menu, MF_STRING, IDM_PIN, tab->pinned() ? L"Unpin Tab" : L"Pin Tab");
    AppendMenuW(menu, MF_STRING, IDM_RELOAD_TAB, L"Reload");
    AppendMenuW(menu, MF_STRING, IDM_COPY_URL, L"Copy URL");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_CLOSE_TAB, L"Close Tab");
    AppendMenuW(menu, MF_STRING, IDM_CLOSE_OTHERS, L"Close Other Tabs");
    AppendMenuW(menu, MF_STRING, IDM_CLOSE_RIGHT, L"Close Tabs to the Right");
    POINT pt{};
    GetCursorPos(&pt);
    int id = TrackPopupMenuEx(menu, TPM_LEFTALIGN | TPM_RETURNCMD, pt.x, pt.y, hwnd_, nullptr);
    DestroyMenu(menu);
    if (!id) return;
    switch (id) {
        case IDM_NEW_TAB: newTab(L"aegis://newtab", tab->isPrivate()); break;
        case IDM_DUPLICATE: newTab(tab->url(), tab->isPrivate()); break;
        case IDM_PIN:
            tab->setPinned(!tab->pinned());
            tabStrip_.refresh(snapshot(), active_);
            layout();
            break;
        case IDM_RELOAD_TAB:
            if (tab->web) tab->web->Reload();
            break;
        case IDM_COPY_URL: copyText(hwnd_, tab->url()); break;
        case IDM_CLOSE_TAB: closeTab(tab); break;
        case IDM_CLOSE_OTHERS: {
            std::vector<Tab*> all = snapshot();
            for (Tab* t : all)
                if (t != tab) closeTab(t);
            break;
        }
        case IDM_CLOSE_RIGHT: {
            int idx = tabIndex(tab);
            std::vector<Tab*> all = snapshot();
            for (int i = static_cast<int>(all.size()) - 1; i > idx; --i) closeTab(all[i]);
            break;
        }
    }
}

void BrowserWindow::handleMenuCommand(int id) {
    switch (id) {
        case IDM_NEW_TAB: newTab(L"aegis://newtab", active_ && active_->isPrivate()); break;
        case IDM_NEW_PRIVATE: newTab(L"aegis://newtab", true); break;
        case IDM_REOPEN_CLOSED: reopenClosedTab(); break;
        case IDM_CLOSE_TAB:
            if (active_) closeTab(active_);
            break;
        case IDM_CLOSE_OTHERS: {
            std::vector<Tab*> all = snapshot();
            for (Tab* t : all)
                if (t != active_) closeTab(t);
            break;
        }
        case IDM_CLOSE_RIGHT: {
            if (active_) {
                int idx = tabIndex(active_);
                std::vector<Tab*> all = snapshot();
                for (int i = static_cast<int>(all.size()) - 1; i > idx; --i) closeTab(all[i]);
            }
            break;
        }
        case IDM_DUPLICATE:
            if (active_) newTab(active_->url(), active_->isPrivate());
            break;
        case IDM_PIN:
            if (active_) {
                active_->setPinned(!active_->pinned());
                tabStrip_.refresh(snapshot(), active_);
            }
            break;
        case IDM_RELOAD_TAB: reload(); break;
        case IDM_COPY_URL:
            if (active_) copyText(hwnd_, active_->url());
            break;
        case IDM_HISTORY: openPanel(PanelPage::History); break;
        case IDM_DOWNLOADS: newTab(L"aegis://downloads", active_ && active_->isPrivate()); break;
        case IDM_TOOLS: newTab(L"aegis://tools", active_ && active_->isPrivate()); break;
        case IDM_BOOKMARKS: openPanel(PanelPage::Bookmarks); break;
        case IDM_SECURITY: newTab(L"aegis://security", active_ && active_->isPrivate()); break;
        case IDM_NETWORK: newTab(L"aegis://network", active_ && active_->isPrivate()); break;
        case IDM_INSPECTOR: openPanel(PanelPage::Inspector); break;
        case IDM_DIAGNOSTICS: openPanel(PanelPage::Diagnostics); break;
        case IDM_SETTINGS: navigateActive(L"aegis://settings"); break;
        case IDM_HELP: navigateActive(L"aegis://help"); break;
        case IDM_ABOUT: {
            std::wstring text = L"AEGIS Browser 1.0.0\n\n"
                                L"Security-focused web browser for Windows.\n"
                                L"Rendering: Microsoft Edge WebView2 " +
                                win::toWide(browserVersion()) +
                                L"\n\nAEGIS collects no telemetry and has no accounts.\n"
                                L"Private browsing reduces local traces; it does not "
                                L"provide anonymity.";
            MessageBoxW(hwnd_, text.c_str(), L"About AEGIS Browser",
                        MB_OK | MB_ICONINFORMATION);
            break;
        }
        case IDM_EXIT: DestroyWindow(hwnd_); break;
        case IDM_ZOOM_IN: zoomIn(); break;
        case IDM_ZOOM_OUT: zoomOut(); break;
        case IDM_ZOOM_RESET: zoomReset(); break;
        case IDM_FULLSCREEN: setFullscreen(!fullscreen_); break;
        case IDM_FIND: showFindBar(true); break;
    }
}

// -------------------------------------------------------------- Shortcuts ---

bool BrowserWindow::handleShortcut(WPARAM vk, bool ctrl, bool shift, bool alt) {
    if (vk == VK_ESCAPE && fullscreen_) {
        setFullscreen(false);
        return true;
    }
    if (vk == VK_F11) {
        setFullscreen(!fullscreen_);
        return true;
    }
    if (vk == VK_F6) {
        addrBar_.focusSelectAll();
        return true;
    }
    if (vk == VK_F5) {
        reload();
        return true;
    }
    if (alt && vk == VK_LEFT) {
        goBack();
        return true;
    }
    if (alt && vk == VK_RIGHT) {
        goForward();
        return true;
    }
    if (!ctrl) return false;

    auto cycle = [&](int dir) {
        if (tabs_.empty()) return;
        int idx = tabIndex(active_);
        int next = (idx + dir + static_cast<int>(tabs_.size())) %
                   static_cast<int>(tabs_.size());
        activateTab(tabs_[next].get());
    };

    switch (vk) {
        case 'T':
            if (shift) reopenClosedTab();
            else newTab(L"aegis://newtab", active_ && active_->isPrivate());
            return true;
        case 'W':
            if (shift) SendMessageW(hwnd_, WM_CLOSE, 0, 0);
            else if (active_) closeTab(active_);
            return true;
        case 'L':
        case 'K':
            addrBar_.focusSelectAll();
            return true;
        case 'R': reload(); return true;
        case 'D': toggleBookmark(); return true;
        case 'F': showFindBar(true); return true;
        case 'H': openPanel(PanelPage::History); return true;
        case 'J': newTab(L"aegis://downloads", active_ && active_->isPrivate()); return true;
        case 'N':
            if (shift) newTab(L"aegis://newtab", true);
            return shift;
        case 'O':
            if (shift) openPanel(PanelPage::Bookmarks);
            return shift;
        case 'S':
            if (shift) newTab(L"aegis://security", active_ && active_->isPrivate());
            return shift;
        case VK_TAB:
            cycle(shift ? -1 : 1);
            return true;
        case VK_PRIOR: cycle(-1); return true;
        case VK_NEXT: cycle(1); return true;
        case VK_ADD:
        case VK_OEM_PLUS: zoomIn(); return true;
        case VK_SUBTRACT:
        case VK_OEM_MINUS: zoomOut(); return true;
        case '0': zoomReset(); return true;
        case VK_ESCAPE:
            if (active_ && active_->state() == Tab::State::Loading) stop();
            return true;
        default:
            if (vk == '9' && !tabs_.empty()) {
                activateTab(tabs_.back().get());
                return true;
            }
            if (vk >= '1' && vk <= '8') {
                int idx = static_cast<int>(vk - '1');
                if (idx < static_cast<int>(tabs_.size())) activateTab(tabs_[idx].get());
                return true;
            }
            return false;
    }
}

// ----------------------------------------------------------------- Layout ---

void BrowserWindow::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int titleH = 0; // Tab row and caption controls share the top client row.
    int tabH = fullscreen_ ? 0 : S(kTabH);
    int toolbarH = fullscreen_ ? 0 : S(kToolbarH);
    bool findVisible = findBar_ && IsWindowVisible(findBar_);
    int findH = findVisible ? S(kFindH) : 0;

    const int captionWidth = S(46);
    const int tabRight = std::max(0, w - captionWidth * 3 - S(42));
    tabStrip_.setBounds({0, titleH, tabRight, titleH + tabH});
    const int plusX = std::min(tabRight, tabStrip_.nextButtonX());
    btnNewTab_.setBounds({plusX, titleH + S(3), plusX + S(34), titleH + tabH - S(3)});
    // The plus is a sibling of the strip and may overlap its unused area.
    // Keep it above the strip so it remains visible and clickable.
    if (btnNewTab_.hwnd()) SetWindowPos(btnNewTab_.hwnd(), HWND_TOP, 0, 0, 0, 0,
                                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    btnNewTab_.setVisible(!fullscreen_);
    btnMinimize_.setBounds({w - captionWidth * 3, 0, w - captionWidth * 2, tabH});
    btnMaximize_.setBounds({w - captionWidth * 2, 0, w - captionWidth, tabH});
    btnCloseWindow_.setBounds({w - captionWidth, 0, w, tabH});
    btnMaximize_.setIcon(IsZoomed(hwnd_) ? ui::Icon::Restore : ui::Icon::Maximize);
    btnMinimize_.setVisible(!fullscreen_);
    btnMaximize_.setVisible(!fullscreen_);
    btnCloseWindow_.setVisible(!fullscreen_);
    ShowWindow(tabStrip_.hwnd(), fullscreen_ ? SW_HIDE : SW_SHOW);
    ShowWindow(addrBar_.hwnd(), fullscreen_ ? SW_HIDE : SW_SHOW);
    btnMenu_.setVisible(!fullscreen_);
    if (fullscreen_ && zoomLabel_) ShowWindow(zoomLabel_, SW_HIDE);
    else updateZoomLabel();
    int ty = titleH + tabH;
    std::vector<std::string> order;
    std::set<std::string> seen;
    std::istringstream input(settings_.toolbarOrder);
    std::string part;
    const std::set<std::string> allowed = {"back", "forward", "reload", "home", "address", "security", "downloads"};
    while (std::getline(input, part, ',')) {
        part = trim(part);
        if (allowed.count(part) && seen.insert(part).second) order.push_back(part);
    }
    if (!seen.count("address")) {
        order = {"back", "forward", "reload", "home", "address", "security", "downloads"};
        seen = {"back", "forward", "reload", "home", "address", "security", "downloads"};
    }
    btnBack_.setVisible(!fullscreen_ && seen.count("back"));
    btnFwd_.setVisible(!fullscreen_ && seen.count("forward"));
    btnReload_.setVisible(!fullscreen_ && seen.count("reload"));
    btnHome_.setVisible(!fullscreen_ && seen.count("home"));
    btnPanel_.setVisible(!fullscreen_ && seen.count("security"));
    btnDownloads_.setVisible(!fullscreen_ && seen.count("downloads"));
    const int buttonWidth = S(38);
    const int labelWidth = S(52);
    const int available = w - S(16) - labelWidth - buttonWidth * (static_cast<int>(order.size()) + 1);
    const int addressWidth = std::max(S(80), available);
    int bx = S(8);
    auto buttonFor = [&](const std::string& name) -> ui::IconButton* {
        if (name == "back") return &btnBack_;
        if (name == "forward") return &btnFwd_;
        if (name == "reload") return &btnReload_;
        if (name == "home") return &btnHome_;
        if (name == "security") return &btnPanel_;
        if (name == "downloads") return &btnDownloads_;
        return nullptr;
    };
    for (const auto& name : order) {
        if (name == "address") {
            addrBar_.setBounds({bx, ty + S(4), bx + addressWidth, ty + toolbarH - S(4)});
            bx += addressWidth;
        } else if (auto* button = buttonFor(name)) {
            button->setBounds({bx, ty + S(6), bx + S(34), ty + toolbarH - S(6)});
            bx += buttonWidth;
        }
    }
    btnAccount_.setVisible(!fullscreen_);
    btnAccount_.setBounds({bx, ty + S(6), bx + S(34), ty + toolbarH - S(6)});
    bx += buttonWidth;
    if (zoomLabel_) MoveWindow(zoomLabel_, bx, ty + S(13), S(48), S(20), TRUE);
    bx += labelWidth;
    btnMenu_.setBounds({bx, ty + S(6), bx + S(34), ty + toolbarH - S(6)});

    int contentY = ty + toolbarH;
    if (findVisible && findBar_) {
        MoveWindow(findBar_, w - S(400), contentY, S(392), S(kFindH), TRUE);
        MoveWindow(findEdit_, S(4), S(4), S(280), S(26), TRUE);
        findPrev_.setBounds({S(292), contentY + S(4), S(292) + S(30), contentY + S(30)});
        findNext_.setBounds({S(326), contentY + S(4), S(326) + S(30), contentY + S(30)});
        findClose_.setBounds({S(360), contentY + S(4), S(360) + S(30), contentY + S(30)});
        contentY += findH;
    }

    contentRect_ = {0, contentY, w, h};
    updateTabBounds();

    if (panel_ && panel_->visible())
        panel_->setBounds({w - S(460), contentY, w, h});

    InvalidateRect(hwnd_, nullptr, FALSE);
}

void BrowserWindow::paint() {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd_, &ps);
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    HBRUSH bg = CreateSolidBrush(theme::kWindowBg);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    EndPaint(hwnd_, &ps);
}

int BrowserWindow::captionButtonAt(POINT pt) const {
    if (fullscreen_) return 0;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int titleH = S(kTitleH);
    if (pt.y < 0 || pt.y >= titleH) return 0;
    int bw = S(46);
    if (pt.x >= rc.right - bw) return 3;
    if (pt.x >= rc.right - bw * 2) return 2;
    if (pt.x >= rc.right - bw * 3) return 1;
    return 0;
}

void BrowserWindow::drawCaptionButtons(HDC hdc, const RECT& rc, int titleH) {
    int bw = S(46);
    struct Btn {
        int id;
        ui::Icon icon;
    };
    Btn btns[3] = {{1, ui::Icon::Minimize},
                   {2, IsZoomed(hwnd_) ? ui::Icon::Restore : ui::Icon::Maximize},
                   {3, ui::Icon::Close}};
    for (int i = 0; i < 3; ++i) {
        RECT r{rc.right - bw * (3 - i), 0, rc.right - bw * (2 - i), titleH};
        if (captionHover_ == btns[i].id) {
            HBRUSH hb = CreateSolidBrush(btns[i].id == 3 ? RGB(0xE8, 0x11, 0x23)
                                                         : theme::kHover);
            FillRect(hdc, &r, hb);
            DeleteObject(hb);
        }
        RECT ir = r;
        InflateRect(&ir, -S(14), -S(9));
        ui::drawIcon(hdc, btns[i].icon, ir, theme::kText);
    }
}

// ------------------------------------------------------------ Window proc ---

LRESULT CALLBACK BrowserWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    BrowserWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<BrowserWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT BrowserWindow::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCALCSIZE: {
            if (!wp) return 0;
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
            if (IsZoomed(hwnd_) && !fullscreen_) {
                UINT dpi = GetDpiForWindow(hwnd_);
                int bx = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
                         GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                int by = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
                         GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                InflateRect(&params->rgrc[0], -bx, -by);
            }
            return 0;
        }
        case WM_NCHITTEST: {
            if (fullscreen_ || IsZoomed(hwnd_)) return HTCLIENT;
            RECT r{}; GetWindowRect(hwnd_, &r);
            const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            UINT dpi = GetDpiForWindow(hwnd_);
            const int bx = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
                           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            const int by = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
                           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            bool left = x < r.left + bx, right = x >= r.right - bx;
            bool top = y < r.top + by, bottom = y >= r.bottom - by;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            return HTCLIENT;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            layout();
            return 0;
        case WM_PAINT:
            paint();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize = {S(480), S(320)};
            return 0;
        }
        case WM_CLOSE: {
            saveSession();
            if (!fullscreen_) {
                RECT rc{};
                GetWindowRect(hwnd_, &rc);
                settings_.winX = rc.left;
                settings_.winY = rc.top;
                settings_.winW = rc.right - rc.left;
                settings_.winH = rc.bottom - rc.top;
                settings_.winMaximized = IsZoomed(hwnd_) != FALSE;
            }
            saveSettings();
            DestroyWindow(hwnd_);
            return 0;
        }
        case WM_DESTROY: {
            closing_ = true;
            lifetime_.reset();
            while (!tabs_.empty()) {
                Tab* t = tabs_.back().get();
                unwireTabEvents(t);
                if (t->controller) t->controller->Close();
                tabs_.pop_back();
            }
            downloads_.reset();
            if (panel_) {
                delete panel_;
                panel_ = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        }
        case WM_DPICHANGED: {
            dpi_ = GetDpiForWindow(hwnd_);
            if (fontUi_) DeleteObject(fontUi_);
            if (fontMono_) DeleteObject(fontMono_);
            fontUi_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                  FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                  CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            fontMono_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                                    FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                    CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    FIXED_PITCH | FF_DONTCARE, L"Consolas");
            RECT* suggested = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            layout();
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_SESSION && sessionDirty_) saveSession();
            if (wp == TIMER_PROGRESS) addrBar_.setLoading(true); // repaint progress
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (code == BN_CLICKED) {
                switch (id) {
                    case IDC_MINIMIZE: ShowWindow(hwnd_, SW_MINIMIZE); break;
                    case IDC_MAXIMIZE: ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE); break;
                    case IDC_CLOSEWINDOW: SendMessageW(hwnd_, WM_CLOSE, 0, 0); break;
                    case IDC_BACK: goBack(); break;
                    case IDC_FWD: goForward(); break;
                    case IDC_RELOAD:
                        if (active_ && active_->state() == Tab::State::Loading)
                            stop();
                        else
                            reload();
                        break;
                    case IDC_HOME: goHome(); break;
                    case IDC_PANEL: newTab(L"aegis://security", active_ && active_->isPrivate()); break;
                    case IDC_DOWNLOADS: newTab(L"aegis://downloads", active_ && active_->isPrivate()); break;
                    case IDC_NEWTAB: newTab(L"aegis://newtab", active_ && active_->isPrivate()); break;
                    case IDC_ACCOUNT: newTab(L"https://accounts.google.com/", active_ && active_->isPrivate()); break;
                    case IDC_MENU: showMainMenu(); break;
                    case IDC_FINDPREV:
                    case IDC_FINDNEXT: {
                        int n = GetWindowTextLengthW(findEdit_);
                        std::wstring text(static_cast<size_t>(n) + 1, L'\0');
                        int copied = GetWindowTextW(findEdit_, text.data(), n + 1);
                        text.resize(static_cast<size_t>(copied));
                        findInPage(text, id == IDC_FINDPREV);
                        break;
                    }
                    case IDC_FINDCLOSE: showFindBar(false); break;
                }
            }
            return 0;
        }
        case WM_AEGIS_TABS_SCROLLED:
            layout();
            return 0;
        case WM_AEGIS_DOWNLOAD_DONE: {
            if (downloads_) downloads_->consumeCompletedHashes();
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

LRESULT CALLBACK BrowserWindow::FindEditSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                 UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<BrowserWindow*>(ref);
    if (msg == WM_KEYDOWN && self) {
        if (wp == VK_RETURN) {
            int n = GetWindowTextLengthW(hwnd);
            std::wstring text(static_cast<size_t>(n) + 1, L'\0');
            int copied = GetWindowTextW(hwnd, text.data(), n + 1);
            text.resize(static_cast<size_t>(copied));
            self->findInPage(text, false);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            self->showFindBar(false);
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

} // namespace aegis
