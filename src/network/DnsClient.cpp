#include "DnsClient.h"

#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <random>
#endif

#include "../util/IpUtil.h"

namespace aegis {
namespace {

uint16_t rd16(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}
uint32_t rd32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

// Reads a (possibly compressed) domain name at *off, advancing *off past the
// name in the original stream (i.e. past the compression pointer, if any).
bool readName(const uint8_t* data, size_t len, size_t& off, std::string& out) {
    out.clear();
    size_t jumped = 0;
    bool didJump = false;
    int jumps = 0;
    while (true) {
        if (off >= len) return false;
        uint8_t l = data[off];
        if (l == 0) {
            ++off;
            break;
        }
        if ((l & 0xC0) == 0xC0) {
            if (off + 1 >= len) return false;
            size_t ptr = (static_cast<size_t>(l & 0x3F) << 8) | data[off + 1];
            if (ptr >= len) return false;
            if (!didJump) {
                jumped = off + 2;
                didJump = true;
            }
            off = ptr;
            if (++jumps > 16) return false; // compression loop protection
            continue;
        }
        if ((l & 0xC0) != 0) return false; // reserved label types
        if (off + 1 + l > len) return false;
        if (!out.empty()) out += '.';
        out.append(reinterpret_cast<const char*>(data + off + 1), l);
        off += 1 + l;
    }
    if (didJump) off = jumped;
    return true;
}

std::string formatRdata(const uint8_t* rdata, size_t rdlen, size_t rdataOff, uint16_t type,
                        const uint8_t* msg, size_t msgLen) {
    switch (type) {
        case 1: // A
            if (rdlen == 4) return formatIpv4(rd32(rdata));
            break;
        case 28: // AAAA
            if (rdlen == 16) {
                std::array<uint8_t, 16> a;
                std::memcpy(a.data(), rdata, 16);
                return formatIpv6(a);
            }
            break;
        case 2:  // NS
        case 5:  // CNAME
        case 12: { // PTR
            size_t o = rdataOff;
            std::string n;
            if (readName(msg, msgLen, o, n)) return n;
            break;
        }
        case 15: // MX
            if (rdlen >= 3) {
                size_t o = rdataOff + 2;
                std::string n;
                if (readName(msg, msgLen, o, n))
                    return std::to_string(rd16(rdata)) + " " + n;
            }
            break;
        case 6: { // SOA
            size_t o = rdataOff;
            std::string m, r;
            if (readName(msg, msgLen, o, m) && readName(msg, msgLen, o, r) && o + 20 <= msgLen) {
                char buf[512];
                std::snprintf(buf, sizeof buf, "%s %s %u %u %u %u %u", m.c_str(), r.c_str(),
                              rd32(msg + o), rd32(msg + o + 4), rd32(msg + o + 8),
                              rd32(msg + o + 12), rd32(msg + o + 16));
                return buf;
            }
            break;
        }
        case 16: { // TXT: one or more length-prefixed character-strings
            std::string out;
            size_t o = 0;
            while (o < rdlen) {
                uint8_t l = rdata[o++];
                if (o + l > rdlen) break;
                if (!out.empty()) out += ' ';
                out += '"';
                out.append(reinterpret_cast<const char*>(rdata + o), l);
                out += '"';
                o += l;
            }
            return out;
        }
        case 33: // SRV
            if (rdlen >= 7) {
                size_t o = rdataOff + 6;
                std::string t;
                if (readName(msg, msgLen, o, t)) {
                    char buf[512];
                    std::snprintf(buf, sizeof buf, "%u %u %u %s", rd16(rdata), rd16(rdata + 2),
                                  rd16(rdata + 4), t.c_str());
                    return buf;
                }
            }
            break;
        default:
            break;
    }
    std::string out;
    char buf[4];
    size_t n = rdlen < 32 ? rdlen : 32;
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(buf, sizeof buf, "%02x", rdata[i]);
        out += buf;
    }
    if (rdlen > 32) out += "...";
    return out;
}

} // namespace

