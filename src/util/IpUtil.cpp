#include "IpUtil.h"

#include <cctype>
#include <cstdio>
#include <vector>

namespace aegis {

bool parseIpv4(const std::string& s, uint32_t& out) {
    uint32_t parts[4] = {0, 0, 0, 0};
    size_t i = 0, n = s.size();
    int part = 0;
    if (n == 0) return false;
    while (i < n) {
        if (part >= 4) return false;
        uint32_t val = 0;
        int digits = 0;
        while (i < n && std::isdigit(static_cast<unsigned char>(s[i]))) {
            val = val * 10 + static_cast<uint32_t>(s[i] - '0');
            if (val > 255) return false;
            ++i;
            ++digits;
        }
        if (digits == 0 || digits > 3) return false;
        parts[part++] = val;
        if (i < n) {
            if (s[i] != '.') return false;
            ++i;
            if (i >= n) return false; // trailing dot
        }
    }
    if (part != 4) return false;
    out = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
    return true;
}

std::string formatIpv4(uint32_t ip) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%u.%u.%u.%u",
                  (ip >> 24) & 0xFF, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
    return buf;
}

bool parseIpv6(const std::string& s, std::array<uint8_t, 16>& out) {
    out.fill(0);
    if (s.empty()) return false;
    size_t dc = s.find("::");
    bool hasDc = (dc != std::string::npos);
    if (hasDc && s.find("::", dc + 2) != std::string::npos) return false;
    std::string head = hasDc ? s.substr(0, dc) : s;
    std::string tail = hasDc ? s.substr(dc + 2) : "";

    auto parsePart = [](const std::string& part, std::vector<uint16_t>& groups) -> bool {
        groups.clear();
        if (part.empty()) return true;
        size_t start = 0;
        while (start <= part.size()) {
            size_t colon = part.find(':', start);
            std::string tok = part.substr(
                start, colon == std::string::npos ? std::string::npos : colon - start);
            if (tok.empty()) return false;
            if (tok.find('.') != std::string::npos) {
                uint32_t v4;
                if (!parseIpv4(tok, v4)) return false;
                groups.push_back(static_cast<uint16_t>((v4 >> 16) & 0xFFFF));
                groups.push_back(static_cast<uint16_t>(v4 & 0xFFFF));
            } else {
                if (tok.size() > 4) return false;
                uint32_t v = 0;
                for (char c : tok) {
                    v <<= 4;
                    if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
                    else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
                    else return false;
                }
                groups.push_back(static_cast<uint16_t>(v));
            }
            if (colon == std::string::npos) break;
            start = colon + 1;
            if (start > part.size()) return false;
        }
        return true;
    };

    std::vector<uint16_t> hg, tg;
    if (!parsePart(head, hg) || !parsePart(tail, tg)) return false;
    size_t total = hg.size() + tg.size();
    if (!hasDc) {
        if (total != 8) return false;
    } else {
        if (total > 7) return false; // "::" must compress at least one group
    }
    uint16_t groups[8] = {0};
    size_t idx = 0;
    for (uint16_t g : hg) groups[idx++] = g;
    idx = 8 - tg.size();
    for (uint16_t g : tg) groups[idx++] = g;
    for (int i = 0; i < 8; ++i) {
        out[2 * i] = static_cast<uint8_t>(groups[i] >> 8);
        out[2 * i + 1] = static_cast<uint8_t>(groups[i] & 0xFF);
    }
    return true;
}

std::string formatIpv6(const std::array<uint8_t, 16>& ip) {
    uint16_t g[8];
    for (int i = 0; i < 8; ++i)
        g[i] = static_cast<uint16_t>((ip[2 * i] << 8) | ip[2 * i + 1]);
    // Longest run of zero groups (length >= 2) for "::" compression.
    int bestStart = -1, bestLen = 0, curStart = -1, curLen = 0;
    for (int i = 0; i < 8; ++i) {
        if (g[i] == 0) {
            if (curStart < 0) { curStart = i; curLen = 1; } else { ++curLen; }
        } else {
            if (curLen > bestLen) { bestLen = curLen; bestStart = curStart; }
            curStart = -1;
            curLen = 0;
        }
    }
    if (curLen > bestLen) { bestLen = curLen; bestStart = curStart; }
    if (bestLen < 2) bestStart = -1;

    std::string out;
    bool needColon = false;
    for (int i = 0; i < 8;) {
        if (i == bestStart) {
            out += "::";
            i += bestLen;
            needColon = false;
            continue;
        }
        if (needColon) out += ':';
        char buf[8];
        std::snprintf(buf, sizeof buf, "%x", g[i]);
        out += buf;
        needColon = true;
        ++i;
    }
    if (out.empty()) out = "::";
    return out;
}

