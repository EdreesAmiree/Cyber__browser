#include "UrlParser.h"

#include <cctype>

#include "IpUtil.h"

namespace aegis {
namespace {

std::string toLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool isSchemeChar(char c, bool first) {
    if (std::isalpha(static_cast<unsigned char>(c))) return true;
    if (first) return false;
    return std::isdigit(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.';
}

bool isDomainChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.';
}

// Does s look like a host (domain, IP, localhost) optionally followed by
// :port and/or /path... ?
bool looksLikeHost(const std::string& s) {
    if (s.empty()) return false;
    // Split off path/query/fragment.
    size_t slash = s.find_first_of("/?#");
    std::string authority = (slash == std::string::npos) ? s : s.substr(0, slash);
    if (authority.empty()) return false;

    std::string host = authority;
    // Strip userinfo.
    size_t at = host.rfind('@');
    if (at != std::string::npos) host = host.substr(at + 1);

    // IPv6 literal [::1] or [::1]:8080
    if (!host.empty() && host[0] == '[') {
        size_t close = host.find(']');
        if (close == std::string::npos) return false;
        std::string ip = host.substr(1, close - 1);
        std::array<uint8_t, 16> v6;
        if (!parseIpv6(ip, v6)) return false;
        if (close + 1 < host.size()) {
            if (host[close + 1] != ':') return false;
            std::string port = host.substr(close + 2);
            if (port.empty()) return false;
            for (char c : port) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        }
        return true;
    }

    // host[:port]
    size_t colon = host.rfind(':');
    if (colon != std::string::npos) {
        std::string port = host.substr(colon + 1);
        if (port.empty()) return false;
        for (char c : port) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        host = host.substr(0, colon);
        if (host.find(':') != std::string::npos) return false; // bare IPv6 without brackets
    }
    if (host.empty()) return false;

    if (isIpAddress(host)) return true;
    if (toLower(host) == "localhost") return true;

    // Domain: must contain a dot, valid chars, and a non-numeric TLD of len>=2
    // (so "123.456" is not treated as a domain).
    if (host.find('.') == std::string::npos) return false;
    for (char c : host) if (!isDomainChar(c)) return false;
    if (host.front() == '.' || host.front() == '-' || host.back() == '.' || host.back() == '-') return false;
    std::string tld = host.substr(host.rfind('.') + 1);
    if (tld.size() < 2) return false;
    bool tldAllDigits = true;
    for (char c : tld) if (!std::isdigit(static_cast<unsigned char>(c))) tldAllDigits = false;
    if (tldAllDigits) return false;
    // No empty labels.
    if (host.find("..") != std::string::npos) return false;
    return true;
}

} // namespace

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

bool parseUrl(const std::string& input, ParsedUrl& out) {
    out = ParsedUrl{};
    std::string s = trim(input);
    if (s.empty()) return false;

    // Fragment
    size_t hash = s.find('#');
    if (hash != std::string::npos) {
        out.fragment = s.substr(hash + 1);
        s = s.substr(0, hash);
    }
    // Query
    size_t q = s.find('?');
    if (q != std::string::npos) {
        out.query = s.substr(q + 1);
        s = s.substr(0, q);
    }

    // Scheme: [a-zA-Z][a-zA-Z0-9+.-]* ':'
    size_t colon = s.find(':');
    if (colon != std::string::npos && colon > 0) {
        bool ok = true;
        for (size_t i = 0; i < colon; ++i) {
            if (!isSchemeChar(s[i], i == 0)) { ok = false; break; }
        }
        if (ok) {
            out.scheme = toLower(s.substr(0, colon));
            out.hasScheme = true;
            s = s.substr(colon + 1);
        }
    }

    // Authority
    if (s.rfind("//", 0) == 0) {
        s = s.substr(2);
        size_t slash = s.find('/');
        std::string authority = (slash == std::string::npos) ? s : s.substr(0, slash);
        out.path = (slash == std::string::npos) ? "" : s.substr(slash);
        // userinfo
        size_t at = authority.rfind('@');
        if (at != std::string::npos) authority = authority.substr(at + 1);
        if (!authority.empty() && authority[0] == '[') {
            size_t close = authority.find(']');
            if (close == std::string::npos) return false;
            out.host = toLower(authority.substr(1, close - 1));
            if (close + 1 < authority.size() && authority[close + 1] == ':')
                out.port = authority.substr(close + 2);
        } else {
            size_t c = authority.rfind(':');
            if (c != std::string::npos) {
                out.host = toLower(authority.substr(0, c));
                out.port = authority.substr(c + 1);
            } else {
                out.host = toLower(authority);
            }
        }
    } else {
        out.path = s;
    }
    return out.hasScheme || !out.host.empty();
}

std::string schemeOf(const std::string& url) {
    ParsedUrl u;
    return parseUrl(url, u) ? u.scheme : "";
}

std::string hostOf(const std::string& url) {
    ParsedUrl u;
    return parseUrl(url, u) ? u.host : "";
}

std::string domainOf(const std::string& url) {
    std::string host = hostOf(url);
    if (host.empty() || isIpAddress(host)) return host;
    size_t lastDot = host.rfind('.');
    if (lastDot == std::string::npos) return host;
    size_t prevDot = host.rfind('.', lastDot - 1);
    if (prevDot == std::string::npos) return host;
    return host.substr(prevDot + 1);
}

bool isIpAddress(const std::string& s) {
    uint32_t v4;
    std::array<uint8_t, 16> v6;
    return parseIpv4(s, v4) || parseIpv6(s, v6);
}

bool isPrivateIp(const std::string& ip) {
    uint32_t v4;
    std::array<uint8_t, 16> v6;
    if (parseIpv4(ip, v4)) return isPrivateV4(v4) || isLoopbackV4(v4) || isLinkLocalV4(v4);
    if (parseIpv6(ip, v6)) return isPrivateV6(v6) || isLoopbackV6(v6) || isLinkLocalV6(v6);
    return false;
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += hex[(c >> 4) & 0xF];
            out += hex[c & 0xF];
        }
    }
    return out;
}

