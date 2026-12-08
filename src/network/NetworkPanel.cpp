#include "NetworkPanel.h"

#include <commctrl.h>
#include <functional>
#include <map>
#include <thread>

#include "../security/TlsInspector.h"
#include "../ui/Theme.h"
#include "../util/IpUtil.h"
#include "../util/UrlParser.h"
#include "../util/WinUtil.h"
#include "../browser/BrowserWindow.h"
#include "DnsClient.h"
#include "NetTools.h"
#include "SystemNet.h"

namespace aegis {
namespace {

bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisNetworkPanel";
constexpr UINT WM_ASYNC_TEXT = WM_APP + 1;
enum { IDC_RUN = 300, IDC_STOP };

struct ToolCtx {
    std::shared_ptr<AsyncText> mailbox;
    std::shared_ptr<std::atomic<int>> gen;
    int myGen;
    std::shared_ptr<std::atomic<bool>> cancel;
    void emit(const std::string& s) const {
        if (gen->load() != myGen) return;
        mailbox->post(s);
    }
    bool cancelled() const { return cancel->load(); }
};

using ToolFn = std::function<void(const ToolCtx&, const std::vector<std::string>&)>;

struct ToolDef {
    const char* name;
    std::vector<std::pair<const char*, const char*>> inputs; // (label, default)
    ToolFn run;
};

void toolPing(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter a host name or IP address.\n");
        return;
    }
    ctx.emit("Pinging " + in[0] + " (4 probes, 1s timeout)...\n");
    PingOutcome r = pingHost(in[0], 4, 1000, ctx.cancel.get());
    if (!r.ok) {
        ctx.emit("Ping failed: " + r.error + "\n");
        return;
    }
    ctx.emit("Resolved to " + r.resolvedIp + "\n");
    for (double ms : r.times) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "  reply in %.0f ms\n", ms);
        ctx.emit(buf);
    }
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "Sent %d, received %d, lost %d. Min %.0f ms, avg %.0f ms, max %.0f ms\n",
                  r.sent, r.received, r.sent - r.received, r.minMs, r.avgMs, r.maxMs);
    ctx.emit(buf);
}

void toolTraceroute(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter a host name or IP address.\n");
        return;
    }
    ctx.emit("Tracing route to " + in[0] + " (max 30 hops)...\n");
    TraceOutcome r = traceroute(in[0], 30, 1500, ctx.cancel.get(),
                                [&ctx](const Hop& hop) {
                                    char buf[512];
                                    if (hop.timeout) {
                                        std::snprintf(buf, sizeof buf,
                                                      "%3d  * * *  request timed out\n",
                                                      hop.ttl);
                                    } else {
                                        std::snprintf(buf, sizeof buf, "%3d  %-16s %-28s %.0f ms\n",
                                                      hop.ttl, hop.ip.c_str(),
                                                      hop.hostname.c_str(), hop.ms);
                                    }
                                    ctx.emit(buf);
                                });
    if (!r.ok) {
        ctx.emit("Traceroute failed: " + r.error + "\n");
        return;
    }
    ctx.emit(r.reached ? "Destination reached.\n"
                       : "Destination not reached within 30 hops.\n");
}

void toolDns(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter a host name.\n");
        return;
    }
    std::string server = (in.size() > 1 && !in[1].empty()) ? in[1] : systemDnsServer();
    ctx.emit("Querying " + server + " for " + in[0] + " ...\n");
    DnsResult r = dnsQueryAll(in[0], server);
    if (!r.ok) {
        ctx.emit("DNS query failed: " + r.error + "\n");
        return;
    }
    std::map<uint16_t, std::vector<DnsRecord>> byType;
    for (const auto& rec : r.records) byType[rec.type].push_back(rec);
    for (const auto& [type, recs] : byType) {
        ctx.emit("\n" + dnsTypeName(type) + " (" + std::to_string(recs.size()) + "):\n");
        for (const auto& rec : recs)
            ctx.emit("  " + rec.name + "  " + std::to_string(rec.ttl) + "s  " + rec.data + "\n");
    }
}

