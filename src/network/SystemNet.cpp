#include "SystemNet.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <windns.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <oleauto.h>

#include <cstdio>
#include <cstring>
#include <map>

#include "../util/IpUtil.h"
#include "../util/WinUtil.h"

namespace aegis {
namespace {

std::string tcpStateName(DWORD state) {
    switch (state) {
        case MIB_TCP_STATE_CLOSED: return "CLOSED";
        case MIB_TCP_STATE_LISTEN: return "LISTEN";
        case MIB_TCP_STATE_SYN_SENT: return "SYN_SENT";
        case MIB_TCP_STATE_SYN_RCVD: return "SYN_RCVD";
        case MIB_TCP_STATE_ESTAB: return "ESTABLISHED";
        case MIB_TCP_STATE_FIN_WAIT1: return "FIN_WAIT1";
        case MIB_TCP_STATE_FIN_WAIT2: return "FIN_WAIT2";
        case MIB_TCP_STATE_CLOSE_WAIT: return "CLOSE_WAIT";
        case MIB_TCP_STATE_CLOSING: return "CLOSING";
        case MIB_TCP_STATE_LAST_ACK: return "LAST_ACK";
        case MIB_TCP_STATE_TIME_WAIT: return "TIME_WAIT";
        case MIB_TCP_STATE_DELETE_TCB: return "DELETE_TCB";
        default: return "UNKNOWN";
    }
}

std::string macString(const uint8_t* mac, DWORD len) {
    std::string out;
    char buf[4];
    for (DWORD i = 0; i < len; ++i) {
        if (i) out += '-';
        std::snprintf(buf, sizeof buf, "%02X", mac[i]);
        out += buf;
    }
    return out;
}

std::string sockaddrToString(const sockaddr* sa) {
    if (!sa) return "";
    char buf[NI_MAXHOST];
    if (getnameinfo(sa, sa->sa_family == AF_INET6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in),
                    buf, sizeof buf, nullptr, 0, NI_NUMERICHOST) != 0)
        return "";
    return buf;
}

} // namespace

std::vector<ConnectionInfo> listConnections() {
    std::vector<ConnectionInfo> out;
    std::map<DWORD, std::string> procCache;
    auto procName = [&](DWORD pid) -> std::string {
        auto it = procCache.find(pid);
        if (it != procCache.end()) return it->second;
        std::string name;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (h) {
            wchar_t buf[MAX_PATH];
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
                std::wstring full(buf, n);
                size_t slash = full.find_last_of(L"\\/");
                name = win::toUtf8(slash == std::wstring::npos ? full : full.substr(slash + 1));
            }
            CloseHandle(h);
        }
        procCache[pid] = name;
        return name;
    };

    // TCP IPv4 (with owning PID).
    {
        DWORD size = 0;
        GetExtendedTcpTable(nullptr, &size, TRUE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
        std::vector<uint8_t> buf(size);
        auto* table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buf.data());
        if (GetExtendedTcpTable(table, &size, TRUE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& e = table->table[i];
                ConnectionInfo c;
                c.protocol = "TCP";
                c.localAddr = formatIpv4(ntohl(e.dwLocalAddr));
                c.localPort = ntohs(static_cast<uint16_t>(e.dwLocalPort));
                c.remoteAddr = formatIpv4(ntohl(e.dwRemoteAddr));
                c.remotePort = ntohs(static_cast<uint16_t>(e.dwRemotePort));
                c.state = tcpStateName(e.dwState);
                c.pid = e.dwOwningPid;
                c.process = procName(c.pid);
                out.push_back(std::move(c));
            }
        }
    }
    // TCP IPv6.
    {
        DWORD size = 0;
        GetExtendedTcpTable(nullptr, &size, TRUE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0);
        std::vector<uint8_t> buf(size);
        auto* table = reinterpret_cast<PMIB_TCP6TABLE_OWNER_PID>(buf.data());
        if (GetExtendedTcpTable(table, &size, TRUE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& e = table->table[i];
                ConnectionInfo c;
                c.protocol = "TCP6";
                std::array<uint8_t, 16> la, ra;
                std::memcpy(la.data(), e.ucLocalAddr, 16);
                std::memcpy(ra.data(), e.ucRemoteAddr, 16);
                c.localAddr = formatIpv6(la);
                c.localPort = ntohs(static_cast<uint16_t>(e.dwLocalPort));
                c.remoteAddr = formatIpv6(ra);
                c.remotePort = ntohs(static_cast<uint16_t>(e.dwRemotePort));
                c.state = tcpStateName(e.dwState);
                c.pid = e.dwOwningPid;
                c.process = procName(c.pid);
                out.push_back(std::move(c));
            }
        }
    }
    // UDP IPv4.
    {
        DWORD size = 0;
        GetExtendedUdpTable(nullptr, &size, TRUE, AF_INET, UDP_TABLE_OWNER_PID, 0);
        std::vector<uint8_t> buf(size);
        auto* table = reinterpret_cast<PMIB_UDPTABLE_OWNER_PID>(buf.data());
        if (GetExtendedUdpTable(table, &size, TRUE, AF_INET, UDP_TABLE_OWNER_PID, 0) == NO_ERROR) {
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& e = table->table[i];
                ConnectionInfo c;
                c.protocol = "UDP";
                c.localAddr = formatIpv4(ntohl(e.dwLocalAddr));
                c.localPort = ntohs(static_cast<uint16_t>(e.dwLocalPort));
                c.state = "LISTEN";
                c.pid = e.dwOwningPid;
                c.process = procName(c.pid);
                out.push_back(std::move(c));
            }
        }
    }
    // UDP IPv6.
    {
        DWORD size = 0;
        GetExtendedUdpTable(nullptr, &size, TRUE, AF_INET6, UDP_TABLE_OWNER_PID, 0);
        std::vector<uint8_t> buf(size);
        auto* table = reinterpret_cast<PMIB_UDP6TABLE_OWNER_PID>(buf.data());
        if (GetExtendedUdpTable(table, &size, TRUE, AF_INET6, UDP_TABLE_OWNER_PID, 0) == NO_ERROR) {
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& e = table->table[i];
                ConnectionInfo c;
                c.protocol = "UDP6";
                std::array<uint8_t, 16> la;
                std::memcpy(la.data(), e.ucLocalAddr, 16);
                c.localAddr = formatIpv6(la);
                c.localPort = ntohs(static_cast<uint16_t>(e.dwLocalPort));
                c.state = "LISTEN";
                c.pid = e.dwOwningPid;
                c.process = procName(c.pid);
                out.push_back(std::move(c));
            }
        }
    }
    return out;
}

