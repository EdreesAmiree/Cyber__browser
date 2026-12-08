#include "TlsInspector.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <security.h>
#include <schannel.h>
#include <wincrypt.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "../util/WinUtil.h"

namespace aegis {
namespace {

std::string certName(PCCERT_CONTEXT cert, DWORD nameType, DWORD flags = 0) {
    DWORD n = CertGetNameStringW(cert, nameType, flags, nullptr, nullptr, 0);
    if (!n) return "";
    std::wstring buf(n, L'\0');
    n = CertGetNameStringW(cert, nameType, flags, nullptr, buf.data(), n);
    if (!n) return "";
    buf.resize(n - 1);
    return win::toUtf8(buf);
}

std::string systemTimeStr(const SYSTEMTIME& st) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth,
                  st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::string hexBytes(const uint8_t* data, size_t len, bool colons) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < len; ++i) {
        if (colons && i) out += ':';
        out += hex[(data[i] >> 4) & 0xF];
        out += hex[data[i] & 0xF];
    }
    return out;
}

std::string protocolName(DWORD p) {
    switch (p) {
        case SP_PROT_SSL2_CLIENT:
        case SP_PROT_SSL2_SERVER: return "SSL 2.0";
        case SP_PROT_SSL3_CLIENT:
        case SP_PROT_SSL3_SERVER: return "SSL 3.0";
        case SP_PROT_TLS1_0_CLIENT:
        case SP_PROT_TLS1_0_SERVER: return "TLS 1.0";
        case SP_PROT_TLS1_1_CLIENT:
        case SP_PROT_TLS1_1_SERVER: return "TLS 1.1";
        case SP_PROT_TLS1_2_CLIENT:
        case SP_PROT_TLS1_2_SERVER: return "TLS 1.2";
        case SP_PROT_TLS1_3_CLIENT:
        case SP_PROT_TLS1_3_SERVER: return "TLS 1.3";
        default: return "unknown (" + std::to_string(p) + ")";
    }
}

std::string cipherName(ALG_ID a) {
    switch (a) {
        case CALG_RC4: return "RC4";
        case CALG_3DES: return "3DES";
        case CALG_DES: return "DES";
        case CALG_AES_128: return "AES-128";
        case CALG_AES_192: return "AES-192";
        case CALG_AES_256: return "AES-256";
        default: return "unknown";
    }
}

std::string hashName(ALG_ID a) {
    switch (a) {
        case CALG_MD5: return "MD5";
        case CALG_SHA1: return "SHA-1";
        case CALG_SHA_256: return "SHA-256";
        case CALG_SHA_384: return "SHA-384";
        case CALG_SHA_512: return "SHA-512";
        default: return "unknown";
    }
}

} // namespace

