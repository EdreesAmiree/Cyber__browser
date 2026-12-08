#include "SecurityPanel.h"

#include <commctrl.h>
#include <thread>
#include <cstdio>
#include <wrl/event.h>

#include "../ui/Theme.h"
#include "../util/UrlParser.h"
#include "../util/WinUtil.h"
#include "../browser/BrowserWindow.h"
#include "../browser/Tab.h"
#include "TlsInspector.h"

namespace aegis {
namespace {
bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisSecurityPanel";
constexpr UINT WM_ASYNC_TEXT = WM_APP + 1;
enum { IDC_CERT = 200, IDC_COOKIES, IDC_CLEAR, IDC_REFRESH };
} // namespace

SecurityPanel::~SecurityPanel() {
    mailbox_->close();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
}

void SecurityPanel::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    if (!g_registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_registered = true;
    }
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 100,
                            100, parent, nullptr, hInst, this);
    mailbox_->attach(hwnd_, WM_ASYNC_TEXT);
    bgBrush_ = CreateSolidBrush(theme::kPanelBg);
    out_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                               ES_READONLY,
                           0, 0, 10, 10, hwnd_, nullptr, hInst, nullptr);
    SendMessageW(out_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontMono()), TRUE);
    auto makeBtn = [&](const wchar_t* text, int id) {
        HWND b = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0,
                                 10, 10, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst,
                                 nullptr);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
        return b;
    };
    btnCert_ = makeBtn(L"Inspect certificate", IDC_CERT);
    btnCookies_ = makeBtn(L"Site cookies", IDC_COOKIES);
    btnClear_ = makeBtn(L"Clear site data", IDC_CLEAR);
    btnRefresh_ = makeBtn(L"Refresh", IDC_REFRESH);
    layout();
}

void SecurityPanel::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int btnH = 28, gap = 6;
    int btnY = h - btnH - 8;
    int bw = (w - 16 - gap * 3) / 4;
    MoveWindow(btnCert_, 8, btnY, bw, btnH, TRUE);
    MoveWindow(btnCookies_, 8 + bw + gap, btnY, bw, btnH, TRUE);
    MoveWindow(btnClear_, 8 + (bw + gap) * 2, btnY, bw, btnH, TRUE);
    MoveWindow(btnRefresh_, 8 + (bw + gap) * 3, btnY, bw, btnH, TRUE);
    MoveWindow(out_, 8, 8, w - 16, btnY - 16, TRUE);
}

void SecurityPanel::appendText(const std::string& s) {
    std::wstring w = win::toWide(s);
    int len = GetWindowTextLengthW(out_);
    SendMessageW(out_, EM_SETSEL, len, len);
    SendMessageW(out_, EM_REPLACESEL, 0, reinterpret_cast<LPARAM>(w.c_str()));
}

void SecurityPanel::clearText() {
    SetWindowTextW(out_, L"");
}

void SecurityPanel::refresh() {
    clearText();
    Tab* t = owner_->activeTab();
    if (!t) {
        appendText("No active tab.\n");
        return;
    }
    std::string url = win::toUtf8(t->url());
    std::string host = hostOf(url);
    std::string scheme = schemeOf(url);
    std::string out;
    out += "=== Current site ===\n";
    out += "URL:        " + url + "\n";
    out += "Domain:     " + domainOf(url) + "\n";
    out += "Scheme:     " + scheme + "\n";
    out += "HTTPS:      " +
           std::string(scheme == "https" ? "yes (encrypted)"
                                         : (scheme == "http" ? "NO - plaintext HTTP" : "n/a")) +
           "\n";
    out += "Private:    " + std::string(t->isPrivate() ? "yes" : "no") + "\n";
    out += "Load time:  " + std::to_string(t->loadMs()) + " ms\n";
    out += "Mixed content: " +
           std::string(t->mixedContentSeen() ? "DETECTED on this page" : "none detected") + "\n";
    out += "Trackers blocked: " + std::to_string(t->blockedRequests()) + " requests\n";
    out += "\n=== Browser protections ===\n";
    out += "HTTPS-first: " + std::string(owner_->settings().httpsFirst ? "on" : "off") + "\n";
    out += "Tracking protection: " +
           std::string(owner_->settings().trackingProtection ? "on" : "off") + "\n";
    out += "Third-party cookies: " +
           std::string(owner_->settings().blockThirdPartyCookies ? "blocked" : "allowed") + "\n";
    out += "Referrer policy: " + std::to_string(owner_->settings().referrerPolicy) +
           " (0=default, 1=strict, 2=never)\n";
    out += "WebRTC: " + std::to_string(owner_->settings().webrtcPolicy) +
           " (0=allow, 1=hide local IPs, 2=block)\n";
    out += "DNS over HTTPS: " + std::string(owner_->settings().dnsOverHttps ? "on" : "off") + "\n";
    out += "\n=== Site permissions ===\n";
    std::string origin = scheme + "://" + host;
    bool any = false;
    for (const auto& [k, v] : owner_->settings().sitePermissions) {
        if (k.rfind(origin + "|", 0) == 0) {
            out += "  " + k.substr(origin.size() + 1) + ": " + (v == 1 ? "allow" : "deny") + "\n";
            any = true;
        }
    }
    if (!any) out += "  (no stored decisions for this site)\n";
    out += "\n=== Recent security events ===\n";
    auto tail = owner_->events().tail(12);
    if (tail.empty()) out += "  (none)\n";
    for (const auto& line : tail) out += "  " + line + "\n";
    out += "\nUse \"Inspect certificate\" for a live TLS certificate check.\n";
    appendText(out);
}

