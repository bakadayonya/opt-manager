#include "json.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace om::json {

// ---- Value accessors -------------------------------------------------------

Value::Type Value::type() const {
  if (std::holds_alternative<Null>(data_)) return Type::Null;
  if (std::holds_alternative<bool>(data_)) return Type::Bool;
  if (std::holds_alternative<std::int64_t>(data_)) return Type::Int;
  if (std::holds_alternative<double>(data_)) return Type::Double;
  if (std::holds_alternative<std::string>(data_)) return Type::String;
  if (std::holds_alternative<Array>(data_)) return Type::Array;
  return Type::Object;
}

bool Value::as_bool() const { return std::get<bool>(data_); }

std::int64_t Value::as_int() const {
  if (std::holds_alternative<std::int64_t>(data_)) return std::get<std::int64_t>(data_);
  if (std::holds_alternative<double>(data_))
    return static_cast<std::int64_t>(std::get<double>(data_));
  throw std::runtime_error("JSON value is not a number");
}

double Value::as_double() const {
  if (std::holds_alternative<double>(data_)) return std::get<double>(data_);
  if (std::holds_alternative<std::int64_t>(data_))
    return static_cast<double>(std::get<std::int64_t>(data_));
  throw std::runtime_error("JSON value is not a number");
}

const std::string& Value::as_string() const { return std::get<std::string>(data_); }
const Array& Value::as_array() const { return std::get<Array>(data_); }
const Object& Value::as_object() const { return std::get<Object>(data_); }

const Value* Value::find(std::string_view key) const {
  if (!is_object()) return nullptr;
  const auto& o = std::get<Object>(data_);
  auto it = o.find(key);
  return it == o.end() ? nullptr : &it->second;
}

std::optional<std::string> Value::get_string(std::string_view key) const {
  const Value* v = find(key);
  if (v && v->is_string()) return v->as_string();
  return std::nullopt;
}

std::optional<std::int64_t> Value::get_int(std::string_view key) const {
  const Value* v = find(key);
  if (v && v->is_number()) return v->as_int();
  return std::nullopt;
}

void Value::set(std::string key, Value v) {
  std::get<Object>(data_)[std::move(key)] = std::move(v);
}

void Value::push(Value v) { std::get<Array>(data_).push_back(std::move(v)); }

// ---- Serialization ---------------------------------------------------------

namespace {

std::string escape(std::string_view s) {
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
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
          out += buf;
        } else {
          out += c;
        }
    }
  }
  return out;
}

std::string dump_number(const Value& v) {
  if (v.type() == Value::Type::Int) return std::to_string(v.as_int());
  const double d = v.as_double();
  if (!std::isfinite(d)) return "null";
  if (d == std::floor(d) && std::abs(d) < 1e15) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f", d);
    return buf;
  }
  char buf[40];
  std::snprintf(buf, sizeof(buf), "%.17g", d);
  return buf;
}

void dump_impl(const Value& v, std::string& out, int indent, int depth) {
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

}  // namespace

std::string dump(const Value& v, int indent) {
  std::string out;
  dump_impl(v, out, indent, 0);
  return out;
}

// ---- Parsing ---------------------------------------------------------------

namespace {

class Parser {
 public:
  explicit Parser(std::string_view s) : s_(s) {}

  Value parse() {
    Value v = parse_value();
    skip_ws();
    if (pos_ != s_.size()) fail("unexpected trailing characters");
    return v;
  }

 private:
  std::string_view s_;
  size_t pos_ = 0;

  [[noreturn]] void fail(std::string_view msg) const {
    throw ParseError{pos_, std::string(msg)};
  }

  void skip_ws() {
    while (pos_ < s_.size()) {
      const char c = s_[pos_];
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
      ++pos_;
    }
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
    const char c = peek();
    switch (c) {
      case 'n': expect_literal("null"); return Value{Null{}};
      case 't': expect_literal("true"); return Value{true};
      case 'f': expect_literal("false"); return Value{false};
      case '"': return Value{parse_string()};
      case '[': return parse_array();
      case '{': return parse_object();
      default:
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        fail("unexpected character");
    }
  }

  void expect_literal(std::string_view lit) {
    if (s_.substr(pos_, lit.size()) != lit) {
      fail(std::string("expected '") + std::string(lit) + "'");
    }
    pos_ += lit.size();
  }

  std::string parse_string() {
    expect('"');
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) fail("unterminated string");
      const char c = s_[pos_++];
      if (c == '"') break;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (pos_ >= s_.size()) fail("unterminated escape");
      const char e = s_[pos_++];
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
    auto hex4 = [&]() -> std::uint32_t {
      if (pos_ + 4 > s_.size()) fail("truncated \\u escape");
      std::uint32_t v = 0;
      for (int i = 0; i < 4; ++i) {
        const char c = s_[pos_++];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
        else fail("invalid \\u hex digit");
      }
      return v;
    };

    std::uint32_t cp = hex4();
    if (cp >= 0xD800 && cp <= 0xDBFF) {
      if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u')
        fail("unpaired high surrogate");
      pos_ += 2;
      const std::uint32_t lo = hex4();
      if (lo < 0xDC00 || lo > 0xDFFF) fail("invalid low surrogate");
      cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
      fail("unpaired low surrogate");
    }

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
    const size_t start = pos_;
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

    const std::string_view tok = s_.substr(start, pos_ - start);
    if (tok.empty() || tok == "-") fail("invalid number");

    if (!is_double) {
      std::int64_t ival = 0;
      auto [ptr, ec] = std::from_chars(tok.data(), tok.data() + tok.size(), ival);
      if (ec == std::errc{} && ptr == tok.data() + tok.size()) return Value{ival};
    }
    double dval = 0;
    auto [ptr, ec] = std::from_chars(tok.data(), tok.data() + tok.size(), dval);
    if (ec == std::errc{} && ptr == tok.data() + tok.size()) return Value{dval};
    fail("invalid number");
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

}  // namespace

std::string ParseError::what() const {
  return "JSON parse error at offset " + std::to_string(offset) + ": " + message;
}

std::expected<Value, ParseError> parse(std::string_view text) {
  try {
    return Parser(text).parse();
  } catch (const ParseError& e) {
    return std::unexpected(e);
  }
}

}  // namespace om::json