void toolReverseDns(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter an IP address.\n");
        return;
    }
    std::string server = (in.size() > 1 && !in[1].empty()) ? in[1] : systemDnsServer();
    std::string rev = reverseDnsName(in[0]);
    if (rev.empty()) {
        ctx.emit("Invalid IP address.\n");
        return;
    }
    ctx.emit("PTR lookup for " + in[0] + " (" + rev + ") via " + server + " ...\n");
    DnsResult r = dnsQuery(rev, 12, server);
    if (!r.ok) {
        ctx.emit("Query failed: " + r.error + "\n");
        return;
    }
    if (r.records.empty()) {
        ctx.emit("No PTR record.\n");
        return;
    }
    for (const auto& rec : r.records) ctx.emit("  " + rec.data + "\n");
}

void toolTcp(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.size() < 2 || in[0].empty() || in[1].empty()) {
        ctx.emit("Enter host and port.\n");
        return;
    }
    int port = std::atoi(in[1].c_str());
    if (port <= 0 || port > 65535) {
        ctx.emit("Invalid port.\n");
        return;
    }
    ctx.emit("Testing TCP " + in[0] + ":" + in[1] + " ...\n");
    TcpTestOutcome r = tcpTest(in[0], port);
    ctx.emit(r.detail + "\n");
}

void toolHttp(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter a URL.\n");
        return;
    }
    ctx.emit("Fetching " + in[0] + " ...\n");
    HttpOutcome r = httpInspect(in[0]);
    if (!r.ok) {
        ctx.emit("HTTP inspection failed: " + r.error + "\n");
        return;
    }
    char buf[256];
    std::snprintf(buf, sizeof buf, "Status: %d   Elapsed: %lld ms\n", r.status,
                  static_cast<long long>(r.elapsedMs));
    ctx.emit(buf);
    if (!r.redirectChain.empty()) {
        ctx.emit("Redirect chain:\n");
        for (const auto& [code, loc] : r.redirectChain) {
            std::snprintf(buf, sizeof buf, "  %d -> %s\n", code, loc.c_str());
            ctx.emit(buf);
        }
    }
    ctx.emit("Final URL: " + r.finalUrl + "\n\nResponse headers:\n" + r.headers + "\n");
}

void toolTls(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter a host name.\n");
        return;
    }
    int port = (in.size() > 1 && !in[1].empty()) ? std::atoi(in[1].c_str()) : 443;
    ctx.emit("TLS handshake with " + in[0] + ":" + std::to_string(port) + " ...\n");
    CertInfo r = inspectTls(in[0], port);
    if (!r.ok) {
        ctx.emit("TLS inspection failed: " + r.error + "\n");
        return;
    }
    std::string out = "Subject:   " + r.subject + "\nIssuer:    " + r.issuer + "\nValid:     " +
                      r.notBefore + " .. " + r.notAfter + (r.expired ? "  (EXPIRED)" : "") +
                      "\nSerial:    " + r.serial + "\nSHA-1:     " + r.thumbprint +
                      "\nProtocol:  " + r.protocol + "\nCipher:    " + r.cipher +
                      "\nHash:      " + r.hashAlg + "\n";
    if (!r.sans.empty()) {
        out += "SANs:\n";
        for (const auto& s : r.sans) out += "  - " + s + "\n";
    }
    ctx.emit(out);
}

void toolConnections(const ToolCtx& ctx, const std::vector<std::string>&) {
    ctx.emit("Enumerating TCP/UDP connections...\n");
    auto conns = listConnections();
    char buf[1024];
    std::snprintf(buf, sizeof buf, "%-5s %-24s %-24s %-12s %-6s %s\n", "Proto", "Local",
                  "Remote", "State", "PID", "Process");
    ctx.emit(buf);
    for (const auto& c : conns) {
        std::snprintf(buf, sizeof buf, "%-5s %-24s %-24s %-12s %-6u %s\n",
                      c.protocol.c_str(),
                      (c.localAddr + ":" + std::to_string(c.localPort)).c_str(),
                      (c.remoteAddr + ":" + std::to_string(c.remotePort)).c_str(),
                      c.state.c_str(), c.pid, c.process.c_str());
        ctx.emit(buf);
    }
    std::snprintf(buf, sizeof buf, "%zu connection(s).\n", conns.size());
    ctx.emit(buf);
}

