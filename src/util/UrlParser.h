#pragma once
#include <string>

namespace aegis {

struct ParsedUrl {
    std::string scheme;   // lowercased, may be empty
    std::string host;     // lowercased, may be empty (IPv6 without brackets)
    std::string port;     // digits, may be empty
    std::string path;     // includes leading '/', may be empty
    std::string query;    // without '?'
    std::string fragment; // without '#'
    bool hasScheme = false;
};

// Parses an absolute URL. Returns false if the input is not a recognizable
// absolute URL (e.g. a bare search phrase).
bool parseUrl(const std::string& input, ParsedUrl& out);

std::string schemeOf(const std::string& url);
std::string hostOf(const std::string& url);

// Best-effort registrable domain (last two labels) used for grouping/display.
// For IP addresses and single-label hosts this returns the host itself.
// Note: this is not a full public-suffix (eTLD+1) implementation.
std::string domainOf(const std::string& url);

bool isIpAddress(const std::string& s);
bool isPrivateIp(const std::string& ip);
std::string urlEncode(const std::string& s);
std::string trim(const std::string& s);

enum class InputKind { Url, Search, Internal };

// Classifies address-bar input. For Url/Internal, outUrl receives the URL to
// load. For Search, outUrl receives the fully-built search URL using
// searchTemplate (which must contain "{q}").
InputKind classifyInput(const std::string& input, const std::string& searchTemplate,
                        std::string& outUrl);

} // namespace aegis