void SecurityPanel::inspectCertificate() {
    Tab* t = owner_->activeTab();
    if (!t) return;
    std::string url = win::toUtf8(t->url());
    std::string host = hostOf(url);
    if (schemeOf(url) != "https" || host.empty()) {
        appendText("\nCertificate inspection requires an HTTPS site.\n");
        return;
    }
    appendText("\nInspecting TLS certificate for " + host + ":443 ...\n");
    auto mailbox = mailbox_;
    workers_.emplace_back([mailbox, host]() {
        CertInfo info = inspectTls(host, 443);
        std::string text;
        if (!info.ok) {
            text = "TLS inspection failed: " + info.error + "\n";
        } else {
            text = "\n=== TLS certificate (independent SChannel handshake) ===\n";
            text += "Subject:   " + info.subject + "\n";
            text += "Issuer:    " + info.issuer + "\n";
            text += "Valid:     " + info.notBefore + " .. " + info.notAfter +
                    (info.expired ? "  (EXPIRED)" : "") + "\n";
            text += "Serial:    " + info.serial + "\n";
            text += "SHA-1:     " + info.thumbprint + "\n";
            text += "Protocol:  " + info.protocol + "\n";
            text += "Cipher:    " + info.cipher + "\n";
            text += "Hash:      " + info.hashAlg + "\n";
            if (!info.sans.empty()) {
                text += "SANs:\n";
                for (const auto& s : info.sans) text += "  - " + s + "\n";
            }
            text += "Note: this is a separate diagnostic connection. The browser "
                    "validates certificates independently.\n";
        }
        mailbox->post(std::move(text));
    });
}

