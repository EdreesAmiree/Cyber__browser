#include "NetTools.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include "../util/IpUtil.h"
#include "../util/UrlParser.h"
#include "../util/WinUtil.h"

namespace aegis {
namespace {

std::string resolveRedirect(const std::string& base, const std::string& location) {
    if (location.rfind("http://", 0) == 0 || location.rfind("https://", 0) == 0)
        return location;
    ParsedUrl u;
    if (!parseUrl(base, u)) return location;
    std::string origin = u.scheme + "://" + u.host;
    if (!u.port.empty()) origin += ":" + u.port;
    if (!location.empty() && location[0] == '/') return origin + location;
    std::string dir = "/";
    size_t slash = u.path.rfind('/');
    if (slash != std::string::npos) dir = u.path.substr(0, slash + 1);
    return origin + dir + location;
}

} // namespace

PingOutcome pingHost(const std::string& host, int count, int timeoutMs,
                     std::atomic<bool>* cancel) {
    PingOutcome out;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* ai = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &ai) != 0 || !ai) {
        out.error = "cannot resolve " + host;
        return out;
    }
    bool isV6 = (ai->ai_family == AF_INET6);
    uint32_t targetV4 = 0;
    sockaddr_in6 targetSockV6{};
    std::array<uint8_t, 16> targetV6{};
    if (isV6) {
        targetSockV6 = *reinterpret_cast<sockaddr_in6*>(ai->ai_addr);
        std::memcpy(targetV6.data(),
                    &reinterpret_cast<sockaddr_in6*>(ai->ai_addr)->sin6_addr, 16);
    } else {
        targetV4 = ntohl(reinterpret_cast<sockaddr_in*>(ai->ai_addr)->sin_addr.s_addr);
    }
    out.resolvedIp = isV6 ? formatIpv6(targetV6) : formatIpv4(targetV4);
    freeaddrinfo(ai);

    HANDLE h = isV6 ? Icmp6CreateFile() : IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) {
        out.error = "IcmpCreateFile failed: " + win::lastErrorString(GetLastError());
        return out;
    }
    char data[] = "AEGIS ping payload 0123456789";
    int dataLen = static_cast<int>(std::strlen(data));
    std::vector<uint8_t> reply(std::max(sizeof(ICMP_ECHO_REPLY), sizeof(ICMPV6_ECHO_REPLY)) + dataLen + 256);
    double sum = 0;
    for (int i = 0; i < count; ++i) {
        if (cancel && cancel->load()) break;
        DWORD n = 0;
        if (isV6) {
            sockaddr_in6 source{};
            source.sin6_family = AF_INET6;
            n = Icmp6SendEcho2(h, nullptr, nullptr, nullptr, &source, &targetSockV6, data,
                               static_cast<WORD>(dataLen), nullptr, reply.data(),
                               static_cast<DWORD>(reply.size()), static_cast<DWORD>(timeoutMs));
        } else {
            n = IcmpSendEcho2(h, nullptr, nullptr, nullptr, htonl(targetV4), data,
                              static_cast<WORD>(dataLen), nullptr, reply.data(),
                              static_cast<DWORD>(reply.size()), static_cast<DWORD>(timeoutMs));
        }
        out.sent++;
        if (n > 0) {
            const auto* v4reply = reinterpret_cast<const ICMP_ECHO_REPLY*>(reply.data());
            const auto* v6reply = reinterpret_cast<const ICMPV6_ECHO_REPLY*>(reply.data());
            const ULONG status = isV6 ? v6reply->Status : v4reply->Status;
            if (status != IP_SUCCESS) continue;
            double ms = static_cast<double>(isV6 ? v6reply->RoundTripTime : v4reply->RoundTripTime);
            if (out.received == 0) {
                out.minMs = out.maxMs = ms;
            } else {
                out.minMs = std::min(out.minMs, ms);
                out.maxMs = std::max(out.maxMs, ms);
            }
            out.times.push_back(ms);
            sum += ms;
            out.received++;
        }
    }
    IcmpCloseHandle(h);
    if (out.received > 0) {
        out.avgMs = sum / out.received;
        out.ok = true;
    } else {
        out.error = "no replies from " + out.resolvedIp;
    }
    return out;
}

