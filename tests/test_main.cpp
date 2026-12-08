// AEGIS portable unit tests. These cover the platform-independent modules
// (JSON, URL parsing, IP/subnet math, SHA-256, DNS wire-format parsing) and
// can be built and run on any platform with a C++20 compiler:
//
//   g++ -std=c++20 -I. tests/test_main.cpp src/util/*.cpp src/network/DnsClient.cpp -o aegis_tests
//
// The Windows-only modules (WebView2 shell, SChannel, ICMP, WinHTTP) are
// exercised by the manual test plan in docs/BUILDING.md.

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/network/DnsClient.h"
#include "../src/util/IpUtil.h"
#include "../src/util/Json.h"
#include "../src/util/Sha256.h"
#include "../src/util/UrlParser.h"

using namespace aegis;

static int g_pass = 0, g_fail = 0;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (cond) { ++g_pass; }                                                        \
        else {                                                                         \
            ++g_fail;                                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

#define CHECK_STR(a, b)                                                                \
    do {                                                                               \
        std::string _a = (a);                                                          \
        std::string _b = (b);                                                          \
        if (_a == _b) { ++g_pass; }                                                    \
        else {                                                                         \
            ++g_fail;                                                                  \
            std::printf("FAIL %s:%d: got [%s] want [%s]\n", __FILE__, __LINE__,        \
                        _a.c_str(), _b.c_str());                                       \
        }                                                                              \
    } while (0)

static void testJson() {
    Json j;
    CHECK(Json::parse(R"({"a":1,"b":[true,null,"x"],"c":{"d":2.5}})", j));
    CHECK(j.isObject());
    CHECK(j.find("a") && j.find("a")->asInt() == 1);
    CHECK(j.find("b") && j.find("b")->isArray() && j.find("b")->size() == 3);
    CHECK(j.find("b")->asArray()[0].asBool());
    CHECK(j.find("b")->asArray()[1].isNull());
    CHECK_STR(j.find("b")->asArray()[2].asString(), "x");
    CHECK(j.find("c") && j.find("c")->find("d") && j.find("c")->find("d")->asNumber() == 2.5);

    // Round-trip.
    Json j2;
    CHECK(Json::parse(j.dump(2), j2));
    CHECK_STR(j2.dump(), j.dump());

    // Escapes and unicode.
    Json e;
    CHECK(Json::parse(R"("a\nb\"c\\")", e));
    CHECK_STR(e.asString(), "a\nb\"c\\");
    Json u;
    CHECK(Json::parse(R"("Aé")", u));
    CHECK_STR(u.asString(), "A\xc3\xa9");
    Json s;
    CHECK(Json::parse(R"("\ud83d\ude00")", s));
    CHECK_STR(s.asString(), "\xf0\x9f\x98\x80"); // U+1F600

    // Numbers.
    Json n;
    CHECK(Json::parse("-12.5e3", n));
    CHECK(n.asNumber() == -12500.0);

    // Errors.
    Json bad;
    CHECK(!Json::parse("{", bad));
    CHECK(!Json::parse("[1,]", bad));
    CHECK(!Json::parse(R"({"a":})", bad));
    CHECK(!Json::parse("{} x", bad));
    CHECK(!Json::parse(R"("\ud800")", bad)); // lone surrogate

    // Build + dump.
    Json o = Json::object();
    o.set("name", "AEGIS");
    o.set("n", 42);
    Json arr = Json::array();
    arr.push(1);
    arr.push("two");
    o.set("items", arr);
    Json back;
    CHECK(Json::parse(o.dump(), back));
    CHECK_STR(back.find("name")->asString(), "AEGIS");
    CHECK(back.find("items")->size() == 2);
}

static void testUrl() {
    ParsedUrl u;
    CHECK(parseUrl("https://Example.COM:8080/p?q=1#f", u));
    CHECK_STR(u.scheme, "https");
    CHECK_STR(u.host, "example.com");
    CHECK_STR(u.port, "8080");
    CHECK_STR(u.path, "/p");
    CHECK_STR(u.query, "q=1");
    CHECK_STR(u.fragment, "f");

    CHECK(parseUrl("http://[::1]:9000/x", u));
    CHECK_STR(u.host, "::1");
    CHECK_STR(u.port, "9000");

    CHECK(!parseUrl("just some words", u) || u.host.empty());

    const std::string tmpl = "https://duckduckgo.com/?q={q}";
    std::string out;
    CHECK(classifyInput("example.com", tmpl, out) == InputKind::Url);
    CHECK_STR(out, "https://example.com");
    CHECK(classifyInput("192.168.1.1/admin", tmpl, out) == InputKind::Url);
    CHECK_STR(out, "https://192.168.1.1/admin");
    CHECK(classifyInput("localhost:8080", tmpl, out) == InputKind::Url);
    CHECK_STR(out, "https://localhost:8080");
    CHECK(classifyInput("example.com:8443/x", tmpl, out) == InputKind::Url);
    CHECK_STR(out, "https://example.com:8443/x");
    CHECK(classifyInput("how to ping a host", tmpl, out) == InputKind::Search);
    CHECK_STR(out, "https://duckduckgo.com/?q=how+to+ping+a+host");
    CHECK(classifyInput("aegis://settings", tmpl, out) == InputKind::Internal);
    CHECK_STR(out, "aegis://settings");
    CHECK(classifyInput("", tmpl, out) == InputKind::Internal);
    CHECK_STR(out, "aegis://newtab");
    CHECK(classifyInput("mailto:a@b.com", tmpl, out) == InputKind::Url);
    CHECK(classifyInput("not a domain", tmpl, out) == InputKind::Search);
    CHECK(classifyInput("singleword", tmpl, out) == InputKind::Search);
    CHECK(classifyInput("https://example.com/x", tmpl, out) == InputKind::Url);
    CHECK_STR(out, "https://example.com/x");

    CHECK_STR(domainOf("https://www.example.com/x"), "example.com");
    CHECK_STR(domainOf("https://192.168.1.1/"), "192.168.1.1");
    CHECK_STR(urlEncode("a b&c"), "a+b%26c");
    CHECK(isPrivateIp("192.168.1.1"));
    CHECK(!isPrivateIp("8.8.8.8"));
    CHECK(isPrivateIp("127.0.0.1"));
    CHECK(isPrivateIp("::1"));
}

static void testIp() {
    uint32_t v4 = 0;
    CHECK(parseIpv4("192.168.0.1", v4));
    CHECK(v4 == 0xC0A80001u);
    CHECK_STR(formatIpv4(v4), "192.168.0.1");
    CHECK(!parseIpv4("999.1.1.1", v4));
    CHECK(!parseIpv4("1.2.3", v4));
    CHECK(!parseIpv4("1.2.3.4.5", v4));
    CHECK(!parseIpv4("1.2.3.", v4));
    CHECK(!parseIpv4("", v4));

    std::array<uint8_t, 16> v6{};
    CHECK(parseIpv6("::1", v6));
    CHECK(isLoopbackV6(v6));
    CHECK_STR(formatIpv6(v6), "::1");
    CHECK(parseIpv6("2001:db8::1", v6));
    CHECK_STR(formatIpv6(v6), "2001:db8::1");
    CHECK(parseIpv6("::", v6));
    CHECK_STR(formatIpv6(v6), "::");
    CHECK(parseIpv6("1:0:0:0:0:0:0:0", v6));
    CHECK_STR(formatIpv6(v6), "1::");
    CHECK(parseIpv6("::ffff:192.0.2.1", v6));
    CHECK(v6[10] == 0xFF && v6[11] == 0xFF && v6[12] == 192 && v6[15] == 1);
    CHECK(parseIpv6("1:2:3:4:5:6:7:8", v6));
    CHECK(!parseIpv6("1::2::3", v6));
    CHECK(!parseIpv6("gggg::1", v6));
    CHECK(!parseIpv6("1:2:3:4:5:6:7:8:9", v6));
    CHECK(!parseIpv6("", v6));

    SubnetInfo si;
    CHECK(subnetCalc(0xC0A80105u, 24, si));
    CHECK(si.network == 0xC0A80100u);
    CHECK(si.broadcast == 0xC0A801FFu);
    CHECK(si.firstHost == 0xC0A80101u);
    CHECK(si.lastHost == 0xC0A801FEu);
    CHECK(si.hostCount == 254);
    CHECK(subnetCalc(0x0A000001u, 8, si));
    CHECK(si.network == 0x0A000000u && si.hostCount == 16777214ull);
    CHECK(subnetCalc(0xC0A80001u, 31, si));
    CHECK(si.hostCount == 2 && si.firstHost == si.network && si.lastHost == si.broadcast);
    CHECK(subnetCalc(0xC0A80001u, 32, si));
    CHECK(si.hostCount == 1 && si.firstHost == 0xC0A80001u);
    CHECK(subnetCalc(0x01010101u, 0, si));
    CHECK(si.hostCount == 4294967294ull);
    CHECK(!subnetCalc(0x01010101u, 33, si));
    CHECK(!subnetCalc(0x01010101u, -1, si));

    CHECK(prefixFromMask(0xFFFFFF00u) == 24);
    CHECK(prefixFromMask(0xFF00FF00u) == -1);
    CHECK(prefixFromMask(0u) == 0);
    CHECK(prefixFromMask(0xFFFFFFFFu) == 32);

    CHECK(isPrivateV4(0x0A000001u));
    CHECK(isPrivateV4(0xAC100001u));  // 172.16.0.1
    CHECK(!isPrivateV4(0xAC200001u)); // 172.32.0.1
    CHECK(isPrivateV4(0xC0A80001u));
    CHECK(!isPrivateV4(0x08080808u));
    CHECK(isLoopbackV4(0x7F000001u));
    CHECK(isLinkLocalV4(0xA9FE0101u));

    CHECK(cidrContains(0xC0A80000u, 16, 0xC0A80101u));
    CHECK(!cidrContains(0xC0A80000u, 16, 0xC0A90001u));
}

static void testSha() {
    CHECK_STR(Sha256::hexDigest(""),
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_STR(Sha256::hexDigest("abc"),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_STR(Sha256::hexDigest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK_STR(Sha256::hexDigest("hello"),
              "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824");

    const char* path = "aegis_test_sha.tmp";
    std::FILE* f = nullptr;
#ifdef _MSC_VER
    fopen_s(&f, path, "wb");
#else
    f = std::fopen(path, "wb");
#endif
    CHECK(f != nullptr);
    if (f) {
        std::fputs("hello", f);
        std::fclose(f);
        CHECK_STR(Sha256::hexDigestFile(path),
                  "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824");
        std::remove(path);
    }
    CHECK_STR(Sha256::hexDigestFile("aegis_no_such_file.tmp"), "");
}

static void testDns() {
    // Canned response: example.com A 93.184.216.34, TTL 300.
    std::vector<uint8_t> pkt = {
        0x12, 0x34, 0x81, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
        0x07, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 0x03, 'c', 'o', 'm', 0x00,
        0x00, 0x01, 0x00, 0x01,
        0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x01, 0x2C, 0x00, 0x04,
        0x5D, 0xB8, 0xD8, 0x22
    };
    DnsResult r;
    CHECK(parseDnsMessage(pkt.data(), pkt.size(), r));
    CHECK(r.ok && r.rcode == 0 && !r.truncated);
    CHECK(r.records.size() == 1);
    if (r.records.size() == 1) {
        CHECK_STR(r.records[0].name, "example.com");
        CHECK(r.records[0].type == 1);
        CHECK(r.records[0].ttl == 300);
        CHECK_STR(r.records[0].data, "93.184.216.34");
    }

    // Truncated packet must fail cleanly.
    std::vector<uint8_t> shortPkt(pkt.begin(), pkt.begin() + 20);
    DnsResult r2;
    CHECK(!parseDnsMessage(shortPkt.data(), shortPkt.size(), r2));
    CHECK(!r2.error.empty());

    CHECK_STR(reverseDnsName("192.0.2.1"), "1.2.0.192.in-addr.arpa");
    CHECK_STR(reverseDnsName("not-an-ip"), "");
    CHECK_STR(dnsTypeName(1), "A");
    CHECK_STR(dnsTypeName(28), "AAAA");
    CHECK_STR(dnsTypeName(15), "MX");
    CHECK_STR(dnsTypeName(16), "TXT");
}

int main() {
    testJson();
    testUrl();
    testIp();
    testSha();
    testDns();
    std::printf("AEGIS tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
