#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace aegis {

// Minimal JSON value type used for AEGIS profile storage (settings, history,
// bookmarks, sessions, download metadata). Deliberately dependency-free so the
// browser needs no third-party libraries for its own data.
//
// Object keys are stored in std::map (sorted), which keeps serialized files
// deterministic and diff-friendly.
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool v) : type_(Type::Bool), bool_(v) {}
    Json(int v) : type_(Type::Number), num_(v) {}
    Json(int64_t v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(double v) : type_(Type::Number), num_(v) {}
    Json(const char* v) : type_(Type::String), str_(v) {}
    Json(const std::string& v) : type_(Type::String), str_(v) {}
    Json(std::string&& v) : type_(Type::String), str_(std::move(v)) {}

    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool dflt = false) const { return type_ == Type::Bool ? bool_ : dflt; }
    double asNumber(double dflt = 0.0) const { return type_ == Type::Number ? num_ : dflt; }
    int64_t asInt(int64_t dflt = 0) const {
        return type_ == Type::Number ? static_cast<int64_t>(num_) : dflt;
    }
    const std::string& asString() const { return str_; }
    std::string asString(const std::string& dflt) const {
        return type_ == Type::String ? str_ : dflt;
    }
    const std::vector<Json>& asArray() const { return arr_; }
    const std::map<std::string, Json>& asObject() const { return obj_; }

    const Json* find(const std::string& key) const {
        if (type_ != Type::Object) return nullptr;
        auto it = obj_.find(key);
        return it == obj_.end() ? nullptr : &it->second;
    }
    Json* find(const std::string& key) {
        if (type_ != Type::Object) return nullptr;
        auto it = obj_.find(key);
        return it == obj_.end() ? nullptr : &it->second;
    }
    void set(const std::string& key, Json value) {
        if (type_ != Type::Object) { type_ = Type::Object; obj_.clear(); }
        obj_[key] = std::move(value);
    }
    void push(Json value) {
        if (type_ != Type::Array) { type_ = Type::Array; arr_.clear(); }
        arr_.push_back(std::move(value));
    }
    void erase(const std::string& key) { obj_.erase(key); }
    size_t size() const {
        if (type_ == Type::Array) return arr_.size();
        if (type_ == Type::Object) return obj_.size();
        return 0;
    }

    // indent < 0 produces compact output; otherwise pretty-print with that
    // many spaces per level.
    std::string dump(int indent = -1) const;
    static bool parse(const std::string& text, Json& out, std::string* error = nullptr);

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0.0;
    std::string str_;
    std::vector<Json> arr_;
    std::map<std::string, Json> obj_;
};

} // namespace aegis
