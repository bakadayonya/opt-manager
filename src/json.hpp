// opt-manager — minimal zero-dependency JSON parser/serializer.
//
// Supports the JSON subset actually needed by the config file:
//   - null, bool, number (int64/double), string
//   - array, object (string -> value, insertion order preserved)
// Includes proper string escaping and \uXXXX surrogate handling on parse.
#pragma once

#include <cstdint>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace om::json {

class Value;

using Null = std::nullptr_t;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

class Value {
 public:
  using Storage =
      std::variant<Null, bool, std::int64_t, double, std::string, Array, Object>;

  Value() : data_(Null{}) {}
  Value(std::nullptr_t) : data_(Null{}) {}
  Value(bool v) : data_(v) {}
  Value(int v) : data_(static_cast<std::int64_t>(v)) {}
  Value(std::int64_t v) : data_(v) {}
  Value(double v) : data_(v) {}
  Value(const char* v) : data_(std::string(v)) {}
  Value(std::string v) : data_(std::move(v)) {}
  Value(Array v) : data_(std::move(v)) {}
  Value(Object v) : data_(std::move(v)) {}

  enum class Type { Null, Bool, Int, Double, String, Array, Object };

  Type type() const {
    if (std::holds_alternative<Null>(data_)) return Type::Null;
    if (std::holds_alternative<bool>(data_)) return Type::Bool;
    if (std::holds_alternative<std::int64_t>(data_)) return Type::Int;
    if (std::holds_alternative<double>(data_)) return Type::Double;
    if (std::holds_alternative<std::string>(data_)) return Type::String;
    if (std::holds_alternative<Array>(data_)) return Type::Array;
    return Type::Object;
  }

  bool is_null() const { return type() == Type::Null; }
  bool is_bool() const { return type() == Type::Bool; }
  bool is_number() const { return type() == Type::Int || type() == Type::Double; }
  bool is_string() const { return type() == Type::String; }
  bool is_array() const { return type() == Type::Array; }
  bool is_object() const { return type() == Type::Object; }

  bool as_bool() const { return std::get<bool>(data_); }
  std::int64_t as_int() const {
    if (std::holds_alternative<std::int64_t>(data_)) return std::get<std::int64_t>(data_);
    if (std::holds_alternative<double>(data_))
      return static_cast<std::int64_t>(std::get<double>(data_));
    throw std::runtime_error("JSON value is not a number");
  }
  double as_double() const {
    if (std::holds_alternative<double>(data_)) return std::get<double>(data_);
    if (std::holds_alternative<std::int64_t>(data_))
      return static_cast<double>(std::get<std::int64_t>(data_));
    throw std::runtime_error("JSON value is not a number");
  }
  const std::string& as_string() const { return std::get<std::string>(data_); }
  const Array& as_array() const { return std::get<Array>(data_); }
  const Object& as_object() const { return std::get<Object>(data_); }

  // Convenience object accessors (returning defaults instead of throwing).
  const Value* find(const std::string& key) const {
    if (!is_object()) return nullptr;
    const auto& o = std::get<Object>(data_);
    auto it = o.find(key);
    return it == o.end() ? nullptr : &it->second;
  }
  std::optional<std::string> get_string(const std::string& key) const {
    const Value* v = find(key);
    if (v && v->is_string()) return v->as_string();
    return std::nullopt;
  }
  std::optional<std::int64_t> get_int(const std::string& key) const {
    const Value* v = find(key);
    if (v && v->is_number()) return v->as_int();
    return std::nullopt;
  }

  // Object builder helpers (usable before construction completes).
  void set(const std::string& key, Value v) {
    std::get<Object>(data_)[key] = std::move(v);
  }
  void push(Value v) { std::get<Array>(data_).push_back(std::move(v)); }

 private:
  Storage data_;
};

// ---- Serialization ---------------------------------------------------------

namespace detail {

inline std::string escape(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += c;
        }
    }
  }
  return out;
}

inline std::string dump_number(const Value& v) {
  if (v.type() == Value::Type::Int) return std::to_string(v.as_int());
  double d = v.as_double();
  if (std::isnan(d) || std::isinf(d)) return "null";
  if (d == std::floor(d) && std::abs(d) < 1e15) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f", d);
    return buf;
  }
  char buf[40];
  std::snprintf(buf, sizeof(buf), "%.17g", d);
  return buf;
}

inline void dump_impl(const Value& v, std::string& out, int indent, int depth) {
  auto pad = [&](int d) { out.append(static_cast<size_t>(indent) * d, ' '); };

  switch (v.type()) {
    case Value::Type::Null: out += "null"; break;
    case Value::Type::Bool: out += v.as_bool() ? "true" : "false"; break;
    case Value::Type::Int:
    case Value::Type::Double: out += dump_number(v); break;
    case Value::Type::String: out += '"' + escape(v.as_string()) + '"'; break;
    case Value::Type::Array: {
      const auto& a = v.as_array();
      if (a.empty()) { out += "[]"; break; }
      out += '[';
      for (size_t i = 0; i < a.size(); ++i) {
        if (i) out += ',';
        out += '\n';
        pad(depth + 1);
        dump_impl(a[i], out, indent, depth + 1);
      }
      out += '\n';
      pad(depth);
      out += ']';
      break;
    }
    case Value::Type::Object: {
      const auto& o = v.as_object();
      if (o.empty()) { out += "{}"; break; }
      out += '{';
      bool first = true;
      for (const auto& [k, val] : o) {
        if (!first) out += ',';
        first = false;
        out += '\n';
        pad(depth + 1);
        out += '"' + escape(k) + "\": ";
        dump_impl(val, out, indent, depth + 1);
      }
      out += '\n';
      pad(depth);
      out += '}';
      break;
    }
  }
}

}  // namespace detail