TraceOutcome traceroute(const std::string& host, int maxHops, int timeoutMs,
                        std::atomic<bool>* cancel, std::function<void(const Hop&)> onHop) {
    TraceOutcome out;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* ai = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &ai) != 0 || !ai) {
        out.error = "cannot resolve " + host;
        return out;
    }
    addrinfo* chosen = nullptr;
    for (addrinfo* rp = ai; rp; rp = rp->ai_next)
        if (rp->ai_family == AF_INET) {
            chosen = rp;
            break;
        }
    if (!chosen) {
        freeaddrinfo(ai);
        out.error = "IPv6 traceroute is not supported by this build; use an IPv4 address";
        return out;
    }
    uint32_t targetV4 = ntohl(reinterpret_cast<sockaddr_in*>(chosen->ai_addr)->sin_addr.s_addr);
    out.targetIp = formatIpv4(targetV4);
    freeaddrinfo(ai);

    HANDLE h = IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) {
        out.error = "IcmpCreateFile failed: " + win::lastErrorString(GetLastError());
        return out;
    }
    char data[] = "AEGIS traceroute";
    int dataLen = static_cast<int>(std::strlen(data));
    std::vector<uint8_t> reply(sizeof(ICMP_ECHO_REPLY) + dataLen + 8);
    for (int ttl = 1; ttl <= maxHops; ++ttl) {
        if (cancel && cancel->load()) break;
        Hop hop;
        hop.ttl = ttl;
        IP_OPTION_INFORMATION opt{};
        opt.Ttl = static_cast<UCHAR>(ttl);
        DWORD n = IcmpSendEcho2(h, nullptr, nullptr, nullptr, htonl(targetV4), data, static_cast<WORD>(dataLen), &opt,
                                reply.data(), static_cast<DWORD>(reply.size()),
                                static_cast<DWORD>(timeoutMs));
        if (n > 0) {
            auto* r = reinterpret_cast<ICMP_ECHO_REPLY*>(reply.data());
            hop.timeout = false;
            hop.ms = static_cast<double>(r->RoundTripTime);
            hop.ip = formatIpv4(ntohl(r->Address));
            sockaddr_in sin{};
            sin.sin_family = AF_INET;
            sin.sin_addr.s_addr = r->Address;
            char name[NI_MAXHOST];
            if (getnameinfo(reinterpret_cast<sockaddr*>(&sin), sizeof sin, name, sizeof name,
                            nullptr, 0, 0) == 0)
                hop.hostname = name;
            if (hop.ip == out.targetIp) out.reached = true;
        }
        out.hops.push_back(hop);
        if (onHop) onHop(hop);
        if (out.reached) break;
    }
    IcmpCloseHandle(h);
    out.ok = true;
    return out;
}

TcpTestOutcome tcpTest(const std::string& host, int port, int timeoutMs) {
    TcpTestOutcome out;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* ai = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &ai) != 0 || !ai) {
        out.detail = "cannot resolve " + host;
        return out;
    }
    for (addrinfo* rp = ai; rp; rp = rp->ai_next) {
        SOCKET s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long mode = 1;
        ioctlsocket(s, FIONBIO, &mode);
        connect(s, rp->ai_addr, static_cast<int>(rp->ai_addrlen));
        fd_set wf;
        FD_ZERO(&wf);
        FD_SET(s, &wf);
        timeval tv{};
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        int sel = select(0, nullptr, &wf, nullptr, &tv);
        int err = 0, elen = sizeof err;
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &elen);
        closesocket(s);
        if (sel > 0 && err == 0) {
            out.ok = true;
            out.detail = "connected to " + host + ":" + std::to_string(port);
            freeaddrinfo(ai);
            return out;
        }
        out.detail = "connection failed to " + host + ":" + std::to_string(port) +
                     (err == 0 ? " (timeout)" : " (error " + std::to_string(err) + ")");
    }
    freeaddrinfo(ai);
    return out;
}

