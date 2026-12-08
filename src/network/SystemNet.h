#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace aegis {

struct ConnectionInfo {
    std::string protocol; // TCP / UDP
    std::string localAddr;
    int localPort = 0;
    std::string remoteAddr;
    int remotePort = 0;
    std::string state;
    uint32_t pid = 0;
    std::string process;
};

// Current TCP/UDP connections from the Windows networking APIs.
std::vector<ConnectionInfo> listConnections();

struct AdapterInfo {
    std::string name;
    std::string description;
    std::string mac;
    std::vector<std::string> ipv4;
    std::vector<std::string> ipv6;
    std::vector<std::string> dnsServers;
    uint64_t speedBps = 0;
    uint32_t mtu = 0;
    bool up = false;
};

std::vector<AdapterInfo> listAdapters();

struct RouteInfo {
    std::string destination; // IP/prefix
    std::string nextHop;
    std::string interfaceAddr;
    uint32_t metric = 0;
};

std::vector<RouteInfo> listRoutes();

struct DnsCacheEntry {
    std::string name;
    uint16_t type = 0;
    std::string data;
};

// Windows DNS client cache entries.
struct DnsCacheResult {
    std::vector<DnsCacheEntry> entries;
    std::string error;
};
DnsCacheResult dnsCacheList();

// First DNS server of the default adapter, or "1.1.1.1" as a fallback.
std::string systemDnsServer();

} // namespace aegis
