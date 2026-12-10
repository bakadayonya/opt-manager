// opt-manager — minimal zero-dependency JSON value type + parser/serializer.
//
// The value type lives here (header); the recursive-descent parser and
// serializer live in json.cpp. Parsing reports errors via std::expected.
#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace om::json {

class Value;

using Null = std::nullptr_t;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value, std::less<>>;

class Value {
 public:
  using Storage =
      std::variant<Null, bool, std::int64_t, double, std::string, Array, Object>;

  enum class Type { Null, Bool, Int, Double, String, Array, Object };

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

  [[nodiscard]] Type type() const;

  [[nodiscard]] bool is_null() const { return type() == Type::Null; }
  [[nodiscard]] bool is_bool() const { return type() == Type::Bool; }
  [[nodiscard]] bool is_number() const {
    return type() == Type::Int || type() == Type::Double;
  }
  [[nodiscard]] bool is_string() const { return type() == Type::String; }
  [[nodiscard]] bool is_array() const { return type() == Type::Array; }
  [[nodiscard]] bool is_object() const { return type() == Type::Object; }

  [[nodiscard]] bool as_bool() const;
  [[nodiscard]] std::int64_t as_int() const;
  [[nodiscard]] double as_double() const;
  [[nodiscard]] const std::string& as_string() const;
  [[nodiscard]] const Array& as_array() const;
  [[nodiscard]] const Object& as_object() const;

  // Object helpers (non-throwing lookups, std::optional results).
  [[nodiscard]] const Value* find(std::string_view key) const;
  [[nodiscard]] std::optional<std::string> get_string(std::string_view key) const;
  [[nodiscard]] std::optional<std::int64_t> get_int(std::string_view key) const;

  // Builder helpers.
  void set(std::string key, Value v);
  void push(Value v);

 private:
  Storage data_;
};

struct ParseError {
  std::size_t offset = 0;
  std::string message;

  [[nodiscard]] std::string what() const;
};

// Parse a JSON document. Returns the value, or a ParseError describing the
// first failure (with byte offset).
[[nodiscard]] std::expected<Value, ParseError> parse(std::string_view text);

// Serialize to pretty-printed JSON (indent spaces per level).
[[nodiscard]] std::string dump(const Value& v, int indent = 2);

}  // namespace om::json