HttpOutcome httpInspect(const std::string& url, int timeoutMs) {
    HttpOutcome out;
    auto t0 = std::chrono::steady_clock::now();
    ParsedUrl u;
    if (!parseUrl(url, u) || u.host.empty()) {
        out.error = "invalid URL";
        return out;
    }
    if (u.scheme != "http" && u.scheme != "https") {
        out.error = "only http/https supported";
        return out;
    }
    std::string current = url;
    HINTERNET hSession = WinHttpOpen(L"AEGIS/1.0 (network tools)",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        out.error = "WinHttpOpen failed: " + win::lastErrorString(GetLastError());
        return out;
    }
    for (int hop = 0; hop <= 10; ++hop) {
        ParsedUrl cu;
        if (!parseUrl(current, cu) || cu.host.empty()) {
            out.error = "invalid redirect URL";
            break;
        }
        bool ch = (cu.scheme == "https");
        int cport = cu.port.empty() ? (ch ? 443 : 80) : std::stoi(cu.port);
        std::wstring hostW = win::toWide(cu.host);
        std::string path = cu.path.empty() ? "/" : cu.path;
        if (!cu.query.empty()) path += "?" + cu.query;
        HINTERNET hConnect = WinHttpConnect(hSession, hostW.c_str(),
                                            static_cast<INTERNET_PORT>(cport), 0);
        if (!hConnect) {
            out.error = "WinHttpConnect failed: " + win::lastErrorString(GetLastError());
            break;
        }
        HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", win::toWide(path).c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            ch ? WINHTTP_FLAG_SECURE : 0);
        if (!hReq) {
            WinHttpCloseHandle(hConnect);
            out.error = "WinHttpOpenRequest failed: " + win::lastErrorString(GetLastError());
            break;
        }
        DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy,
                              sizeof redirectPolicy)) {
            out.error = "Could not disable automatic redirects: " + win::lastErrorString(GetLastError());
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConnect);
            break;
        }
        WinHttpSetTimeouts(hReq, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
        bool okReq = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                                        0, 0) &&
                     WinHttpReceiveResponse(hReq, nullptr);
        if (!okReq) {
            out.error = "request failed: " + win::lastErrorString(GetLastError());
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConnect);
            break;
        }
        DWORD status = 0, sz = sizeof status;
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
        DWORD hsz = 0;
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_RAW_HEADERS_CRLF, nullptr, nullptr, &hsz, WINHTTP_NO_HEADER_INDEX);
        std::string headers;
        if (hsz > 0) {
            std::vector<wchar_t> hb(hsz / sizeof(wchar_t) + 1);
            DWORD hsz2 = hsz;
            if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_RAW_HEADERS_CRLF, nullptr, hb.data(),
                                    &hsz2, WINHTTP_NO_HEADER_INDEX))
                headers = win::toUtf8(std::wstring(hb.data()));
        }
        std::string location;
        DWORD lsz = 0;
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_LOCATION, nullptr, nullptr, &lsz, WINHTTP_NO_HEADER_INDEX);
        if (lsz > 0) {
            std::vector<wchar_t> lb(lsz / sizeof(wchar_t) + 1);
            DWORD lsz2 = lsz;
            if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_LOCATION, nullptr, lb.data(), &lsz2, WINHTTP_NO_HEADER_INDEX))
                location = win::toUtf8(std::wstring(lb.data()));
        }
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        out.status = static_cast<int>(status);
        out.headers = headers;
        out.finalUrl = current;
        if ((status == 301 || status == 302 || status == 303 || status == 307 ||
             status == 308) &&
            !location.empty()) {
            out.redirectChain.push_back({static_cast<int>(status), location});
            current = resolveRedirect(current, location);
            continue;
        }
        out.ok = true;
        break;
    }
    WinHttpCloseHandle(hSession);
    out.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    return out;
}

PublicIpOutcome publicIpLookup(const std::string& serviceUrl) {
    PublicIpOutcome out;
    ParsedUrl u;
    if (!parseUrl(serviceUrl, u) || u.host.empty()) {
        out.error = "invalid service URL";
        return out;
    }
    bool https = (u.scheme == "https");
    int port = u.port.empty() ? (https ? 443 : 80) : std::stoi(u.port);
    HINTERNET hSession = WinHttpOpen(L"AEGIS/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        out.error = "WinHttpOpen failed";
        return out;
    }
    HINTERNET hConnect = WinHttpConnect(hSession, win::toWide(u.host).c_str(),
                                        static_cast<INTERNET_PORT>(port), 0);
    HINTERNET hReq = nullptr;
    if (hConnect) {
        hReq = WinHttpOpenRequest(hConnect, L"GET",
                                  win::toWide(u.path.empty() ? "/" : u.path).c_str(), nullptr,
                                  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                  https ? WINHTTP_FLAG_SECURE : 0);
    }
    std::string body;
    if (hReq && WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                                   0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            std::vector<char> buf(avail);
            DWORD got = 0;
            if (!WinHttpReadData(hReq, buf.data(), avail, &got)) break;
            body.append(buf.data(), got);
        }
    }
    if (hReq) WinHttpCloseHandle(hReq);
    if (hConnect) WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    body = trim(body);
    if (isIpAddress(body)) {
        out.ok = true;
        out.ip = body;
    } else {
        out.error = "unexpected response from " + serviceUrl;
    }
    return out;
}

} // namespace aegis