CertInfo inspectTls(const std::string& host, int port, int timeoutMs) {
    CertInfo info;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* ai = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &ai) != 0 || !ai) {
        info.error = "DNS resolution failed for " + host;
        return info;
    }
    SOCKET s = INVALID_SOCKET;
    for (addrinfo* rp = ai; rp; rp = rp->ai_next) {
        s = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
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
        if (select(0, nullptr, &wf, nullptr, &tv) <= 0) {
            closesocket(s);
            s = INVALID_SOCKET;
            continue;
        }
        int err = 0, elen = sizeof err;
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &elen);
        if (err != 0) {
            closesocket(s);
            s = INVALID_SOCKET;
            continue;
        }
        mode = 0;
        ioctlsocket(s, FIONBIO, &mode);
        DWORD timeout = static_cast<DWORD>(timeoutMs > 0 ? timeoutMs : 1);
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
        break;
    }
    freeaddrinfo(ai);
    if (s == INVALID_SOCKET) {
        info.error = "TCP connection failed to " + host;
        return info;
    }

    CredHandle cred{};
    SCHANNEL_CRED credData{};
    credData.dwVersion = SCHANNEL_CRED_VERSION;
    credData.grbitEnabledProtocols = SP_PROT_TLS1_2 | SP_PROT_TLS1_3;
    credData.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_REVOCATION_CHECK_CHAIN;
    wchar_t provider[] = L"Microsoft Unified Security Protocol Provider";
    SECURITY_STATUS ss = AcquireCredentialsHandleW(
        nullptr, provider, SECPKG_CRED_OUTBOUND,
        nullptr, &credData, nullptr, nullptr, &cred, nullptr);
    if (ss != SEC_E_OK) {
        info.error = "AcquireCredentialsHandle failed";
        closesocket(s);
        return info;
    }

    std::wstring hostW = win::toWide(host);
    CtxtHandle ctx{};
    bool ctxInit = false;
    SecBuffer outSec[2] = {{0, SECBUFFER_TOKEN, nullptr}, {0, SECBUFFER_ALERT, nullptr}};
    SecBufferDesc outDesc{0, 2, outSec};
    SecBuffer inSec[2] = {{0, SECBUFFER_DATA, nullptr}, {0, SECBUFFER_EMPTY, nullptr}};
    SecBufferDesc inDesc{0, 2, inSec};
    ULONG attrs = 0;
    const DWORD kFlags = ISC_REQ_CONFIDENTIALITY | ISC_REQ_REPLAY_DETECT |
                         ISC_REQ_SEQUENCE_DETECT | ISC_REQ_STREAM |
                         ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_EXTENDED_ERROR;
    std::vector<uint8_t> pending;
    std::vector<uint8_t> chunk(16384);
    bool handshakeOk = false;
    for (int iter = 0; iter < 64; ++iter) {
        ss = InitializeSecurityContextW(&cred, ctxInit ? &ctx : nullptr, hostW.data(), kFlags,
                                        0, 0, ctxInit ? &inDesc : nullptr, 0, &ctx, &outDesc, &attrs, nullptr);
        ctxInit = true;
        if (outSec[0].cbBuffer > 0 && outSec[0].pvBuffer) {
            int sent = send(s, reinterpret_cast<const char*>(outSec[0].pvBuffer),
                            static_cast<int>(outSec[0].cbBuffer), 0);
            FreeContextBuffer(outSec[0].pvBuffer);
            outSec[0].pvBuffer = nullptr;
            outSec[0].cbBuffer = 0;
            if (sent <= 0) break;
        }
        if (ss == SEC_E_OK) {
            handshakeOk = true;
            break;
        }
        if (ss == SEC_I_CONTINUE_NEEDED || ss == SEC_E_INCOMPLETE_MESSAGE) {
            if (ss == SEC_I_CONTINUE_NEEDED) {
                // Keep any unconsumed bytes (SECBUFFER_EXTRA) for the next call.
                std::vector<uint8_t> leftover;
                if (inSec[1].BufferType == SECBUFFER_EXTRA &&
                    inSec[1].cbBuffer <= pending.size()) {
                    leftover.assign(pending.end() - inSec[1].cbBuffer, pending.end());
                }
                pending = std::move(leftover);
            }
            int n = recv(s, reinterpret_cast<char*>(chunk.data()),
                         static_cast<int>(chunk.size()), 0);
            if (n <= 0) break;
            pending.insert(pending.end(), chunk.begin(), chunk.begin() + n);
            inSec[0].pvBuffer = pending.data();
            inSec[0].cbBuffer = static_cast<ULONG>(pending.size());
            inSec[1].pvBuffer = nullptr;
            inSec[1].cbBuffer = 0;
            inSec[1].BufferType = SECBUFFER_EMPTY;
            continue;
        }
        break;
    }

    if (handshakeOk) {
        PCCERT_CONTEXT cert = nullptr;
        if (QueryContextAttributesW(&ctx, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &cert) == SEC_E_OK &&
            cert) {
            info.subject = certName(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE);
            info.issuer = certName(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, CERT_NAME_ISSUER_FLAG);
            SYSTEMTIME nb{}, na{};
            FileTimeToSystemTime(&cert->pCertInfo->NotBefore, &nb);
            FileTimeToSystemTime(&cert->pCertInfo->NotAfter, &na);
            info.notBefore = systemTimeStr(nb);
            info.notAfter = systemTimeStr(na);
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            info.expired = CompareFileTime(&now, &cert->pCertInfo->NotAfter) > 0;
            CRYPT_INTEGER_BLOB& serial = cert->pCertInfo->SerialNumber;
            info.serial = hexBytes(serial.pbData, serial.cbData, false);
            DWORD thumbLen = 0;
            if (CertGetCertificateContextProperty(cert, CERT_HASH_PROP_ID, nullptr, &thumbLen) &&
                thumbLen) {
                std::vector<uint8_t> thumb(thumbLen);
                if (CertGetCertificateContextProperty(cert, CERT_HASH_PROP_ID, thumb.data(),
                                                       &thumbLen))
                    info.thumbprint = hexBytes(thumb.data(), thumbLen, true);
            }
            PCERT_EXTENSION ext = CertFindExtension(
                szOID_SUBJECT_ALT_NAME2, cert->pCertInfo->cExtension, cert->pCertInfo->rgExtension);
            if (ext) {
                CERT_ALT_NAME_INFO* alt = nullptr;
                DWORD sz = 0;
                if (CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALTERNATE_NAME,
                                        ext->Value.pbData, ext->Value.cbData,
                                        CRYPT_DECODE_ALLOC_FLAG, nullptr, &alt, &sz) && alt) {
                    for (DWORD i = 0; i < alt->cAltEntry; ++i) {
                        const auto& entry = alt->rgAltEntry[i];
                        if (entry.dwAltNameChoice == CERT_ALT_NAME_DNS_NAME && entry.pwszDNSName)
                            info.sans.push_back(win::toUtf8(entry.pwszDNSName));
                        else if (entry.dwAltNameChoice == CERT_ALT_NAME_RFC822_NAME && entry.pwszRfc822Name)
                            info.sans.push_back(win::toUtf8(entry.pwszRfc822Name));
                        else if (entry.dwAltNameChoice == CERT_ALT_NAME_IP_ADDRESS) {
                            char text[INET6_ADDRSTRLEN]{};
                            int family = entry.IPAddress.cbData == 4 ? AF_INET :
                                         entry.IPAddress.cbData == 16 ? AF_INET6 : AF_UNSPEC;
                            if (family != AF_UNSPEC && InetNtopA(family, entry.IPAddress.pbData, text, sizeof text))
                                info.sans.emplace_back(text);
                        }
                    }
                }
                if (alt) LocalFree(alt);
            }
            CertFreeCertificateContext(cert);
        }
        SecPkgContext_ConnectionInfo conn{};
        if (QueryContextAttributesW(&ctx, SECPKG_ATTR_CONNECTION_INFO, &conn) == SEC_E_OK) {
            info.protocol = protocolName(conn.dwProtocol);
            info.cipher = cipherName(conn.aiCipher);
            info.hashAlg = hashName(conn.aiHash);
        }
        info.ok = true;
    } else {
        info.error = "TLS handshake failed with " + host;
    }

    if (ctxInit) DeleteSecurityContext(&ctx);
    FreeCredentialsHandle(&cred);
    closesocket(s);
    return info;
}

} // namespace aegis
