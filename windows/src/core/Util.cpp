#include "Platform.h"
#include "Util.h"

#include <appmodel.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <shlobj.h>

#include <chrono>
#include <cstdio>

namespace cx {

std::wstring Widen(std::string_view s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring out(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
  return out;
}

std::string Narrow(std::wstring_view s) {
  if (s.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
  std::string out(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
  return out;
}

std::string RandomBytes(size_t n) {
  std::string out(n, '\0');
  BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(out.data()), (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  return out;
}

std::string HexEncode(std::string_view bytes, bool upper) {
  const char* d = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (unsigned char c : bytes) {
    out.push_back(d[c >> 4]);
    out.push_back(d[c & 15]);
  }
  return out;
}

static std::string B64(std::string_view in, const char* alpha, bool pad) {
  std::string out;
  size_t i = 0;
  while (i + 2 < in.size()) {
    uint32_t v = (uint8_t)in[i] << 16 | (uint8_t)in[i + 1] << 8 | (uint8_t)in[i + 2];
    out += alpha[v >> 18 & 63];
    out += alpha[v >> 12 & 63];
    out += alpha[v >> 6 & 63];
    out += alpha[v & 63];
    i += 3;
  }
  if (i < in.size()) {
    uint32_t v = (uint8_t)in[i] << 16 | (i + 1 < in.size() ? (uint8_t)in[i + 1] << 8 : 0);
    out += alpha[v >> 18 & 63];
    out += alpha[v >> 12 & 63];
    if (i + 1 < in.size()) out += alpha[v >> 6 & 63];
    else if (pad) out += '=';
    if (pad) out += '=';
  }
  return out;
}

std::string Base64(std::string_view b) {
  return B64(b, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", true);
}
std::string Base64Url(std::string_view b) {
  return B64(b, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_", false);
}

std::string Sha256(std::string_view data) {
  std::string out(32, '\0');
  BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), (PUCHAR)out.data(), 32);
  return out;
}
std::string Sha256Hex(std::string_view data) { return HexEncode(Sha256(data)); }

std::string RandomCode() {
  static const char alpha[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // 32 symbols
  std::string r = RandomBytes(8), out;
  for (unsigned char c : r) out += alpha[c & 31];
  return out;
}

int64_t NowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

int64_t FileTimeToUnixMs(uint64_t ft) { return (int64_t)(ft / 10000ULL) - 11644473600000LL; }

std::wstring AppDataDir() {
  PWSTR p = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) dir = std::wstring(p) + L"\\CloudAx";
  CoTaskMemFree(p);
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}

std::wstring ExePath() {
  wchar_t buf[MAX_PATH * 2];
  DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
  return std::wstring(buf, n);
}

bool IsPackaged() {
  UINT32 len = 0;
  return GetCurrentPackageFullName(&len, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
}

std::string UrlDecode(std::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
      out += (char)std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16);
      i += 2;
    } else if (s[i] == '+') {
      out += ' ';
    } else {
      out += s[i];
    }
  }
  return out;
}

std::string ToLower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

std::wstring FormatBytes(uint64_t n) {
  const wchar_t* u[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
  double v = (double)n;
  int i = 0;
  while (v >= 1024 && i < 4) {
    v /= 1024;
    ++i;
  }
  wchar_t buf[32];
  swprintf_s(buf, i == 0 || v >= 100 ? L"%.0f %s" : L"%.1f %s", v, u[i]);
  return buf;
}

std::wstring FormatAgo(int64_t ms) {
  if (ms <= 0) return L"never";
  int64_t s = (NowMs() - ms) / 1000;
  wchar_t buf[32];
  if (s < 10) return L"just now";
  if (s < 60) swprintf_s(buf, L"%llds ago", s);
  else if (s < 3600) swprintf_s(buf, L"%lld min ago", s / 60);
  else if (s < 86400) swprintf_s(buf, L"%lld h ago", s / 3600);
  else swprintf_s(buf, L"%lld d ago", s / 86400);
  return buf;
}

std::wstring FormatDuration(int64_t ms) {
  int64_t s = ms / 1000;
  wchar_t buf[48];
  if (s < 3600) swprintf_s(buf, L"%lld min", s / 60);
  else if (s < 86400) swprintf_s(buf, L"%lld h %lld min", s / 3600, (s % 3600) / 60);
  else swprintf_s(buf, L"%lld d %lld h", s / 86400, (s % 86400) / 3600);
  return buf;
}

bool ConstantTimeEquals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); ++i) d |= (unsigned char)(a[i] ^ b[i]);
  return d == 0;
}

std::string Base64Decode(std::string_view in) {
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
  };
  std::string out;
  uint32_t acc = 0;
  int bits = 0;
  for (char c : in) {
    int v = val(c);
    if (v < 0) continue;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out += (char)((acc >> bits) & 0xFF);
    }
  }
  return out;
}

std::string Protect(std::string_view plain) {
  DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()}, out{};
  if (!CryptProtectData(&in, L"CloudAx", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
  std::string r = Base64(std::string_view((const char*)out.pbData, out.cbData));
  LocalFree(out.pbData);
  return r;
}

std::string Unprotect(std::string_view b64) {
  std::string raw = Base64Decode(b64);
  DATA_BLOB in{(DWORD)raw.size(), (BYTE*)raw.data()}, out{};
  if (raw.empty() || !CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
  std::string r((const char*)out.pbData, out.cbData);
  LocalFree(out.pbData);
  return r;
}

Sha256Stream::Sha256Stream() {
  BCRYPT_HASH_HANDLE h = nullptr;
  BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0);
  hash_ = h;
}
Sha256Stream::~Sha256Stream() {
  if (hash_) BCryptDestroyHash((BCRYPT_HASH_HANDLE)hash_);
}
void Sha256Stream::Update(const void* data, size_t len) {
  BCryptHashData((BCRYPT_HASH_HANDLE)hash_, (PUCHAR)data, (ULONG)len, 0);
}
std::string Sha256Stream::FinalHex() {
  std::string out(32, '\0');
  BCryptFinishHash((BCRYPT_HASH_HANDLE)hash_, (PUCHAR)out.data(), 32, 0);
  return HexEncode(out);
}

}  // namespace cx