void toolInterfaces(const ToolCtx& ctx, const std::vector<std::string>&) {
    auto adapters = listAdapters();
    for (const auto& a : adapters) {
        std::string out = "=== " + a.name + " ===\n";
        out += "  Description: " + a.description + "\n";
        out += "  MAC:         " + a.mac + "\n";
        out += "  Status:      " + std::string(a.up ? "up" : "down") + "\n";
        char buf[128];
        std::snprintf(buf, sizeof buf, "  Speed:       %.1f Mbps\n", a.speedBps / 1e6);
        out += buf;
        std::snprintf(buf, sizeof buf, "  MTU:         %u\n", a.mtu);
        out += buf;
        for (const auto& ip : a.ipv4) out += "  IPv4:        " + ip + "\n";
        for (const auto& ip : a.ipv6) out += "  IPv6:        " + ip + "\n";
        for (const auto& ip : a.dnsServers) out += "  DNS:         " + ip + "\n";
        out += "\n";
        ctx.emit(out);
    }
}

void toolRoutes(const ToolCtx& ctx, const std::vector<std::string>&) {
    auto routes = listRoutes();
    char buf[512];
    std::snprintf(buf, sizeof buf, "%-24s %-22s %-16s %s\n", "Destination", "Next hop",
                  "Interface", "Metric");
    ctx.emit(buf);
    for (const auto& r : routes) {
        std::snprintf(buf, sizeof buf, "%-24s %-22s %-16s %u\n", r.destination.c_str(),
                      r.nextHop.c_str(), r.interfaceAddr.c_str(), r.metric);
        ctx.emit(buf);
    }
    std::snprintf(buf, sizeof buf, "%zu route(s).\n", routes.size());
    ctx.emit(buf);
}

void toolDnsCache(const ToolCtx& ctx, const std::vector<std::string>&) {
    auto cache = dnsCacheList();
    if (!cache.error.empty()) { ctx.emit("DNS cache unavailable: " + cache.error + "\n"); return; }
    const auto& entries = cache.entries;
    char buf[512];
    std::snprintf(buf, sizeof buf, "%-40s %-8s %s\n", "Name", "Type", "Data");
    ctx.emit(buf);
    for (const auto& e : entries) {
        std::snprintf(buf, sizeof buf, "%-40s %-8s %s\n", e.name.c_str(),
                      dnsTypeName(e.type).c_str(), e.data.c_str());
        ctx.emit(buf);
    }
    std::snprintf(buf, sizeof buf, "%zu cache entr%s.\n", entries.size(),
                  entries.size() == 1 ? "y" : "ies");
    ctx.emit(buf);
}

void toolSubnet(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.size() < 2 || in[0].empty() || in[1].empty()) {
        ctx.emit("Enter IP address and prefix.\n");
        return;
    }
    uint32_t ip;
    if (!parseIpv4(in[0], ip)) {
        ctx.emit("Invalid IPv4 address.\n");
        return;
    }
    int prefix = std::atoi(in[1].c_str());
    SubnetInfo si;
    if (!subnetCalc(ip, prefix, si)) {
        ctx.emit("Invalid prefix (0-32).\n");
        return;
    }
    std::string out = "IP:        " + formatIpv4(si.ip) + "/" + std::to_string(prefix) + "\n";
    out += "Network:   " + formatIpv4(si.network) + "\n";
    out += "Broadcast: " + formatIpv4(si.broadcast) + "\n";
    out += "Mask:      " + formatIpv4(si.mask) + "\n";
    out += "Wildcard:  " + formatIpv4(si.wildcard) + "\n";
    out += "First host:" + formatIpv4(si.firstHost) + "\n";
    out += "Last host: " + formatIpv4(si.lastHost) + "\n";
    out += "Hosts:     " + std::to_string(si.hostCount) + "\n";
    ctx.emit(out);
}

