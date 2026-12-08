#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace aegis {

struct PingOutcome {
    bool ok = false;
    std::string error;
    std::string resolvedIp;
    int sent = 0, received = 0;
    double minMs = 0, avgMs = 0, maxMs = 0;
    std::vector<double> times;
};

// ICMP echo (IPv4 and IPv6). User-initiated; honors the cancel flag between
// probes.
PingOutcome pingHost(const std::string& host, int count = 4, int timeoutMs = 1000,
                     std::atomic<bool>* cancel = nullptr);

struct Hop {
    int ttl = 0;
    std::string ip;
    std::string hostname;
    double ms = -1;
    bool timeout = true;
};

struct TraceOutcome {
    bool ok = false;
    std::string error;
    std::string targetIp;
    std::vector<Hop> hops;
    bool reached = false;
};

// ICMP traceroute (IPv4). onHop is invoked on the worker thread for each hop
// so the UI can stream results. IPv6 traceroute is not supported by this
// build (the ICMPv6 reply format does not expose the responder address
// through the Win32 ICMP API); ping and DNS support IPv6.
TraceOutcome traceroute(const std::string& host, int maxHops = 30, int timeoutMs = 1500,
                        std::atomic<bool>* cancel = nullptr,
                        std::function<void(const Hop&)> onHop = nullptr);

struct TcpTestOutcome {
    bool ok = false;
    std::string detail;
};

TcpTestOutcome tcpTest(const std::string& host, int port, int timeoutMs = 3000);

struct HttpOutcome {
    bool ok = false;
    std::string error;
    int status = 0;
    std::string finalUrl;
    std::vector<std::pair<int, std::string>> redirectChain; // (status, Location)
    std::string headers;                                    // raw final response headers
    int64_t elapsedMs = 0;
};

// HTTP/HTTPS GET with manual redirect handling (WinHTTP). Shows the real
// status, headers and redirect chain. TLS is validated by the OS.
HttpOutcome httpInspect(const std::string& url, int timeoutMs = 10000);

struct PublicIpOutcome {
    bool ok = false;
    std::string ip;
    std::string error;
};

// Optional, user-initiated public IP lookup via an external service.
PublicIpOutcome publicIpLookup(const std::string& serviceUrl = "https://api.ipify.org");

} // namespace aegis
