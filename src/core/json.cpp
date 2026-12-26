#include "core/json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace catui {

static const Json kNull;
static const std::string kEmpty;

const std::string& Json::as_string() const {
    return is_string() ? std::get<std::string>(v_) : kEmpty;
}

Json::Array& Json::arr() {
    if (is_null()) v_ = std::make_shared<Array>();
    if (!is_array()) throw std::runtime_error("json: not an array");
    return *std::get<std::shared_ptr<Array>>(v_);
}
const Json::Array& Json::arr() const {
    static const Array empty;
    return is_array() ? *std::get<std::shared_ptr<Array>>(v_) : empty;
}
Json::Object& Json::obj() {
    if (is_null()) v_ = std::make_shared<Object>();
    if (!is_object()) throw std::runtime_error("json: not an object");
    return *std::get<std::shared_ptr<Object>>(v_);
}
const Json::Object& Json::obj() const {
    static const Object empty;
    return is_object() ? *std::get<std::shared_ptr<Object>>(v_) : empty;
}

Json& Json::operator[](const std::string& key) { return obj()[key]; }
const Json& Json::operator[](const std::string& key) const {
    if (!is_object()) return kNull;
    auto& o = obj();
    auto it = o.find(key);
    return it == o.end() ? kNull : it->second;
}
bool Json::has(const std::string& key) const { return is_object() && obj().count(key) > 0; }
void Json::push(Json v) { arr().push_back(std::move(v)); }
size_t Json::size() const {
    if (is_array()) return arr().size();
    if (is_object()) return obj().size();
    return 0;
}

static void write_string(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out += char(c);
        }
    }
    out += '"';
}

void Json::dump_to(std::string& out, int indent, int depth) const {
    auto nl = [&](int d) {
        if (indent < 0) return;
        out += '\n';
        out.append(size_t(indent * d), ' ');
    };
    if (is_null()) out += "null";
    else if (is_bool()) out += as_bool() ? "true" : "false";
    else if (is_number()) {
        double d = as_number();
        if (!std::isfinite(d)) { out += "null"; return; }
        char buf[32];
        if (d == std::floor(d) && std::fabs(d) < 1e15) std::snprintf(buf, sizeof buf, "%lld", (long long)d);
        else {
            // Print floats in their shortest exact form (0.6, not 0.600000024).
            std::snprintf(buf, sizeof buf, "%.9g", d);
            if (double(float(d)) == d)
                for (int prec = 6; prec < 9; ++prec) {
                    char b2[32];
                    std::snprintf(b2, sizeof b2, "%.*g", prec, d);
                    if (float(std::strtod(b2, nullptr)) == float(d)) { std::memcpy(buf, b2, sizeof buf); break; }
                }
        }
        out += buf;
    } else if (is_string()) write_string(out, as_string());
    else if (is_array()) {
        auto& a = arr();
        out += '[';
        for (size_t i = 0; i < a.size(); ++i) {
            if (i) out += ',';
            nl(depth + 1);
            a[i].dump_to(out, indent, depth + 1);
        }
        if (!a.empty()) nl(depth);
        out += ']';
    } else {
        auto& o = obj();
        out += '{';
        bool first = true;
        for (auto& [k, v] : o) {
            if (!first) out += ',';
            first = false;
            nl(depth + 1);
            write_string(out, k);
            out += indent < 0 ? ":" : ": ";
            v.dump_to(out, indent, depth + 1);
        }
        if (!o.empty()) nl(depth);
        out += '}';
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dump_to(out, indent, 0);
    return out;
}

namespace {
struct Parser {
    std::string_view s;
    size_t i = 0;
    int deep = 0;  // Limit the nesting depth, data from the network could overflow the stack.
    static constexpr int kDeepest = 64;

    [[noreturn]] void fail(const char* msg) {
        throw std::runtime_error(std::string("json parse error at ") + std::to_string(i) + ": " + msg);
    }
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }

    Json value() {
        ws();
        if (i >= s.size()) fail("unexpected end");
        char c = s[i];
        if (c == '{' || c == '[') {
            if (++deep > kDeepest) fail("too deep");
            Json v = c == '{' ? object() : array();
            return --deep, v;
        }
        if (c == '"') return Json(string());
        if (s.substr(i, 4) == "true") { i += 4; return Json(true); }
        if (s.substr(i, 5) == "false") { i += 5; return Json(false); }
        if (s.substr(i, 4) == "null") { i += 4; return Json(); }
        return number();
    }
    Json object() {
        ++i;
        Json o = Json::object();
        if (eat('}')) return o;
        do {
            ws();
            if (i >= s.size() || s[i] != '"') fail("expected key");
            std::string k = string();
            if (!eat(':')) fail("expected ':'");
            o[k] = value();
        } while (eat(','));
        if (!eat('}')) fail("expected '}'");
        return o;
    }
    Json array() {
        ++i;
        Json a = Json::array();
        if (eat(']')) return a;
        do { a.push(value()); } while (eat(','));
        if (!eat(']')) fail("expected ']'");
        return a;
    }
    static void utf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
        else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
    }
    uint32_t hex4() {
        if (i + 4 > s.size()) fail("bad \\u escape");
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            char h = s[i++];
            v <<= 4;
            if (h >= '0' && h <= '9') v |= uint32_t(h - '0');
            else if (h >= 'a' && h <= 'f') v |= uint32_t(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v |= uint32_t(h - 'A' + 10);
            else fail("bad hex digit");
        }
        return v;
    }
    std::string string() {
        ++i;
        std::string out;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) fail("bad escape");
            char e = s[i++];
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
                    uint32_t cp = hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF && s.substr(i, 2) == "\\u") {
                        i += 2;
                        uint32_t lo = hex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(out, cp);
                    break;
                }
                default: fail("bad escape");
            }
        }
        if (i >= s.size()) fail("unterminated string");
        ++i;
        return out;
    }
    Json number() {
        size_t start = i;
        if (s[i] == '-') ++i;
        while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) ++i;
        if (start == i) fail("unexpected character");
        return Json(std::stod(std::string(s.substr(start, i - start))));
    }
};
}  // namespace

Json Json::parse(std::string_view text) {
    Parser p{text};
    Json v = p.value();
    p.ws();
    if (p.i != text.size()) p.fail("trailing characters");
    return v;
}

}  // namespace catui