void toolUrlParser(const ToolCtx& ctx, const std::vector<std::string>& in) {
    if (in.empty() || in[0].empty()) {
        ctx.emit("Enter a URL.\n");
        return;
    }
    ParsedUrl u;
    if (!parseUrl(in[0], u)) {
        ctx.emit("Not a recognizable absolute URL.\n");
        return;
    }
    std::string out = "Scheme:    " + u.scheme + "\nHost:      " + u.host + "\nPort:      " +
                      (u.port.empty() ? "(default)" : u.port) + "\nPath:      " + u.path +
                      "\nQuery:     " + u.query + "\nFragment:  " + u.fragment +
                      "\nDomain:    " + domainOf(in[0]) + "\nPrivate IP:" +
                      (isPrivateIp(u.host) ? " yes" : " no") + "\n";
    ctx.emit(out);
}

void toolPublicIp(const ToolCtx& ctx, const std::vector<std::string>&) {
    ctx.emit("Looking up public IP via api.ipify.org ...\n");
    PublicIpOutcome r = publicIpLookup();
    if (!r.ok) {
        ctx.emit("Lookup failed: " + r.error + "\n");
        return;
    }
    ctx.emit("Public IP: " + r.ip + "\n");
}

const std::vector<ToolDef>& tools() {
    static const std::vector<ToolDef> kTools = {
        {"Ping", {{"Host", "8.8.8.8"}}, toolPing},
        {"Traceroute", {{"Host", "8.8.8.8"}}, toolTraceroute},
        {"DNS Lookup", {{"Host", "example.com"}, {"DNS server (empty = system)", ""}}, toolDns},
        {"Reverse DNS", {{"IP address", "8.8.8.8"}, {"DNS server (empty = system)", ""}},
         toolReverseDns},
        {"TCP Test", {{"Host", "example.com"}, {"Port", "443"}}, toolTcp},
        {"HTTP Inspector", {{"URL", "https://example.com"}}, toolHttp},
        {"TLS Viewer", {{"Host", "example.com"}, {"Port", "443"}}, toolTls},
        {"Connections", {}, toolConnections},
        {"Interfaces", {}, toolInterfaces},
        {"Routing Table", {}, toolRoutes},
        {"DNS Cache", {}, toolDnsCache},
        {"Subnet Calculator", {{"IP address", "192.168.1.10"}, {"Prefix (0-32)", "24"}}, toolSubnet},
        {"URL Parser", {{"URL", "https://example.com/path?q=1"}}, toolUrlParser},
        {"Public IP", {}, toolPublicIp},
    };
    return kTools;
}

} // namespace

NetworkPanel::~NetworkPanel() {
    cancel_->store(true);
    gen_->fetch_add(1);
    mailbox_->close();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
}

void NetworkPanel::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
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
    toolList_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                WS_CHILD | WS_VISIBLE | LBS_NOTIFY | WS_VSCROLL, 0, 0, 10, 10,
                                hwnd_, nullptr, hInst, nullptr);
    SendMessageW(toolList_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    for (const auto& t : tools())
        SendMessageW(toolList_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(win::toWide(t.name).c_str()));

    for (int i = 0; i < 3; ++i) {
        inLabel_[i] = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0,
                                      10, 10, hwnd_, nullptr, hInst, nullptr);
        SendMessageW(inLabel_[i], WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
        inEdit_[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_,
                                     nullptr, hInst, nullptr);
        SendMessageW(inEdit_[i], WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    }
    btnRun_ = CreateWindowExW(0, L"BUTTON", L"Run", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0,
                              10, 10, hwnd_,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_RUN)), hInst,
                              nullptr);
    btnStop_ = CreateWindowExW(0, L"BUTTON", L"Stop", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0,
                               0, 10, 10, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STOP)), hInst,
                               nullptr);
    SendMessageW(btnRun_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    SendMessageW(btnStop_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    out_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                               ES_READONLY,
                           0, 0, 10, 10, hwnd_, nullptr, hInst, nullptr);
    SendMessageW(out_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontMono()), TRUE);

    SendMessageW(toolList_, LB_SETCURSEL, 0, 0);
    onToolSelected(0);
    layout();
}

int NetworkPanel::toolCount() { return static_cast<int>(tools().size()); }
const char* NetworkPanel::toolName(int index) {
    return index >= 0 && index < toolCount() ? tools()[index].name : "Network Tool";
}
void NetworkPanel::selectTool(int index) {
    if (index < 0 || index >= toolCount() || !toolList_) return;
    SendMessageW(toolList_, LB_SETCURSEL, index, 0);
    onToolSelected(index);
}

