#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx {

std::wstring Widen(std::string_view s);
std::string Narrow(std::wstring_view s);

std::string RandomBytes(size_t n);
std::string HexEncode(std::string_view bytes, bool upper = false);
std::string Base64(std::string_view bytes);
std::string Base64Url(std::string_view bytes);
std::string Sha256(std::string_view data);  // raw 32 bytes
std::string Sha256Hex(std::string_view data);

/** 8 characters from an unambiguous alphabet (no 0/O/1/I). */
std::string RandomCode();

int64_t NowMs();
int64_t FileTimeToUnixMs(uint64_t fileTime);

std::wstring AppDataDir();  // %LOCALAPPDATA%\CloudAx (created)
std::wstring ExePath();
bool IsPackaged();  // running from an MSIX package

std::string UrlDecode(std::string_view s);
std::string ToLower(std::string s);

std::wstring FormatBytes(uint64_t n);
std::wstring FormatAgo(int64_t ms);
std::wstring FormatDuration(int64_t ms);

bool ConstantTimeEquals(std::string_view a, std::string_view b);

/** Encrypts for the current Windows user (DPAPI); base64 out. */
std::string Protect(std::string_view plain);
/** Reverses Protect(); empty string on failure. */
std::string Unprotect(std::string_view b64);
std::string Base64Decode(std::string_view b64);

/** Incremental SHA-256 (Windows CNG). */
class Sha256Stream {
 public:
  Sha256Stream();
  ~Sha256Stream();
  Sha256Stream(const Sha256Stream&) = delete;
  Sha256Stream& operator=(const Sha256Stream&) = delete;
  void Update(const void* data, size_t len);
  std::string FinalHex();

 private:
  void* hash_ = nullptr;
};

}  // namespace cx
