#pragma once
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

/** Small JSON value type with parser and serializer (UTF-8). */
class Json {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool v) : t_(Type::Bool), b_(v) {}
  Json(int v) : t_(Type::Number), n_(v) {}
  Json(int64_t v) : t_(Type::Number), n_((double)v) {}
  Json(uint64_t v) : t_(Type::Number), n_((double)v) {}
  Json(double v) : t_(Type::Number), n_(v) {}
  Json(const char* v) : t_(Type::String), s_(v) {}
  Json(std::string v) : t_(Type::String), s_(std::move(v)) {}
  Json(std::string_view v) : t_(Type::String), s_(v) {}

  static Json Array(std::vector<Json> items = {});
  static Json Object(std::initializer_list<std::pair<const char*, Json>> kv = {});

  Type type() const { return t_; }
  bool isNull() const { return t_ == Type::Null; }
  bool isObject() const { return t_ == Type::Object; }
  bool isArray() const { return t_ == Type::Array; }
  bool isString() const { return t_ == Type::String; }

  bool asBool(bool def = false) const { return t_ == Type::Bool ? b_ : def; }
  double asNumber(double def = 0) const { return t_ == Type::Number ? n_ : def; }
  int64_t asInt(int64_t def = 0) const { return t_ == Type::Number ? (int64_t)n_ : def; }
  const std::string& asString() const;
  std::string str(std::string_view key) const { return (*this)[key].asString(); }

  const std::vector<Json>& items() const { return arr_; }
  void push(Json v) { arr_.push_back(std::move(v)); }

  const Json& operator[](std::string_view key) const;
  bool has(std::string_view key) const;
  Json& set(std::string_view key, Json v);

  std::string dump() const;
  static bool Parse(std::string_view text, Json& out);

 private:
  void dumpTo(std::string& out) const;
  Type t_ = Type::Null;
  bool b_ = false;
  double n_ = 0;
  std::string s_;
  std::vector<Json> arr_;
  std::vector<std::string> keys_;
  std::vector<Json> vals_;
};

}  // namespace cx