void NetworkPanel::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void NetworkPanel::refresh() {
    // Nothing to refresh; tools are on-demand.
}

void NetworkPanel::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int listW = 128;
    MoveWindow(toolList_, 8, 8, listW, h - 16, TRUE);
    int rx = 8 + listW + 8;
    int rw = w - rx - 8;
    int rowH = 24;
    for (int i = 0; i < 3; ++i) {
        int y = 8 + i * rowH;
        MoveWindow(inLabel_[i], rx, y + 3, 150, 18, TRUE);
        MoveWindow(inEdit_[i], rx + 154, y, rw - 154, 22, TRUE);
    }
    int btnY = 8 + 3 * rowH + 4;
    MoveWindow(btnRun_, rx, btnY, 70, 26, TRUE);
    MoveWindow(btnStop_, rx + 76, btnY, 70, 26, TRUE);
    MoveWindow(out_, rx, btnY + 34, rw, h - (btnY + 34) - 8, TRUE);
}

void NetworkPanel::onToolSelected(int index) {
    if (index < 0 || index >= static_cast<int>(tools().size())) return;
    currentTool_ = index;
    stopTool();
    const ToolDef& t = tools()[index];
    for (int i = 0; i < 3; ++i) {
        if (i < static_cast<int>(t.inputs.size())) {
            ShowWindow(inLabel_[i], SW_SHOW);
            ShowWindow(inEdit_[i], SW_SHOW);
            SetWindowTextW(inLabel_[i], win::toWide(t.inputs[i].first).c_str());
            SetWindowTextW(inEdit_[i], win::toWide(t.inputs[i].second).c_str());
        } else {
            ShowWindow(inLabel_[i], SW_HIDE);
            ShowWindow(inEdit_[i], SW_HIDE);
        }
    }
    SetWindowTextW(out_, L"");
    appendText("Select Run to execute. All tests are user-initiated.\n");
}

void NetworkPanel::runTool() {
    if (currentTool_ < 0) return;
    stopTool();
    const ToolDef& t = tools()[currentTool_];
    std::vector<std::string> inputs;
    for (size_t i = 0; i < t.inputs.size(); ++i) {
        int n = GetWindowTextLengthW(inEdit_[i]);
        std::wstring s(static_cast<size_t>(n), L'\0');
        GetWindowTextW(inEdit_[i], s.data(), n + 1);
        inputs.push_back(win::toUtf8(s));
    }
    SetWindowTextW(out_, L"");
    cancel_ = std::make_shared<std::atomic<bool>>(false);
    int myGen = gen_->fetch_add(1) + 1;
    ToolCtx ctx{mailbox_, gen_, myGen, cancel_};
    ToolFn fn = t.run;
    workers_.emplace_back([ctx, fn, inputs]() { fn(ctx, inputs); });
}

void NetworkPanel::stopTool() {
    cancel_->store(true);
    gen_->fetch_add(1);
}

void NetworkPanel::appendText(const std::string& s) {
    std::wstring w = win::toWide(s);
    int len = GetWindowTextLengthW(out_);
    SendMessageW(out_, EM_SETSEL, len, len);
    SendMessageW(out_, EM_REPLACESEL, 0, reinterpret_cast<LPARAM>(w.c_str()));
}

LRESULT CALLBACK NetworkPanel::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    NetworkPanel* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<NetworkPanel*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<NetworkPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT NetworkPanel::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, bgBrush_);
            return 1;
        }
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == out_ || reinterpret_cast<HWND>(lp) == toolList_) {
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
            int code = HIWORD(wp);
            if (reinterpret_cast<HWND>(lp) == toolList_ && code == LBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(toolList_, LB_GETCURSEL, 0, 0));
                onToolSelected(sel);
            } else if (id == IDC_RUN) {
                runTool();
            } else if (id == IDC_STOP) {
                stopTool();
            }
            return 0;
        }
        case WM_ASYNC_TEXT: {
            for (const auto& text : mailbox_->take()) appendText(text);
            return 0;
        }
        case WM_DESTROY:
            mailbox_->close();
            stopTool();
            if (bgBrush_) DeleteObject(bgBrush_);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace aegis