std::vector<AdapterInfo> listAdapters() {
    std::vector<AdapterInfo> out;
    DWORD size = 0;
    if (GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_ALL_INTERFACES, nullptr, nullptr, &size) !=
            ERROR_BUFFER_OVERFLOW ||
        size == 0)
        return out;
    std::vector<uint8_t> buf(size);
    auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
    if (GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_ALL_INTERFACES, nullptr, adapters, &size) !=
        NO_ERROR)
        return out;
    for (auto* a = adapters; a; a = a->Next) {
        AdapterInfo info;
        info.name = win::toUtf8(a->FriendlyName ? a->FriendlyName : L"");
        info.description = win::toUtf8(a->Description ? a->Description : L"");
        info.mac = macString(a->PhysicalAddress, a->PhysicalAddressLength);
        info.speedBps = a->TransmitLinkSpeed;
        info.mtu = a->Mtu;
        info.up = (a->OperStatus == IfOperStatusUp);
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            std::string ip = sockaddrToString(u->Address.lpSockaddr);
            if (ip.empty()) continue;
            if (u->Address.lpSockaddr->sa_family == AF_INET6)
                info.ipv6.push_back(ip);
            else
                info.ipv4.push_back(ip);
        }
        for (auto* d = a->FirstDnsServerAddress; d; d = d->Next) {
            std::string ip = sockaddrToString(d->Address.lpSockaddr);
            if (!ip.empty()) info.dnsServers.push_back(ip);
        }
        out.push_back(std::move(info));
    }
    return out;
}

std::vector<RouteInfo> listRoutes() {
    std::vector<RouteInfo> out;
    for (auto family : {AF_INET, AF_INET6}) {
        PMIB_IPFORWARD_TABLE2 table = nullptr;
        if (GetIpForwardTable2(static_cast<ADDRESS_FAMILY>(family), &table) != NO_ERROR || !table)
            continue;
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const auto& e = table->Table[i];
            RouteInfo r;
            r.destination = sockaddrToString(reinterpret_cast<const sockaddr*>(&e.DestinationPrefix.Prefix)) + "/" +
                            std::to_string(e.DestinationPrefix.PrefixLength);
            r.nextHop = sockaddrToString(reinterpret_cast<const sockaddr*>(&e.NextHop));
            r.interfaceAddr = "ifIndex " + std::to_string(e.InterfaceIndex);
            r.metric = e.Metric;
            out.push_back(std::move(r));
        }
        FreeMibTable(table);
    }
    return out;
}

