#include "Json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace aegis {
namespace {

struct Parser {
    const char* p;
    const char* end;
    std::string* error;
    int depth = 0;

    bool fail(const char* msg) { if (error) *error = msg; return false; }
    void skipWs() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool consume(char c) {
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    bool expectLit(const char* lit) {
        size_t n = std::string(lit).size();
        if (static_cast<size_t>(end - p) >= n && std::string(p, p + n) == lit) {
            p += n;
            return true;
        }
        return false;
    }
    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool parseHex4(uint32_t& out) {
        if (end - p < 4) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        out = v;
        return true;
    }
    bool parseString(std::string& out) {
        if (!consume('"')) return fail("expected string");
        out.clear();
        while (p < end) {
            char c = *p++;
            if (c == '"') return true;
            if (c == '\\') {
                if (p >= end) return fail("bad escape");
                char e = *p++;
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        uint32_t cp;
                        if (!parseHex4(cp)) return fail("bad \\u escape");
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (end - p >= 2 && p[0] == '\\' && p[1] == 'u') {
                                p += 2;
                                uint32_t lo;
                                if (!parseHex4(lo)) return fail("bad surrogate");
                                if (lo >= 0xDC00 && lo <= 0xDFFF)
                                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                else
                                    return fail("bad surrogate pair");
                            } else {
                                return fail("lone surrogate");
                            }
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            return fail("lone surrogate");
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("bad escape");
                }
            } else if (static_cast<unsigned char>(c) < 0x20) {
                return fail("control character in string");
            } else {
                out += c;
            }
        }
        return fail("unterminated string");
    }
    bool parseNumber(Json& out) {
        const char* start = p;
        if (p < end && *p == '-') ++p;
        while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        if (p < end && *p == '.') {
            ++p;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        }
        if (p < end && (*p == 'e' || *p == 'E')) {
            ++p;
            if (p < end && (*p == '+' || *p == '-')) ++p;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        }
        if (p == start) return fail("bad number");
        std::string s(start, p);
        char* e2 = nullptr;
        double v = std::strtod(s.c_str(), &e2);
        if (e2 == s.c_str()) return fail("bad number");
        out = Json(v);
        return true;
    }
    bool parseValue(Json& out) {
        if (++depth > 100) { --depth; return fail("nesting too deep"); }
        skipWs();
        bool ok = false;
        if (p >= end) {
            fail("unexpected end of input");
        } else if (*p == '{') {
            ++p;
            out = Json::object();
            skipWs();
            if (consume('}')) {
                ok = true;
            } else {
                while (true) {
                    skipWs();
                    std::string key;
                    if (!parseString(key)) break;
                    skipWs();
                    if (!consume(':')) { fail("expected ':'"); break; }
                    Json val;
                    if (!parseValue(val)) break;
                    out.set(key, std::move(val));
                    skipWs();
                    if (consume(',')) continue;
                    if (consume('}')) { ok = true; break; }
                    fail("expected ',' or '}'");
                    break;
                }
            }
        } else if (*p == '[') {
            ++p;
            out = Json::array();
            skipWs();
            if (consume(']')) {
                ok = true;
            } else {
                while (true) {
                    Json val;
                    if (!parseValue(val)) break;
                    out.push(std::move(val));
                    skipWs();
                    if (consume(',')) continue;
                    if (consume(']')) { ok = true; break; }
                    fail("expected ',' or ']'");
                    break;
                }
            }
        } else if (*p == '"') {
            std::string s;
            if (parseString(s)) { out = Json(std::move(s)); ok = true; }
        } else if (*p == 't') {
            if (expectLit("true")) { out = Json(true); ok = true; } else fail("bad literal");
        } else if (*p == 'f') {
            if (expectLit("false")) { out = Json(false); ok = true; } else fail("bad literal");
        } else if (*p == 'n') {
            if (expectLit("null")) { out = Json(); ok = true; } else fail("bad literal");
        } else if (*p == '-' || std::isdigit(static_cast<unsigned char>(*p))) {
            ok = parseNumber(out);
        } else {
            fail("unexpected character");
        }
        --depth;
        return ok;
    }
};

void escapeString(const std::string& s, std::string& out) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

void dumpInto(const Json& j, std::string& out, int indent, int level) {
    switch (j.type()) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += j.asBool() ? "true" : "false"; break;
        case Json::Type::Number: {
            double v = j.asNumber();
            if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 9e15) {
                char buf[32];
                std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(v));
                out += buf;
            } else {
                char buf[40];
                std::snprintf(buf, sizeof buf, "%.17g", v);
                out += buf;
            }
            break;
        }
        case Json::Type::String: escapeString(j.asString(), out); break;
        case Json::Type::Array: {
            const auto& a = j.asArray();
            if (a.empty()) { out += "[]"; break; }
            out += '[';
            for (size_t i = 0; i < a.size(); ++i) {
                if (i) out += ',';
                if (indent >= 0) {
                    out += '\n';
                    out.append(static_cast<size_t>(indent * (level + 1)), ' ');
                }
                dumpInto(a[i], out, indent, level + 1);
            }
            if (indent >= 0) {
                out += '\n';
                out.append(static_cast<size_t>(indent * level), ' ');
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            const auto& o = j.asObject();
            if (o.empty()) { out += "{}"; break; }
            out += '{';
            bool first = true;
            for (const auto& [k, v] : o) {
                if (!first) out += ',';
                first = false;
                if (indent >= 0) {
                    out += '\n';
                    out.append(static_cast<size_t>(indent * (level + 1)), ' ');
                }
                escapeString(k, out);
                out += ':';
                if (indent >= 0) out += ' ';
                dumpInto(v, out, indent, level + 1);
            }
            if (indent >= 0) {
                out += '\n';
                out.append(static_cast<size_t>(indent * level), ' ');
            }
            out += '}';
            break;
        }
    }
}

} // namespace

std::string Json::dump(int indent) const {
    std::string out;
    dumpInto(*this, out, indent, 0);
    return out;
}

bool Json::parse(const std::string& text, Json& out, std::string* error) {
    Parser ps{ text.data(), text.data() + text.size(), error, 0 };
    if (!ps.parseValue(out)) return false;
    ps.skipWs();
    if (ps.p != ps.end) {
        if (error) *error = "trailing characters";
        return false;
    }
    return true;
}

} // namespace aegis
