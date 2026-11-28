#include "HttpServer.h"

#include "../core/App.h"
#include "../core/Util.h"

#include <memory>

namespace cx {

static const char* StatusText(int s) {
  switch (s) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 416: return "Range Not Satisfiable";
    case 422: return "Unprocessable Entity";
    case 423: return "Locked";
    case 429: return "Too Many Requests";
    case 503: return "Service Unavailable";
    case 507: return "Insufficient Storage";
    default: return s >= 500 ? "Internal Server Error" : "Error";
  }
}

std::string HttpRequest::header(std::string_view name) const {
  for (auto& [k, v] : headers)
    if (k == name) return v;
  return {};
}

std::string HttpRequest::param(std::string_view name) const {
  size_t i = 0;
  while (i <= query.size()) {
    size_t amp = query.find('&', i);
    if (amp == std::string::npos) amp = query.size();
    std::string_view kv(query.data() + i, amp - i);
    size_t eq = kv.find('=');
    if (UrlDecode(kv.substr(0, eq)) == name) return eq == std::string::npos ? "" : UrlDecode(kv.substr(eq + 1));
    i = amp + 1;
  }
  return {};
}

int HttpRequest::ReadSome(char* buf, int cap) {
  if (consumed >= contentLength) return 0;
  uint64_t left = contentLength - consumed;
  if (!pending.empty()) {
    int n = (int)std::min<uint64_t>({(uint64_t)cap, left, pending.size()});
    memcpy(buf, pending.data(), n);
    pending.erase(0, n);
    consumed += n;
    return n;
  }
  int n = conn->Recv(buf, (int)std::min<uint64_t>(cap, left));
  if (n <= 0) return -1;
  consumed += n;
  return n;
}

bool HttpRequest::ReadAll(std::string& out, size_t maxBytes) {
  if (contentLength > maxBytes) return false;
  out.clear();
  out.reserve((size_t)contentLength);
  char buf[16384];
  for (;;) {
    int n = ReadSome(buf, sizeof buf);
    if (n == 0) return true;
    if (n < 0) return false;
    out.append(buf, n);
  }
}

bool HttpServer::Start(const char* bindIp, int port, Handler handler, std::string& error, TlsCredentials* tls) {
  handler_ = std::move(handler);
  tls_ = tls;
  listen_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listen_ == INVALID_SOCKET) {
    error = "socket() failed";
    return false;
  }
  BOOL excl = TRUE;  // nobody else may bind the same port
  setsockopt(listen_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((u_short)port);
  inet_pton(AF_INET, bindIp, &a.sin_addr);
  if (bind(listen_, (sockaddr*)&a, sizeof a) != 0 || listen(listen_, SOMAXCONN) != 0) {
    error = "Port " + std::to_string(port) + " is already in use";
    closesocket(listen_);
    listen_ = INVALID_SOCKET;
    return false;
  }
  running_ = true;
  thread_ = std::thread(&HttpServer::AcceptLoop, this);
  return true;
}

void HttpServer::Stop() {
  if (!running_.exchange(false)) return;
  closesocket(listen_);
  listen_ = INVALID_SOCKET;
  if (thread_.joinable()) thread_.join();
}

void HttpServer::AcceptLoop() {
  while (running_) {
    sockaddr_in peer{};
    int len = sizeof peer;
    SOCKET s = accept(listen_, (sockaddr*)&peer, &len);
    if (s == INVALID_SOCKET) {
      if (!running_) break;
      continue;
    }
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
    if (connections_ >= 64) {
      const char* busy = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      send(s, busy, (int)strlen(busy), 0);
      closesocket(s);
      continue;
    }
    ++connections_;
    std::thread([this, s, p = std::string(ip)] {
      Serve(s, p);
      --connections_;
    }).detach();
  }
}