DnsCacheResult dnsCacheList() {
    // MSFT_DNSClientCache is the documented local Windows CIM provider. Unlike
    // the old undocumented list API, it has COM-defined ownership semantics.
    DnsCacheResult result;
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
        result.error = "COM initialization failed: " + win::lastErrorString(static_cast<DWORD>(init));
        return result;
    }
    struct ComGuard { HRESULT hr; ~ComGuard() { if (SUCCEEDED(hr)) CoUninitialize(); } } guard{init};
    Microsoft::WRL::ComPtr<IWbemLocator> locator;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&locator));
    if (FAILED(hr)) {
        result.error = "Cannot create WMI locator: " + win::lastErrorString(static_cast<DWORD>(hr));
        return result;
    }
    struct Bstr {
        BSTR value;
        explicit Bstr(const wchar_t* s) : value(SysAllocString(s)) {}
        ~Bstr() { SysFreeString(value); }
    } ns(L"ROOT\\StandardCimv2"), language(L"WQL"),
      query(L"SELECT Name, Type, Data FROM MSFT_DNSClientCache");
    if (!ns.value || !language.value || !query.value) {
        result.error = "Out of memory creating WMI query";
        return result;
    }
    Microsoft::WRL::ComPtr<IWbemServices> services;
    hr = locator->ConnectServer(ns.value, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services);
    if (FAILED(hr)) {
        result.error = "Cannot connect to local DNS cache provider: " + win::lastErrorString(static_cast<DWORD>(hr));
        return result;
    }
    hr = CoSetProxyBlanket(services.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                           RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    if (FAILED(hr)) {
        result.error = "Cannot configure WMI authentication: " + win::lastErrorString(static_cast<DWORD>(hr));
        return result;
    }
    Microsoft::WRL::ComPtr<IEnumWbemClassObject> enumerator;
    hr = services->ExecQuery(language.value, query.value,
                             WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                             nullptr, &enumerator);
    if (FAILED(hr)) {
        result.error = "DNS cache WMI query failed: " + win::lastErrorString(static_cast<DWORD>(hr));
        return result;
    }
    for (;;) {
        Microsoft::WRL::ComPtr<IWbemClassObject> item;
        ULONG count = 0;
        hr = enumerator->Next(5000, 1, &item, &count);
        if (FAILED(hr) || (hr == WBEM_S_TIMEDOUT && count == 0)) {
            result.error = hr == WBEM_S_TIMEDOUT ? "DNS cache query timed out" :
                "DNS cache enumeration failed: " + win::lastErrorString(static_cast<DWORD>(hr));
            result.entries.clear();
            return result;
        }
        if (count == 0) break;
        VARIANT name, type, data;
        VariantInit(&name); VariantInit(&type); VariantInit(&data);
        item->Get(L"Name", 0, &name, nullptr, nullptr);
        item->Get(L"Type", 0, &type, nullptr, nullptr);
        item->Get(L"Data", 0, &data, nullptr, nullptr);
        DnsCacheEntry entry;
        if (name.vt == VT_BSTR && name.bstrVal) entry.name = win::toUtf8(name.bstrVal);
        if (data.vt == VT_BSTR && data.bstrVal) entry.data = win::toUtf8(data.bstrVal);
        VARIANT numeric; VariantInit(&numeric);
        if (SUCCEEDED(VariantChangeType(&numeric, &type, 0, VT_I4)))
            entry.type = static_cast<uint16_t>(numeric.lVal);
        VariantClear(&numeric); VariantClear(&name); VariantClear(&type); VariantClear(&data);
        result.entries.push_back(std::move(entry));
    }
    return result;
}

std::string systemDnsServer() {
    for (const auto& a : listAdapters()) {
        if (!a.dnsServers.empty() && a.up) return a.dnsServers.front();
    }
    for (const auto& a : listAdapters()) {
        if (!a.dnsServers.empty()) return a.dnsServers.front();
    }
    return "1.1.1.1";
}

} // namespace aegis
