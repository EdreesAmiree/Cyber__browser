#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace aegis {

struct DnsRecord {
    std::string name;
    uint16_t type = 0;
    uint32_t ttl = 0;
    std::string data; // human-readable RDATA
};

struct DnsResult {
    bool ok = false;
    std::string error;
    int rcode = 0;
    bool truncated = false;
    std::vector<DnsRecord> records;
};

// Portable DNS wire-format parser (no sockets). Returns false on malformed
// input; out.error explains why.
bool parseDnsMessage(const uint8_t* data, size_t len, DnsResult& out);

// Sends a DNS query to serverIp (UDP, with TCP fallback on truncation).
// Windows implementation; other platforms return an error result.
DnsResult dnsQuery(const std::string& host, uint16_t qtype, const std::string& serverIp,
                   int timeoutMs = 3000);

// Queries A, AAAA, MX, NS, TXT, CNAME and SOA and merges the records.
DnsResult dnsQueryAll(const std::string& host, const std::string& serverIp);

std::string dnsTypeName(uint16_t type);
// Builds the reverse-lookup name for an IP ("1.2.0.192.in-addr.arpa").
// Returns "" if the input is not a valid IP address.
std::string reverseDnsName(const std::string& ip);

} // namespace aegis
