// ---------------------------------------------------------------------------
// File:        core/config/value.h
// Created:     2026-12-14
// Description: Plain data tree (bool, int, double, string, list, object) produced from a
//              Lua config file, with deep merge. No Lua object ever escapes into it.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace phone::config {

// A plain data tree produced from a Lua config file. No Lua state, function or
// userdata ever escapes into it. An object keeps keys in insertion order.
class Value {
 public:
  enum class Kind { Bool, Int, Double, String, List, Object };

  static Value makeBool(bool v);
  static Value makeInt(std::int64_t v);
  static Value makeDouble(double v);
  static Value makeString(std::string v);
  static Value makeList();
  static Value makeObject();

  Kind kind() const noexcept { return kind_; }
  bool asBool() const noexcept { return bool_; }
  std::int64_t asInt() const noexcept { return int_; }
  double asDouble() const noexcept { return double_; }
  const std::string& asString() const noexcept { return string_; }

  // List elements, or object values (parallel to keys()).
  const std::vector<Value>& items() const noexcept { return items_; }
  const std::vector<std::string>& keys() const noexcept { return keys_; }

  void push(Value v);                         // list only
  void set(std::string key, Value v);         // object only; replaces an existing key
  const Value* find(std::string_view key) const noexcept;  // object only

  // Objects merge key by key (recursively); anything else is replaced by `overlay`.
  static Value merge(const Value& base, const Value& overlay);

  bool operator==(const Value&) const = default;

 private:
  Kind kind_{Kind::Object};
  bool bool_{false};
  std::int64_t int_{0};
  double double_{0};
  std::string string_;
  std::vector<Value> items_;
  std::vector<std::string> keys_;
};

}  // namespace phone::config
