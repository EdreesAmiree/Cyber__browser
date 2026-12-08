#include "InspectorPanel.h"

#include <thread>

#include "../security/TlsInspector.h"
#include "../ui/Theme.h"
#include "../util/UrlParser.h"
#include "../util/WinUtil.h"
#include "../browser/BrowserWindow.h"
#include "DnsClient.h"
#include "NetTools.h"
#include "SystemNet.h"
#include "../browser/Tab.h"

namespace aegis {
namespace {
bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisInspectorPanel";
constexpr UINT WM_ASYNC_TEXT = WM_APP + 1;
enum { IDC_RUN = 400 };
} // namespace

InspectorPanel::~InspectorPanel() {
    gen_->fetch_add(1);
    mailbox_->close();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
}

void InspectorPanel::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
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
    btnRun_ = CreateWindowExW(0, L"BUTTON", L"Run inspection", WS_CHILD | WS_VISIBLE |
                                                  BS_PUSHBUTTON,
                              0, 0, 10, 10, hwnd_,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_RUN)), hInst,
                              nullptr);
    SendMessageW(btnRun_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    layout();
}

void InspectorPanel::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void InspectorPanel::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    MoveWindow(btnRun_, 8, 8, 120, 28, TRUE);
    MoveWindow(out_, 8, 44, w - 16, h - 52, TRUE);
}

void InspectorPanel::appendText(const std::string& s) {
    std::wstring w = win::toWide(s);
    int len = GetWindowTextLengthW(out_);
    SendMessageW(out_, EM_SETSEL, len, len);
    SendMessageW(out_, EM_REPLACESEL, 0, reinterpret_cast<LPARAM>(w.c_str()));
}

void InspectorPanel::refresh() {
    SetWindowTextW(out_, L"");
    Tab* t = owner_->activeTab();
    if (!t) {
        appendText("No active tab.\n");
        return;
    }
    std::string url = win::toUtf8(t->url());
    std::string out = "=== Observed by the browser ===\n";
    out += "Final URL:  " + url + "\n";
    out += "Domain:     " + domainOf(url) + "\n";
    out += "Title:      " + win::toUtf8(t->title()) + "\n";
    out += "Load time:  " + std::to_string(t->loadMs()) + " ms\n";
    out += "Mixed content: " +
           std::string(t->mixedContentSeen() ? "detected" : "none detected") + "\n";
    out += "Trackers blocked: " + std::to_string(t->blockedRequests()) + "\n";
    out += "\nPress \"Run inspection\" for diagnostic requests (DNS, TLS, HTTP).\n";
    out += "Diagnostic results come from separate connections, not the browser.\n";
    appendText(out);
}

void InspectorPanel::runInspection() {
    Tab* t = owner_->activeTab();
    if (!t) return;
    std::string url = win::toUtf8(t->url());
    std::string host = hostOf(url);
    std::string scheme = schemeOf(url);
    if (host.empty() || (scheme != "http" && scheme != "https")) {
        appendText("\nInspection requires an http/https page.\n");
        return;
    }
    appendText("\nRunning diagnostic requests for " + host + " ...\n");
    auto mailbox = mailbox_;
    auto gen = gen_;
    int myGen = gen->fetch_add(1) + 1;
    workers_.emplace_back([mailbox, gen, myGen, url, host, scheme]() {
        auto emit = [&](const std::string& s) {
            if (gen->load() != myGen) return;
            mailbox->post(s);
        };
        std::string server = systemDnsServer();
        emit("\n=== DNS (via " + server + ") ===\n");
        DnsResult dns = dnsQueryAll(host, server);
        if (!dns.ok) {
            emit("DNS failed: " + dns.error + "\n");
        } else {
            for (const auto& rec : dns.records)
                emit("  " + dnsTypeName(rec.type) + "  " + rec.name + "  " +
                     std::to_string(rec.ttl) + "s  " + rec.data + "\n");
        }
        if (scheme == "https") {
            emit("\n=== TLS certificate ===\n");
            CertInfo cert = inspectTls(host, 443);
            if (!cert.ok) {
                emit("TLS failed: " + cert.error + "\n");
            } else {
                emit("  Subject:  " + cert.subject + "\n");
                emit("  Issuer:   " + cert.issuer + "\n");
                emit("  Valid:    " + cert.notBefore + " .. " + cert.notAfter +
                     (cert.expired ? "  (EXPIRED)" : "") + "\n");
                emit("  Protocol: " + cert.protocol + "  Cipher: " + cert.cipher +
                     "  Hash: " + cert.hashAlg + "\n");
                emit("  SHA-1:    " + cert.thumbprint + "\n");
            }
        }
        emit("\n=== HTTP (WinHTTP, manual redirects) ===\n");
        HttpOutcome http = httpInspect(url);
        if (!http.ok) {
            emit("HTTP failed: " + http.error + "\n");
        } else {
            char buf[256];
            std::snprintf(buf, sizeof buf, "  Status: %d   Elapsed: %lld ms\n", http.status,
                          static_cast<long long>(http.elapsedMs));
            emit(buf);
            for (const auto& [code, loc] : http.redirectChain) {
                std::snprintf(buf, sizeof buf, "  %d -> %s\n", code, loc.c_str());
                emit(buf);
            }
            emit("  Final URL: " + http.finalUrl + "\n\n  Headers:\n");
            // Indent header lines.
            std::string headers = http.headers;
            std::string indented;
            size_t start = 0;
            while (start < headers.size()) {
                size_t nl = headers.find('\n', start);
                if (nl == std::string::npos) nl = headers.size();
                indented += "  " + headers.substr(start, nl - start) + "\n";
                start = nl + 1;
            }
            emit(indented);
        }
        emit("\nInspection complete. AEGIS cannot inspect server internals; "
             "only public responses are shown.\n");
    });
}

LRESULT CALLBACK InspectorPanel::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    InspectorPanel* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<InspectorPanel*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<InspectorPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT InspectorPanel::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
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
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_RUN) runInspection();
            return 0;
        case WM_ASYNC_TEXT: {
            for (const auto& text : mailbox_->take()) appendText(text);
            return 0;
        }
        case WM_DESTROY:
            mailbox_->close();
            gen_->fetch_add(1);
            if (bgBrush_) DeleteObject(bgBrush_);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace aegis