bool parseIp(const std::string& s, bool& isV6, uint32_t& v4, std::array<uint8_t, 16>& v6) {
    if (parseIpv4(s, v4)) { isV6 = false; return true; }
    if (parseIpv6(s, v6)) { isV6 = true; return true; }
    return false;
}

std::string formatIp(bool isV6, uint32_t v4, const std::array<uint8_t, 16>& v6) {
    return isV6 ? formatIpv6(v6) : formatIpv4(v4);
}

bool isPrivateV4(uint32_t ip) {
    uint32_t a = ip >> 24;
    if (a == 10) return true;                                   // 10/8
    if (a == 172 && ((ip >> 16) & 0xFF) >= 16 && ((ip >> 16) & 0xFF) <= 31) // 172.16/12
        return true;
    if (a == 192 && ((ip >> 16) & 0xFF) == 168) return true;    // 192.168/16
    if (a == 100 && ((ip >> 22) & 0x3F) >= 16 && ((ip >> 22) & 0x3F) <= 63) // 100.64/10 CGNAT
        return true;
    return false;
}

bool isLoopbackV4(uint32_t ip) { return (ip >> 24) == 127; }
bool isLinkLocalV4(uint32_t ip) { return (ip >> 16) == 0xA9FE; }
bool isMulticastV4(uint32_t ip) { return ((ip >> 28) & 0xF) == 0xE; }
bool isReservedV4(uint32_t ip) { return ((ip >> 28) & 0xF) == 0xF; }

bool isPrivateV6(const std::array<uint8_t, 16>& ip) { return (ip[0] & 0xFE) == 0xFC; }
bool isLoopbackV6(const std::array<uint8_t, 16>& ip) {
    for (int i = 0; i < 15; ++i) if (ip[i] != 0) return false;
    return ip[15] == 1;
}
bool isLinkLocalV6(const std::array<uint8_t, 16>& ip) {
    return ip[0] == 0xFE && (ip[1] & 0xC0) == 0x80;
}

uint32_t maskFromPrefix(int prefix) {
    if (prefix <= 0) return 0;
    if (prefix >= 32) return 0xFFFFFFFFu;
    return 0xFFFFFFFFu << (32 - prefix);
}

int prefixFromMask(uint32_t mask) {
    int count = 0;
    bool seenZero = false;
    for (int i = 31; i >= 0; --i) {
        if (mask & (1u << i)) {
            if (seenZero) return -1;
            ++count;
        } else {
            seenZero = true;
        }
    }
    return count;
}

bool subnetCalc(uint32_t ip, int prefix, SubnetInfo& out) {
    if (prefix < 0 || prefix > 32) return false;
    out.ip = ip;
    out.prefix = prefix;
    out.mask = maskFromPrefix(prefix);
    out.wildcard = ~out.mask;
    out.network = ip & out.mask;
    out.broadcast = out.network | out.wildcard;
    uint64_t total = 1ull << (32 - prefix);
    if (prefix == 32) {
        out.firstHost = out.lastHost = ip;
        out.hostCount = 1;
    } else if (prefix == 31) {
        out.firstHost = out.network;
        out.lastHost = out.broadcast;
        out.hostCount = 2;
    } else {
        out.firstHost = out.network + 1;
        out.lastHost = out.broadcast - 1;
        out.hostCount = total - 2;
    }
    return true;
}

bool cidrContains(uint32_t network, int prefix, uint32_t ip) {
    uint32_t mask = maskFromPrefix(prefix);
    return (ip & mask) == (network & mask);
}

} // namespace aegis