void SecurityPanel::showSiteCookies() {
    Tab* t = owner_->activeTab();
    if (!t || !t->web) return;
    Microsoft::WRL::ComPtr<ICoreWebView2CookieManager> cm;
    Microsoft::WRL::ComPtr<ICoreWebView2_2> web2;
    if (FAILED(t->web.As(&web2)) || FAILED(web2->get_CookieManager(&cm)) || !cm) return;
    std::wstring uri = t->url();
    auto mailbox = mailbox_;
    cm->GetCookies(uri.c_str(),
                   Microsoft::WRL::Callback<ICoreWebView2GetCookiesCompletedHandler>(
                       [mailbox](HRESULT hr, ICoreWebView2CookieList* list)
                           -> HRESULT {
                       std::string text = "\n=== Cookies ===\n";
                       if (FAILED(hr) || !list) {
                           text += "(failed to read cookies)\n";
                       } else {
                           {
                               UINT32 count = 0;
                               list->get_Count(&count);
                               text += std::to_string(count) + " cookie(s):\n";
                               for (UINT32 i = 0; i < count; ++i) {
                                   Microsoft::WRL::ComPtr<ICoreWebView2Cookie> c;
                                   if (FAILED(list->GetValueAtIndex(i, &c)) || !c) continue;
                                   LPWSTR name = nullptr, value = nullptr, domain = nullptr,
                                          path = nullptr;
                                   c->get_Name(&name);
                                   c->get_Value(&value);
                                   c->get_Domain(&domain);
                                   c->get_Path(&path);
                                   BOOL secure = FALSE, httpOnly = FALSE;
                                   c->get_IsSecure(&secure);
                                   c->get_IsHttpOnly(&httpOnly);
                                   DOUBLE expires = 0;
                                   c->get_Expires(&expires);
                                   text += "  " + win::toUtf8(name ? name : L"") + "=" +
                                           win::toUtf8(value ? value : L"") + "\n";
                                   text += "    domain=" + win::toUtf8(domain ? domain : L"") +
                                           " path=" + win::toUtf8(path ? path : L"") +
                                           (secure ? " secure" : "") +
                                           (httpOnly ? " httpOnly" : "") + "\n";
                                   if (expires > 0) {
                                       SYSTEMTIME st{};
                                       if (VariantTimeToSystemTime(expires, &st)) {
                                           char buf[32];
                                           std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d",
                                                         st.wYear, st.wMonth, st.wDay, st.wHour,
                                                         st.wMinute);
                                           text += std::string("    expires=") + buf + "\n";
                                       }
                                   } else {
                                       text += "    expires=session\n";
                                   }
                                   if (name) CoTaskMemFree(name);
                                   if (value) CoTaskMemFree(value);
                                   if (domain) CoTaskMemFree(domain);
                                   if (path) CoTaskMemFree(path);
                               }
                           }
                       }
                       mailbox->post(std::move(text));
                       return S_OK;
                   }).Get());
}

void SecurityPanel::clearSiteData() {
    Tab* t = owner_->activeTab();
    if (!t || !t->web) return;
    std::string host = hostOf(win::toUtf8(t->url()));
    Microsoft::WRL::ComPtr<ICoreWebView2CookieManager> cm;
    Microsoft::WRL::ComPtr<ICoreWebView2_2> web2;
    if (SUCCEEDED(t->web.As(&web2)) && SUCCEEDED(web2->get_CookieManager(&cm)) && cm) {
        // Enumerate cookies matching the actual site URI; remove each exact cookie.
        auto manager = cm;
        cm->GetCookies(t->url().c_str(),
            Microsoft::WRL::Callback<ICoreWebView2GetCookiesCompletedHandler>(
                [manager](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                    if (FAILED(hr) || !list) return S_OK;
                    UINT32 count = 0;
                    list->get_Count(&count);
                    for (UINT32 i = 0; i < count; ++i) {
                        Microsoft::WRL::ComPtr<ICoreWebView2Cookie> cookie;
                        if (SUCCEEDED(list->GetValueAtIndex(i, &cookie)) && cookie)
                            manager->DeleteCookie(cookie.Get());
                    }
                    return S_OK;
                }).Get());
    }
    t->web->ExecuteScript(
        L"try{localStorage.clear();}catch(e){} try{sessionStorage.clear();}catch(e){} "
        L"if('indexedDB' in window&&indexedDB.databases){"
        L"indexedDB.databases().then(ds=>ds.forEach(d=>indexedDB.deleteDatabase(d.name)));}",
        nullptr);
    owner_->events().log("INFO", "Site data cleared for " + host);
    appendText("\nSite data deletion requested for " + host + " (cookies, local/session storage).\n");
}

LRESULT CALLBACK SecurityPanel::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SecurityPanel* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<SecurityPanel*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<SecurityPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT SecurityPanel::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, bgBrush_);
            return 1;
        }
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == out_) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, theme::kText);
                SetBkColor(hdc, theme::kPanelBg);
                return reinterpret_cast<LRESULT>(bgBrush_);
            }
            break;
        case WM_SIZE:
            layout();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDC_CERT) inspectCertificate();
            else if (id == IDC_COOKIES) showSiteCookies();
            else if (id == IDC_CLEAR) clearSiteData();
            else if (id == IDC_REFRESH) refresh();
            return 0;
        }
        case WM_ASYNC_TEXT: {
            for (const auto& text : mailbox_->take()) appendText(text);
            return 0;
        }
        case WM_DESTROY:
            mailbox_->close();
            if (bgBrush_) DeleteObject(bgBrush_);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace aegis
