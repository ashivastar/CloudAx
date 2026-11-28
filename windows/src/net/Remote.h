#pragma once
#include "../core/Platform.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "../core/Json.h"

namespace cx {

struct HttpResult {
  int status = 0;  // 0 = network/TLS error (see error)
  std::string body;
  std::string error;
  bool ok() const { return status >= 200 && status < 300; }
  /** Error text from {"error": "..."} or the transport error. */
  std::string message() const;
};

/**
 * HTTPS client for another CloudAx device's agent API (protocol v1), with the
 * device's key pinned: the TLS certificate key must match `fingerprint`
 * before the bearer token or any data is sent.
 */
class RemoteClient {
 public:
  RemoteClient(std::string host, int port, std::string fingerprint, std::string token)
      : host_(std::move(host)), port_(port), pin_(std::move(fingerprint)), token_(std::move(token)) {}

  /** Key the device presented on the last connection (for first-contact pairing). */
  const std::string& seenFingerprint() const { return seen_; }

  HttpResult Call(const char* method, const std::string& path, const Json* body = nullptr);

  using Progress = std::function<void(uint64_t done, uint64_t total)>;
  /** Streams `path` (a ticket URL path) into a new file. */
  HttpResult Download(const std::string& path, const std::wstring& dest, const Progress& progress, const std::atomic<bool>& cancel);
  /** Streams a local file as the request body. */
  HttpResult Upload(const std::string& path, const std::wstring& src, uint64_t size, const Progress& progress, const std::atomic<bool>& cancel);

  static std::string Encode(const std::string& s);  // URL query encoding

 private:
  struct Session;
  bool Open(Session& s, std::string& error);
  bool SendHead(Session& s, const char* method, const std::string& path, uint64_t length, const char* contentType, std::string& error);
  bool ReadHead(Session& s, HttpResult& r, uint64_t& length);

  std::string host_;
  int port_;
  std::string pin_, token_, seen_;
};

}  // namespace cx
