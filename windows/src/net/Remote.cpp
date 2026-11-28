#include "Remote.h"

#include <memory>

#include "../core/Util.h"
#include "Tls.h"

namespace cx {

std::string HttpResult::message() const {
  if (!error.empty()) return error;
  Json j;
  if (Json::Parse(body, j) && j.has("error")) return j.str("error");
  return "Request failed (" + std::to_string(status) + ")";
}

std::string RemoteClient::Encode(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    if (isalnum(c) || strchr("-._~", c)) out += (char)c;
    else {
      char b[4];
      snprintf(b, sizeof b, "%%%02X", c);
      out += b;
    }
  }
  return out;
}

struct RemoteClient::Session {
  SOCKET sock = INVALID_SOCKET;
  std::unique_ptr<TlsConn> tls;
  std::string pending;  // bytes read past the response head
  ~Session() {
    tls.reset();
    if (sock != INVALID_SOCKET) closesocket(sock);
  }
};

bool RemoteClient::Open(Session& s, std::string& error) {
  addrinfo hints{}, *res = nullptr;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  if (getaddrinfo(host_.c_str(), std::to_string(port_).c_str(), &hints, &res) != 0 || !res) {
    error = "Unknown address " + host_;
    return false;
  }
  for (addrinfo* a = res; a && s.sock == INVALID_SOCKET; a = a->ai_next) {
    SOCKET k = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (k == INVALID_SOCKET) continue;
    u_long nb = 1;
    ioctlsocket(k, FIONBIO, &nb);  // connect with a 5 s timeout
    connect(k, a->ai_addr, (int)a->ai_addrlen);
    fd_set w, e;
    FD_ZERO(&w);
    FD_ZERO(&e);
    FD_SET(k, &w);
    FD_SET(k, &e);
    timeval tv{5, 0};
    int err = 0, len = sizeof err;
    if (select(0, nullptr, &w, &e, &tv) == 1 && FD_ISSET(k, &w) && getsockopt(k, SOL_SOCKET, SO_ERROR, (char*)&err, &len) == 0 && err == 0) {
      nb = 0;
      ioctlsocket(k, FIONBIO, &nb);
      DWORD timeout = 30000;
      setsockopt(k, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof timeout);
      setsockopt(k, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof timeout);
      s.sock = k;
    } else {
      closesocket(k);
    }
  }
  freeaddrinfo(res);
  if (s.sock == INVALID_SOCKET) {
    error = "Can't reach the device. Is CloudAx open on it, with sharing on, and on the same Wi-Fi?";
    return false;
  }
  s.tls = std::make_unique<TlsConn>(s.sock, nullptr);
  return s.tls->HandshakeClient(Widen(host_), pin_, seen_, error);
}

bool RemoteClient::SendHead(Session& s, const char* method, const std::string& path, uint64_t length, const char* contentType,
                            std::string& error) {
  std::string h = std::string(method) + " " + path + " HTTP/1.1\r\n";
  h += "Host: " + (host_.find(':') != std::string::npos ? "[" + host_ + "]" : host_) + ":" + std::to_string(port_) + "\r\n";
  h += "User-Agent: CloudAx-Windows/" CLOUDAX_VERSION "\r\nConnection: close\r\n";
  if (!token_.empty()) h += "Authorization: Bearer " + token_ + "\r\n";
  if (contentType) h += std::string("Content-Type: ") + contentType + "\r\n";
  if (length || strcmp(method, "GET") != 0) h += "Content-Length: " + std::to_string(length) + "\r\n";
  h += "\r\n";
  if (!s.tls->Send(h.data(), h.size())) {
    error = "Connection lost";
    return false;
  }
  return true;
}

bool RemoteClient::ReadHead(Session& s, HttpResult& r, uint64_t& length) {
  std::string head;
  char buf[8192];
  size_t end;
  while ((end = head.find("\r\n\r\n")) == std::string::npos) {
    if (head.size() > 32 * 1024) {
      r.error = "Bad response";
      return false;
    }
    int n = s.tls->Recv(buf, sizeof buf);
    if (n <= 0) {
      r.error = "Connection lost";
      return false;
    }
    head.append(buf, n);
  }
  s.pending = head.substr(end + 4);
  head.resize(end);
  size_t sp = head.find(' ');
  r.status = sp == std::string::npos ? 0 : atoi(head.c_str() + sp + 1);
  length = 0;
  std::string lower = ToLower(head);
  size_t cl = lower.find("\r\ncontent-length:");
  if (cl != std::string::npos) length = _strtoui64(head.c_str() + cl + 17, nullptr, 10);
  if (!r.status) r.error = "Bad response";
  return r.status != 0;
}

