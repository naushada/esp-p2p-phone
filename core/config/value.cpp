#include "config/value.h"

namespace phone::config {

Value Value::makeBool(bool v) {
  Value x;
  x.kind_ = Kind::Bool;
  x.bool_ = v;
  return x;
}
Value Value::makeInt(std::int64_t v) {
  Value x;
  x.kind_ = Kind::Int;
  x.int_ = v;
  return x;
}
Value Value::makeDouble(double v) {
  Value x;
  x.kind_ = Kind::Double;
  x.double_ = v;
  return x;
}
Value Value::makeString(std::string v) {
  Value x;
  x.kind_ = Kind::String;
  x.string_ = std::move(v);
  return x;
}
Value Value::makeList() {
  Value x;
  x.kind_ = Kind::List;
  return x;
}
Value Value::makeObject() { return Value{}; }

void Value::push(Value v) {
  if (kind_ == Kind::List) items_.push_back(std::move(v));
}

void Value::set(std::string key, Value v) {
  if (kind_ != Kind::Object) return;
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    if (keys_[i] == key) {
      items_[i] = std::move(v);
      return;
    }
  }
  keys_.push_back(std::move(key));
  items_.push_back(std::move(v));
}

const Value* Value::find(std::string_view key) const noexcept {
  if (kind_ != Kind::Object) return nullptr;
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    if (keys_[i] == key) return &items_[i];
  }
  return nullptr;
}

Value Value::merge(const Value& base, const Value& overlay) {
  if (base.kind_ != Kind::Object || overlay.kind_ != Kind::Object) return overlay;
  Value out = base;
  for (std::size_t i = 0; i < overlay.keys_.size(); ++i) {
    const Value* existing = out.find(overlay.keys_[i]);
    out.set(overlay.keys_[i], existing ? merge(*existing, overlay.items_[i]) : overlay.items_[i]);
  }
  return out;
}

}  // namespace phone::config