bool parseDnsMessage(const uint8_t* data, size_t len, DnsResult& out) {
    out = DnsResult{};
    if (len < 12) {
        out.error = "message too short";
        return false;
    }
    uint16_t flags = rd16(data + 2);
    uint16_t qd = rd16(data + 4), an = rd16(data + 6), ns = rd16(data + 8), ar = rd16(data + 10);
    out.rcode = flags & 0xF;
    out.truncated = (flags & 0x0200) != 0;
    size_t off = 12;
    for (uint16_t i = 0; i < qd; ++i) {
        std::string name;
        if (!readName(data, len, off, name)) {
            out.error = "bad question name";
            return false;
        }
        if (off + 4 > len) {
            out.error = "truncated question";
            return false;
        }
        off += 4;
    }
    auto parseRRs = [&](uint16_t count) -> bool {
        for (uint16_t i = 0; i < count; ++i) {
            DnsRecord rec;
            if (!readName(data, len, off, rec.name)) {
                out.error = "bad record name";
                return false;
            }
            if (off + 10 > len) {
                out.error = "truncated record";
                return false;
            }
            rec.type = rd16(data + off);
            off += 4; // type + class
            rec.ttl = rd32(data + off);
            off += 4;
            uint16_t rdlen = rd16(data + off);
            off += 2;
            if (off + rdlen > len) {
                out.error = "truncated rdata";
                return false;
            }
            rec.data = formatRdata(data + off, rdlen, off, rec.type, data, len);
            off += rdlen;
            out.records.push_back(std::move(rec));
        }
        return true;
    };
    if (!parseRRs(an)) return false;
    if (!parseRRs(ns)) return false;
    if (!parseRRs(ar)) return false;
    out.ok = true;
    return true;
}

std::string dnsTypeName(uint16_t type) {
    switch (type) {
        case 1: return "A";
        case 2: return "NS";
        case 5: return "CNAME";
        case 6: return "SOA";
        case 12: return "PTR";
        case 15: return "MX";
        case 16: return "TXT";
        case 28: return "AAAA";
        case 33: return "SRV";
        case 41: return "OPT";
        case 65: return "HTTPS";
        default: return "TYPE" + std::to_string(type);
    }
}

std::string reverseDnsName(const std::string& ip) {
    uint32_t v4;
    std::array<uint8_t, 16> v6;
    if (parseIpv4(ip, v4)) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%u.%u.%u.%u.in-addr.arpa",
                      v4 & 0xFF, (v4 >> 8) & 0xFF, (v4 >> 16) & 0xFF, (v4 >> 24) & 0xFF);
        return buf;
    }
    if (parseIpv6(ip, v6)) {
        std::string out;
        for (int i = 15; i >= 0; --i) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "%x.%x.", (v6[i] >> 4) & 0xF, v6[i] & 0xF);
            out += buf;
        }
        out += "ip6.arpa";
        return out;
    }
    return "";
}

