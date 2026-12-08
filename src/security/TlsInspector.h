#pragma once
#include <string>
#include <vector>

namespace aegis {

struct CertInfo {
    bool ok = false;
    std::string error;
    std::string subject;
    std::string issuer;
    std::string notBefore;
    std::string notAfter;
    bool expired = false;
    std::string serial;
    std::string thumbprint; // SHA-1, colon-separated
    std::vector<std::string> sans;
    std::string protocol; // e.g. "TLS 1.2"
    std::string cipher;   // e.g. "AES-128"
    std::string hashAlg;  // e.g. "SHA-256"
};

// Performs a real TLS handshake with host:port using SChannel and extracts the
// peer certificate. This is an independent diagnostic connection, separate
// from the browser's own connection (the browser validates certificates
// itself; this tool shows the details). Revocation is not checked by this
// diagnostic tool.
CertInfo inspectTls(const std::string& host, int port = 443, int timeoutMs = 8000);

} // namespace aegis