void HttpServer::Serve(SOCKET s, std::string peer) {
  DWORD timeout = 30000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof timeout);
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof timeout);

  std::unique_ptr<Conn> conn;
  if (tls_) {
    auto t = std::make_unique<TlsConn>(s, tls_->handle());
    if (!t->Handshake()) {  // not a CloudAx client, or wrong key pinned on its side
      closesocket(s);
      return;
    }
    conn = std::move(t);
  } else {
    conn = std::make_unique<Conn>(s);
  }

  HttpRequest req;
  req.conn = conn.get();
  req.secure = conn->secure();
  req.peerIp = std::move(peer);
  HttpResponse res;

  // --- read request head
  std::string head;
  char buf[8192];
  size_t end = std::string::npos;
  while ((end = head.find("\r\n\r\n")) == std::string::npos) {
    if (head.size() > 32 * 1024) break;
    int n = conn->Recv(buf, sizeof buf);
    if (n <= 0) {
      closesocket(s);
      return;
    }
    head.append(buf, n);
  }
  bool ok = end != std::string::npos;
  if (ok) {
    req.pending = head.substr(end + 4);
    head.resize(end);
    size_t lineEnd = head.find("\r\n");
    std::string line = head.substr(0, lineEnd);
    size_t sp1 = line.find(' '), sp2 = line.rfind(' ');
    if (sp1 == std::string::npos || sp2 == sp1) ok = false;
    else {
      req.method = line.substr(0, sp1);
      std::string target = line.substr(sp1 + 1, sp2 - sp1 - 1);
      size_t q = target.find('?');
      req.path = target.substr(0, q);
      if (q != std::string::npos) req.query = target.substr(q + 1);
      size_t pos = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
      while (pos < head.size()) {
        size_t e = head.find("\r\n", pos);
        if (e == std::string::npos) e = head.size();
        std::string h = head.substr(pos, e - pos);
        size_t c = h.find(':');
        if (c != std::string::npos) {
          std::string v = h.substr(c + 1);
          while (!v.empty() && v.front() == ' ') v.erase(0, 1);
          req.headers.emplace_back(ToLower(h.substr(0, c)), v);
        }
        pos = e + 2;
      }
      std::string cl = req.header("content-length");
      if (!cl.empty()) req.contentLength = _strtoui64(cl.c_str(), nullptr, 10);
      if (!req.header("transfer-encoding").empty()) ok = false;  // chunked uploads not supported
    }
  }

  if (!ok) res.SetError(400, "Bad request");
  else {
    try {
      handler_(req, res);
    } catch (...) {
      res = HttpResponse();
      res.SetError(500, "Internal error");
    }
  }

  // --- write response
  std::string out = "HTTP/1.1 " + std::to_string(res.status) + " " + StatusText(res.status) + "\r\n";
  for (auto& [k, v] : res.headers) out += k + ": " + v + "\r\n";
  bool hasCache = false;
  for (auto& [k, v] : res.headers) hasCache = hasCache || k == "Cache-Control";
  if (!hasCache) out += "Cache-Control: no-store\r\n";
  out += "X-Content-Type-Options: nosniff\r\nConnection: close\r\n";
  if (res.status != 204) out += "Content-Type: " + res.contentType + "\r\n";

  if (res.isFile) {
    HANDLE f = CreateFileW(res.filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
      std::string err = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      conn->Send(err.data(), err.size());
    } else {
      out += "Content-Length: " + std::to_string(res.fileLength) + "\r\n\r\n";
      bool sent = conn->Send(out.data(), out.size());
      LARGE_INTEGER li;
      li.QuadPart = (LONGLONG)res.fileOffset;
      SetFilePointerEx(f, li, nullptr, FILE_BEGIN);
      std::string chunk(256 * 1024, '\0');
      uint64_t left = res.fileLength;
      ++App::I().activeTransfers;
      while (sent && left) {
        DWORD got = 0;
        if (!ReadFile(f, chunk.data(), (DWORD)std::min<uint64_t>(left, chunk.size()), &got, nullptr) || got == 0) break;
        sent = conn->Send(chunk.data(), got);
        left -= got;
      }
      --App::I().activeTransfers;
      CloseHandle(f);
      if (res.deleteAfter) DeleteFileW(res.filePath.c_str());
    }
  } else {
    out += "Content-Length: " + std::to_string(res.body.size()) + "\r\n\r\n";
    out += res.body;
    conn->Send(out.data(), out.size());
  }
  shutdown(s, SD_SEND);
  // Drain briefly so the client sees our response instead of a reset.
  char drain[1024];
  DWORD shortTimeout = 200;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&shortTimeout, sizeof shortTimeout);
  for (int i = 0; i < 4 && recv(s, drain, sizeof drain, 0) > 0; ++i) {
  }
  closesocket(s);
}

}  // namespace cx