HttpResult RemoteClient::Call(const char* method, const std::string& path, const Json* body) {
  HttpResult r;
  Session s;
  if (!Open(s, r.error)) return r;
  std::string payload = body ? body->dump() : "";
  if (!SendHead(s, method, path, payload.size(), body ? "application/json" : nullptr, r.error)) return r;
  if (!payload.empty() && !s.tls->Send(payload.data(), payload.size())) {
    r.error = "Connection lost";
    return r;
  }
  uint64_t length;
  if (!ReadHead(s, r, length)) return r;
  r.body = s.pending;
  char buf[16384];
  while (r.body.size() < length) {
    int n = s.tls->Recv(buf, sizeof buf);
    if (n <= 0) break;
    r.body.append(buf, n);
  }
  return r;
}

HttpResult RemoteClient::Download(const std::string& path, const std::wstring& dest, const Progress& progress, const std::atomic<bool>& cancel) {
  HttpResult r;
  Session s;
  if (!Open(s, r.error) || !SendHead(s, "GET", path, 0, nullptr, r.error)) return r;
  uint64_t length;
  if (!ReadHead(s, r, length)) return r;
  if (!r.ok()) {
    r.body = s.pending;
    return r;
  }
  std::wstring part = dest + L".cloudax-part";
  HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    r.status = 0;
    r.error = "Can't write to the Downloads folder";
    return r;
  }
  uint64_t done = 0;
  bool ok = true;
  auto write = [&](const char* d, size_t n) {
    DWORD w = 0;
    ok = ok && WriteFile(f, d, (DWORD)n, &w, nullptr) && w == n;
    done += n;
  };
  if (!s.pending.empty()) write(s.pending.data(), s.pending.size());
  std::string buf(256 * 1024, '\0');
  uint64_t lastReport = 0;
  while (ok && done < length) {
    if (cancel) {
      ok = false;
      r.error = "Canceled";
      break;
    }
    int n = s.tls->Recv(buf.data(), (int)buf.size());
    if (n <= 0) {
      ok = false;
      r.error = "Download interrupted";
      break;
    }
    write(buf.data(), n);
    if (done - lastReport > 512 * 1024) {
      progress(done, length);
      lastReport = done;
    }
  }
  CloseHandle(f);
  if (ok && done == length && MoveFileExW(part.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    progress(done, length);
    return r;
  }
  DeleteFileW(part.c_str());
  r.status = 0;
  if (r.error.empty()) r.error = "Download failed";
  return r;
}

HttpResult RemoteClient::Upload(const std::string& path, const std::wstring& src, uint64_t size, const Progress& progress,
                                const std::atomic<bool>& cancel) {
  HttpResult r;
  HANDLE f = CreateFileW(src.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    r.error = "Can't open the file";
    return r;
  }
  Session s;
  if (!Open(s, r.error) || !SendHead(s, "PUT", path, size, "application/octet-stream", r.error)) {
    CloseHandle(f);
    return r;
  }
  std::string buf(256 * 1024, '\0');
  uint64_t done = 0, lastReport = 0;
  while (done < size) {
    if (cancel) {
      r.error = "Canceled";
      break;
    }
    DWORD got = 0;
    if (!ReadFile(f, buf.data(), (DWORD)std::min<uint64_t>(buf.size(), size - done), &got, nullptr) || !got) {
      r.error = "Can't read the file";
      break;
    }
    if (!s.tls->Send(buf.data(), got)) {
      r.error = "Upload interrupted";
      break;
    }
    done += got;
    if (done - lastReport > 512 * 1024) {
      progress(done, size);
      lastReport = done;
    }
  }
  CloseHandle(f);
  if (done != size) return r;
  progress(done, size);
  uint64_t length;
  if (!ReadHead(s, r, length)) return r;
  r.body = s.pending;
  char tmp[4096];
  while (r.body.size() < length) {
    int n = s.tls->Recv(tmp, sizeof tmp);
    if (n <= 0) break;
    r.body.append(tmp, n);
  }
  return r;
}

}  // namespace cx