inline std::string dump(const Value& v, int indent = 2) {
  std::string out;
  detail::dump_impl(v, out, indent, 0);
  return out;
}

// ---- Parsing ---------------------------------------------------------------

namespace detail {

class Parser {
 public:
  explicit Parser(std::string_view s) : s_(s) {}

  Value parse() {
    Value v = parse_value();
    skip_ws();
    if (pos_ != s_.size())
      fail("unexpected trailing characters");
    return v;
  }

 private:
  std::string_view s_;
  size_t pos_ = 0;

  [[noreturn]] void fail(const std::string& msg) const {
    throw std::runtime_error("JSON parse error at offset " + std::to_string(pos_) +
                             ": " + msg);
  }

  void skip_ws() {
    while (pos_ < s_.size() &&
           (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' ||
            s_[pos_] == '\r'))
      ++pos_;
  }

  char peek() {
    skip_ws();
    return pos_ < s_.size() ? s_[pos_] : '\0';
  }

  char get() {
    skip_ws();
    if (pos_ >= s_.size()) fail("unexpected end of input");
    return s_[pos_++];
  }

  bool consume(char c) {
    skip_ws();
    if (pos_ < s_.size() && s_[pos_] == c) {
      ++pos_;
      return true;
    }
    return false;
  }

  void expect(char c) {
    if (!consume(c)) fail(std::string("expected '") + c + "'");
  }

  Value parse_value() {
    char c = peek();
    switch (c) {
      case 'n': expect_literal("null"); return Value{Null{}};
      case 't': expect_literal("true"); return Value{true};
      case 'f': expect_literal("false"); return Value{false};
      case '"': return Value{parse_string()};
      case '[': return parse_array();
      case '{': return parse_object();
      default:
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c)))
          return parse_number();
        fail("unexpected character");
    }
  }

  void expect_literal(std::string_view lit) {
    if (s_.substr(pos_, lit.size()) != lit)
      fail(std::string("expected '") + std::string(lit) + "'");
    pos_ += lit.size();
  }

  std::string parse_string() {
    expect('"');
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) fail("unterminated string");
      char c = s_[pos_++];
      if (c == '"') break;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (pos_ >= s_.size()) fail("unterminated escape");
      char e = s_[pos_++];
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': out += parse_unicode_escape(); break;
        default: fail("invalid escape sequence");
      }
    }
    return out;
  }

  std::string parse_unicode_escape() {
    auto hex4 = [&]() -> uint32_t {
      if (pos_ + 4 > s_.size()) fail("truncated \\u escape");
      uint32_t v = 0;
      for (int i = 0; i < 4; ++i) {
        char c = s_[pos_++];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
        else fail("invalid \\u hex digit");
      }
      return v;
    };

    uint32_t cp = hex4();
    // UTF-16 surrogate pair.
    if (cp >= 0xD800 && cp <= 0xDBFF) {
      if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u')
        fail("unpaired high surrogate");
      pos_ += 2;
      uint32_t lo = hex4();
      if (lo < 0xDC00 || lo > 0xDFFF) fail("invalid low surrogate");
      cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
      fail("unpaired low surrogate");
    }

    // Encode code point as UTF-8.
    std::string out;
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
    return out;
  }

  Value parse_number() {
    size_t start = pos_;
    if (peek() == '-') ++pos_;
    while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
      ++pos_;
    bool is_double = false;
    if (pos_ < s_.size() && s_[pos_] == '.') {
      is_double = true;
      ++pos_;
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
        ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      is_double = true;
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
        ++pos_;
    }
    std::string tok(s_.substr(start, pos_ - start));
    if (tok.empty() || tok == "-") fail("invalid number");
    try {
      if (is_double) return Value{std::stod(tok)};
      size_t consumed = 0;
      long long ll = std::stoll(tok, &consumed);
      if (consumed == tok.size()) return Value{static_cast<std::int64_t>(ll)};
    } catch (const std::exception&) {
    }
    return Value{std::stod(tok)};
  }

  Value parse_array() {
    expect('[');
    Array a;
    skip_ws();
    if (consume(']')) return Value{std::move(a)};
    while (true) {
      a.push_back(parse_value());
      skip_ws();
      if (consume(']')) break;
      expect(',');
    }
    return Value{std::move(a)};
  }

  Value parse_object() {
    expect('{');
    Object o;
    skip_ws();
    if (consume('}')) return Value{std::move(o)};
    while (true) {
      skip_ws();
      std::string key = parse_string();
      expect(':');
      o.emplace(std::move(key), parse_value());
      skip_ws();
      if (consume('}')) break;
      expect(',');
    }
    return Value{std::move(o)};
  }
};

}  // namespace detail

inline Value parse(std::string_view s) { return detail::Parser(s).parse(); }

}  // namespace om::json
