#include "Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace cx {

Json Json::Array(std::vector<Json> items) {
  Json j;
  j.t_ = Type::Array;
  j.arr_ = std::move(items);
  return j;
}

Json Json::Object(std::initializer_list<std::pair<const char*, Json>> kv) {
  Json j;
  j.t_ = Type::Object;
  for (auto& p : kv) j.set(p.first, p.second);
  return j;
}

const std::string& Json::asString() const {
  static const std::string empty;
  return t_ == Type::String ? s_ : empty;
}

const Json& Json::operator[](std::string_view key) const {
  static const Json null;
  if (t_ != Type::Object) return null;
  for (size_t i = 0; i < keys_.size(); ++i)
    if (keys_[i] == key) return vals_[i];
  return null;
}

bool Json::has(std::string_view key) const {
  if (t_ != Type::Object) return false;
  for (auto& k : keys_)
    if (k == key) return true;
  return false;
}

Json& Json::set(std::string_view key, Json v) {
  if (t_ != Type::Object) {
    *this = Json();
    t_ = Type::Object;
  }
  for (size_t i = 0; i < keys_.size(); ++i)
    if (keys_[i] == key) return vals_[i] = std::move(v);
  keys_.emplace_back(key);
  vals_.push_back(std::move(v));
  return vals_.back();
}

static void escape(std::string& out, const std::string& s) {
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
          char b[8];
          snprintf(b, sizeof b, "\\u%04x", c);
          out += b;
        } else {
          out += (char)c;
        }
    }
  }
  out += '"';
}

void Json::dumpTo(std::string& out) const {
  switch (t_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += b_ ? "true" : "false"; break;
    case Type::Number: {
      char b[40];
      if (std::isfinite(n_) && std::floor(n_) == n_ && std::fabs(n_) < 9e15) snprintf(b, sizeof b, "%lld", (long long)n_);
      else if (std::isfinite(n_)) snprintf(b, sizeof b, "%.17g", n_);
      else snprintf(b, sizeof b, "null");
      out += b;
      break;
    }
    case Type::String: escape(out, s_); break;
    case Type::Array:
      out += '[';
      for (size_t i = 0; i < arr_.size(); ++i) {
        if (i) out += ',';
        arr_[i].dumpTo(out);
      }
      out += ']';
      break;
    case Type::Object:
      out += '{';
      for (size_t i = 0; i < keys_.size(); ++i) {
        if (i) out += ',';
        escape(out, keys_[i]);
        out += ':';
        vals_[i].dumpTo(out);
      }
      out += '}';
      break;
  }
}

std::string Json::dump() const {
  std::string out;
  dumpTo(out);
  return out;
}

namespace {
struct Parser {
  std::string_view s;
  size_t i = 0;
  int depth = 0;

  void ws() {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
  }
  bool lit(const char* w) {
    size_t n = strlen(w);
    if (s.substr(i, n) != w) return false;
    i += n;
    return true;
  }
  static void utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) { out += (char)(0xC0 | cp >> 6); out += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { out += (char)(0xE0 | cp >> 12); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
    else { out += (char)(0xF0 | cp >> 18); out += (char)(0x80 | (cp >> 12 & 63)); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
  }
  bool hex4(uint32_t& v) {
    if (i + 4 > s.size()) return false;
    v = 0;
    for (int k = 0; k < 4; ++k) {
      char c = s[i++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= c - '0';
      else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
      else return false;
    }
    return true;
  }
  bool str(std::string& out) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
      char c = s[i++];
      if (c == '"') return true;
      if ((unsigned char)c < 0x20) return false;
      if (c != '\\') { out += c; continue; }
      if (i >= s.size()) return false;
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
          uint32_t cp;
          if (!hex4(cp)) return false;
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            uint32_t lo;
            if (!lit("\\u") || !hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          utf8(out, cp);
          break;
        }
        default: return false;
      }
    }
    return false;
  }
  bool value(Json& out) {
    if (++depth > 64) return false;
    ws();
    if (i >= s.size()) return false;
    char c = s[i];
    bool ok = true;
    if (c == '{') {
      ++i;
      out = Json::Object();
      ws();
      if (i < s.size() && s[i] == '}') { ++i; --depth; return true; }
      for (;;) {
        ws();
        std::string k;
        if (!str(k)) return false;
        ws();
        if (i >= s.size() || s[i++] != ':') return false;
        Json v;
        if (!value(v)) return false;
        out.set(k, std::move(v));
        ws();
        if (i < s.size() && s[i] == ',') { ++i; continue; }
        if (i < s.size() && s[i] == '}') { ++i; break; }
        return false;
      }
    } else if (c == '[') {
      ++i;
      out = Json::Array();
      ws();
      if (i < s.size() && s[i] == ']') { ++i; --depth; return true; }
      for (;;) {
        Json v;
        if (!value(v)) return false;
        out.push(std::move(v));
        ws();
        if (i < s.size() && s[i] == ',') { ++i; continue; }
        if (i < s.size() && s[i] == ']') { ++i; break; }
        return false;
      }
    } else if (c == '"') {
      std::string v;
      ok = str(v);
      out = Json(std::move(v));
    } else if (lit("true")) out = Json(true);
    else if (lit("false")) out = Json(false);
    else if (lit("null")) out = Json();
    else {
      size_t st = i;
      if (s[i] == '-') ++i;
      while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) ++i;
      if (st == i) return false;
      std::string num(s.substr(st, i - st));
      char* end = nullptr;
      double d = strtod(num.c_str(), &end);
      if (!end || *end) return false;
      out = Json(d);
    }
    --depth;
    return ok;
  }
};
}  // namespace

bool Json::Parse(std::string_view text, Json& out) {
  Parser p{text};
  if (!p.value(out)) return false;
  p.ws();
  return p.i == text.size();
}

}  // namespace cx
