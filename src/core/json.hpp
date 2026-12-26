// Minimal JSON value, parser and writer (no external deps).
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace catui {

class Json {
public:
    using Array  = std::vector<Json>;
    using Object = std::map<std::string, Json>;

    Json() : v_(nullptr) {}
    Json(std::nullptr_t) : v_(nullptr) {}
    Json(bool b) : v_(b) {}
    Json(int i) : v_(double(i)) {}
    Json(int64_t i) : v_(double(i)) {}
    Json(uint32_t i) : v_(double(i)) {}
    Json(uint64_t i) : v_(double(i)) {}
    Json(float d) : v_(double(d)) {}
    Json(double d) : v_(d) {}
    Json(const char* s) : v_(std::string(s)) {}
    Json(std::string s) : v_(std::move(s)) {}
    Json(std::string_view s) : v_(std::string(s)) {}
    Json(Array a) : v_(std::make_shared<Array>(std::move(a))) {}
    Json(Object o) : v_(std::make_shared<Object>(std::move(o))) {}

    static Json array() { return Json(Array{}); }
    static Json object() { return Json(Object{}); }

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(v_); }
    bool is_bool() const { return std::holds_alternative<bool>(v_); }
    bool is_number() const { return std::holds_alternative<double>(v_); }
    bool is_string() const { return std::holds_alternative<std::string>(v_); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(v_); }
    bool is_object() const { return std::holds_alternative<std::shared_ptr<Object>>(v_); }

    bool as_bool(bool def = false) const { return is_bool() ? std::get<bool>(v_) : def; }
    double as_number(double def = 0) const { return is_number() ? std::get<double>(v_) : def; }
    int64_t as_int(int64_t def = 0) const { return is_number() ? int64_t(std::get<double>(v_)) : def; }
    const std::string& as_string() const;
    std::string str_or(const std::string& def) const { return is_string() ? std::get<std::string>(v_) : def; }

    Array& arr();
    const Array& arr() const;
    Object& obj();
    const Object& obj() const;

    // Object access (auto-promotes null to object on write).
    Json& operator[](const std::string& key);
    const Json& operator[](const std::string& key) const;  // returns null if missing
    bool has(const std::string& key) const;
    void push(Json v);
    size_t size() const;

    std::string dump(int indent = -1) const;
    static Json parse(std::string_view text);  // throws std::runtime_error

private:
    void dump_to(std::string& out, int indent, int depth) const;
    std::variant<std::nullptr_t, bool, double, std::string,
                 std::shared_ptr<Array>, std::shared_ptr<Object>> v_;
};

}  // namespace catui