DnsResult dnsQuery(const std::string& host, uint16_t qtype, const std::string& serverIp,
                   int timeoutMs) {
#ifdef _WIN32
    DnsResult res;
    static std::random_device rd;
    uint16_t id = static_cast<uint16_t>(rd() & 0xFFFF);
    std::vector<uint8_t> pkt(12, 0);
    pkt[0] = static_cast<uint8_t>(id >> 8);
    pkt[1] = static_cast<uint8_t>(id & 0xFF);
    pkt[2] = 0x01; // RD
    pkt[5] = 1;    // QDCOUNT
    std::string h = host;
    if (!h.empty() && h.back() == '.') h.pop_back();
    size_t start = 0;
    while (start < h.size()) {
        size_t dot = h.find('.', start);
        std::string label =
            h.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (label.empty() || label.size() > 63) {
            res.error = "invalid host name";
            return res;
        }
        pkt.push_back(static_cast<uint8_t>(label.size()));
        pkt.insert(pkt.end(), label.begin(), label.end());
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    pkt.push_back(0);
    pkt.push_back(static_cast<uint8_t>(qtype >> 8));
    pkt.push_back(static_cast<uint8_t>(qtype & 0xFF));
    pkt.push_back(0);
    pkt.push_back(1); // IN

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* ai = nullptr;
    if (getaddrinfo(serverIp.c_str(), "53", &hints, &ai) != 0 || !ai) {
        res.error = "cannot resolve DNS server address";
        return res;
    }

    std::vector<uint8_t> resp;
    bool got = false;
    for (addrinfo* rp = ai; rp && !got; rp = rp->ai_next) {
        SOCKET s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        timeval tv{};
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
        if (sendto(s, reinterpret_cast<const char*>(pkt.data()),
                   static_cast<int>(pkt.size()), 0, rp->ai_addr,
                   static_cast<int>(rp->ai_addrlen)) == static_cast<int>(pkt.size())) {
            resp.resize(4096);
            int n = recv(s, reinterpret_cast<char*>(resp.data()),
                         static_cast<int>(resp.size()), 0);
            if (n >= 12) {
                resp.resize(static_cast<size_t>(n));
                got = true;
            }
        }
        closesocket(s);
    }
    freeaddrinfo(ai);
    if (!got) {
        res.error = "no DNS response (timeout)";
        return res;
    }
    if (!parseDnsMessage(resp.data(), resp.size(), res)) return res;
    if (resp.size() >= 2 && ((resp[0] << 8) | resp[1]) != id) {
        res.ok = false;
        res.error = "DNS transaction ID mismatch";
        return res;
    }
    if (res.truncated) {
        // Retry over TCP (2-byte length prefix).
        addrinfo th{};
        th.ai_family = AF_UNSPEC;
        th.ai_socktype = SOCK_STREAM;
        addrinfo* tai = nullptr;
        if (getaddrinfo(serverIp.c_str(), "53", &th, &tai) == 0 && tai) {
            for (addrinfo* rp = tai; rp; rp = rp->ai_next) {
                SOCKET s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
                if (s == INVALID_SOCKET) continue;
                timeval tv{};
                tv.tv_sec = timeoutMs / 1000;
                tv.tv_usec = (timeoutMs % 1000) * 1000;
                setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
                setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
                if (connect(s, rp->ai_addr, static_cast<int>(rp->ai_addrlen)) != 0) {
                    closesocket(s);
                    continue;
                }
                uint8_t lenb[2] = {static_cast<uint8_t>(pkt.size() >> 8),
                                   static_cast<uint8_t>(pkt.size() & 0xFF)};
                send(s, reinterpret_cast<const char*>(lenb), 2, 0);
                send(s, reinterpret_cast<const char*>(pkt.data()),
                     static_cast<int>(pkt.size()), 0);
                uint8_t rlen[2] = {0, 0};
                if (recv(s, reinterpret_cast<char*>(rlen), 2, 0) == 2) {
                    size_t want = (static_cast<size_t>(rlen[0]) << 8) | rlen[1];
                    std::vector<uint8_t> tresp(want);
                    size_t have = 0;
                    while (have < want) {
                        int n = recv(s, reinterpret_cast<char*>(tresp.data() + have),
                                     static_cast<int>(want - have), 0);
                        if (n <= 0) break;
                        have += static_cast<size_t>(n);
                    }
                    if (have == want && parseDnsMessage(tresp.data(), tresp.size(), res)) {
                        closesocket(s);
                        break;
                    }
                }
                closesocket(s);
            }
            freeaddrinfo(tai);
        }
    }
    return res;
#else
    (void)host; (void)qtype; (void)serverIp; (void)timeoutMs;
    DnsResult res;
    res.error = "DNS queries require Windows";
    return res;
#endif
}

DnsResult dnsQueryAll(const std::string& host, const std::string& serverIp) {
    static const uint16_t kTypes[] = {1, 28, 15, 2, 16, 5, 6};
    DnsResult merged;
    bool anyOk = false;
    for (uint16_t t : kTypes) {
        DnsResult r = dnsQuery(host, t, serverIp);
        if (r.ok) {
            anyOk = true;
            merged.records.insert(merged.records.end(), r.records.begin(), r.records.end());
        } else if (!anyOk) {
            merged.error = r.error;
        }
    }
    merged.ok = anyOk;
    if (!anyOk && merged.error.empty()) merged.error = "no records returned";
    return merged;
}

} // namespace aegis