InputKind classifyInput(const std::string& input, const std::string& searchTemplate,
                        std::string& outUrl) {
    std::string s = trim(input);
    if (s.empty()) {
        outUrl = "aegis://newtab";
        return InputKind::Internal;
    }
    std::string lower = toLower(s);
    if (lower.rfind("aegis://", 0) == 0) {
        outUrl = s;
        return InputKind::Internal;
    }
    // Explicit schemes that are navigable.
    static const char* kSchemes[] = {
        "http://", "https://", "ftp://", "file://", "about:", "data:", "blob:", "ws://", "wss://",
        "mailto:", "tel:", "sms:", "magnet:", "bitcoin:", "ssh:", "git:", "irc:", "news:",
        "nntp:", "gopher:", "view-source:"
    };
    for (const char* sc : kSchemes) {
        if (lower.rfind(sc, 0) == 0) {
            outUrl = s;
            return InputKind::Url;
        }
    }
    // Any other explicit scheme is treated as a URL so the navigation layer
    // can hand it to the OS with confirmation -- unless what follows the ':'
    // looks like a port number, in which case this is host:port input
    // (e.g. "localhost:8080", "example.com:8443").
    {
        size_t colon = s.find(':');
        if (colon != std::string::npos && colon > 0 && colon < 32) {
            bool ok = true;
            for (size_t i = 0; i < colon; ++i) {
                if (!isSchemeChar(s[i], i == 0)) { ok = false; break; }
            }
            bool portLike = colon + 1 < s.size() &&
                            std::isdigit(static_cast<unsigned char>(s[colon + 1]));
            if (ok && !portLike && s.find_first_of(" \t") == std::string::npos) {
                outUrl = s;
                return InputKind::Url;
            }
        }
    }
    // Whitespace means a search phrase.
    if (s.find_first_of(" \t") != std::string::npos) {
        outUrl = searchTemplate;
        size_t pos = outUrl.find("{q}");
        if (pos != std::string::npos) outUrl.replace(pos, 3, urlEncode(s));
        return InputKind::Search;
    }
    // Host-like input navigates (HTTPS-first).
    if (looksLikeHost(s)) {
        outUrl = "https://" + s;
        return InputKind::Url;
    }
    outUrl = searchTemplate;
    size_t pos = outUrl.find("{q}");
    if (pos != std::string::npos) outUrl.replace(pos, 3, urlEncode(s));
    return InputKind::Search;
}

} // namespace aegis
