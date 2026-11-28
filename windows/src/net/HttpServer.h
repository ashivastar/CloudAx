#pragma once
#include "../core/Platform.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../core/Json.h"
#include "Tls.h"

namespace cx {

struct HttpRequest {
  std::string method, path, query;
  std::vector<std::pair<std::string, std::string>> headers;  // names lower-cased
  uint64_t contentLength = 0;
  std::string peerIp;

  std::string header(std::string_view name) const;
  std::string param(std::string_view name) const;  // URL-decoded query parameter

  /** Body streaming: returns bytes read, 0 at end of body, -1 on error/timeout. */
  int ReadSome(char* buf, int cap);
  bool ReadAll(std::string& out, size_t maxBytes);

  // internal
  Conn* conn = nullptr;
  bool secure = false;  // arrived over the TLS (LAN) listener
  std::string pending;
  uint64_t consumed = 0;
};

struct HttpResponse {
  int status = 200;
  std::string contentType = "application/json; charset=utf-8";
  std::string body;
  std::vector<std::pair<std::string, std::string>> headers;
  // Streaming a file instead of body:
  bool isFile = false;
  std::wstring filePath;
  uint64_t fileOffset = 0, fileLength = 0;
  bool deleteAfter = false;  // staged relay file: remove once sent

  void SetJson(int st, const Json& j) {
    status = st;
    body = j.dump();
  }
  void SetError(int st, const std::string& msg) { SetJson(st, Json::Object({{"error", msg}})); }
};

/** Minimal HTTP/1.1 server (one request per connection) on Winsock. */
class HttpServer {
 public:
  using Handler = std::function<void(HttpRequest&, HttpResponse&)>;
  /** tls == nullptr: plain HTTP (use only on loopback). Otherwise HTTPS with those credentials. */
  bool Start(const char* bindIp, int port, Handler handler, std::string& error, TlsCredentials* tls = nullptr);
  void Stop();
  ~HttpServer() { Stop(); }

 private:
  void AcceptLoop();
  void Serve(SOCKET s, std::string peer);
  SOCKET listen_ = INVALID_SOCKET;
  std::thread thread_;
  std::atomic<bool> running_{false};
  std::atomic<int> connections_{0};
  Handler handler_;
  TlsCredentials* tls_ = nullptr;
};

}  // namespace cx
