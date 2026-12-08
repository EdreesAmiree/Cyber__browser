#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace aegis {

// IPv4 addresses are stored host-order (e.g. 192.168.0.1 == 0xC0A80001).

bool parseIpv4(const std::string& s, uint32_t& out);
bool parseIpv6(const std::string& s, std::array<uint8_t, 16>& out);
bool parseIp(const std::string& s, bool& isV6, uint32_t& v4, std::array<uint8_t, 16>& v6);
std::string formatIpv4(uint32_t ip);
std::string formatIpv6(const std::array<uint8_t, 16>& ip);
std::string formatIp(bool isV6, uint32_t v4, const std::array<uint8_t, 16>& v6);

bool isPrivateV4(uint32_t ip);    // RFC1918 + CGNAT 100.64/10
bool isLoopbackV4(uint32_t ip);   // 127/8
bool isLinkLocalV4(uint32_t ip);  // 169.254/16
bool isMulticastV4(uint32_t ip);  // 224/4
bool isReservedV4(uint32_t ip);   // 240/4 (incl. broadcast)
bool isPrivateV6(const std::array<uint8_t, 16>& ip);   // fc00::/7
bool isLoopbackV6(const std::array<uint8_t, 16>& ip);  // ::1
bool isLinkLocalV6(const std::array<uint8_t, 16>& ip); // fe80::/10

struct SubnetInfo {
    uint32_t ip = 0;
    uint32_t network = 0;
    uint32_t broadcast = 0;
    uint32_t mask = 0;
    uint32_t wildcard = 0;
    uint32_t firstHost = 0;
    uint32_t lastHost = 0;
    uint64_t hostCount = 0; // usable host addresses
    int prefix = 0;
};

bool subnetCalc(uint32_t ip, int prefix, SubnetInfo& out);
int prefixFromMask(uint32_t mask); // -1 if not a contiguous netmask
uint32_t maskFromPrefix(int prefix);
bool cidrContains(uint32_t network, int prefix, uint32_t ip);

} // namespace aegis
