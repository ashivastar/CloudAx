#include "Api.h"

#include <map>
#include <mutex>

#include "../core/App.h"
#include "../core/FileService.h"
#include "../core/Util.h"
#include "WebPanel.h"

namespace cx {

namespace {

struct Ticket {
  std::string clientId, folderId, path;
  int64_t expiresAt;
};
std::mutex ticketMu;
std::map<std::string, Ticket> tickets;

std::string OriginOf(const std::string& url) {
  size_t s = url.find("://");
  if (s == std::string::npos) return {};
  size_t e = url.find('/', s + 3);
  return url.substr(0, e);
}

bool OriginAllowed(const std::string& origin) {
  static const char* fixed[] = {"http://localhost:3000", "http://127.0.0.1:3000", "https://connect.axaption.com"};
  for (auto o : fixed)
    if (origin == o) return true;
  std::lock_guard lk(App::I().mu);
  return !App::I().cfg.webPanelUrl.empty() && origin == OriginOf(App::I().cfg.webPanelUrl);
}

/** DNS-rebinding guard: only accept requests addressed to the loopback host. */
bool HostAllowed(const std::string& host, int port) {
  std::string p = ":" + std::to_string(port);
  return host == "127.0.0.1" + p || host == "localhost" + p || host == "[::1]" + p;
}

std::optional<Client> Authenticate(const HttpRequest& req) {
  std::string auth = req.header("authorization");
  if (auth.rfind("Bearer ", 0) != 0) return std::nullopt;
  std::string hash = Sha256Hex(auth.substr(7));
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  for (auto& c : app.cfg.clients) {
    if (ConstantTimeEquals(c.tokenHash, hash)) {
      c.lastSeen = NowMs();
      return c;
    }
  }
  return std::nullopt;
}

std::optional<SharedFolder> WebFolder(const std::string& id) {
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  for (auto& f : app.cfg.folders)
    if (f.id == id && f.webAccess) return f;
  return std::nullopt;
}

Json DeviceJson(const Client& c) {
  auto& app = App::I();
  std::string name;
  {
    std::lock_guard lk(app.mu);
    name = app.cfg.deviceName;
  }
  auto ips = SysInfo::LocalIps();
  Json perms = Json::Array();
  for (auto& p : c.permissions) perms.push(p);
  return Json::Object({{"id", app.identity.deviceId()},
                       {"name", name},
                       {"platform", "windows"},
                       {"os", app.sys.osName + " (build " + app.sys.osBuild + ")"},
                       {"appVersion", CLOUDAX_VERSION},
                       {"presence", "online"},
                       {"path", "lan"},
                       {"quality", 100},
                       {"latencyMs", nullptr},
                       {"localIp", ips.empty() ? Json() : Json(ips[0])},
                       {"publicEndpoint", nullptr},
                       {"lastSeen", NowMs()},
                       {"authorized", true},
                       {"fingerprint", app.identity.fingerprint()},
                       {"permissions", perms},
                       {"pairedAt", c.pairedAt},
                       {"uptimeMs", NowMs() - app.startedAt}});
}

bool ParseBody(HttpRequest& req, HttpResponse& res, Json& body) {
  std::string raw;
  if (!req.ReadAll(raw, 64 * 1024) || !Json::Parse(raw, body) || !body.isObject()) {
    res.SetError(400, "Invalid JSON body");
    return false;
  }
  return true;
}

void Fail(HttpResponse& res, const FsError& e) { res.SetError(e.status, e.message); }

std::wstring W(const std::string& s) { return Widen(s); }

// ------------------------------------------------------------------ routes

void Info(HttpResponse& res) {
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  res.SetJson(200, Json::Object({{"service", "cloudax-agent"},
                                 {"protocol", 1},
                                 {"id", app.identity.deviceId()},
                                 {"name", app.cfg.deviceName},
                                 {"platform", "windows"},
                                 {"appVersion", CLOUDAX_VERSION},
                                 {"fingerprint", app.identity.fingerprint()}}));
}

void Pair(HttpRequest& req, HttpResponse& res) {
  Json b;
  if (!ParseBody(req, res, b)) return;
  std::string err;
  auto r = App::I().CompletePairing(b.str("code"), b.str("name"), b.str("fingerprint"), b.str("platform"), err);
  if (!r) return res.SetError(403, err);
  auto& [client, token] = *r;
  res.SetJson(201, Json::Object({{"token", token}, {"clientId", client.id}, {"device", DeviceJson(client)}}));
}

void Folders(const Client&, HttpResponse& res) {
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  Json arr = Json::Array();
  for (auto& f : app.cfg.folders) {
    if (!f.webAccess) continue;
    arr.push(Json::Object({{"id", f.id},
                           {"deviceId", app.identity.deviceId()},
                           {"name", f.name},
                           {"path", Narrow(f.path)},
                           {"webAccess", true},
                           {"readOnly", f.readOnly}}));
  }
  res.SetJson(200, arr);
}

void List(const Client& c, HttpRequest& req, HttpResponse& res) {
  if (!c.can("files.read")) return res.SetError(403, "No read permission");
  auto f = WebFolder(req.param("folder"));
  if (!f) return res.SetError(404, "Shared folder not found");
  Json out;
  if (auto e = fs::List(*f, req.param("path").empty() ? "/" : req.param("path"), out)) return Fail(res, e);
  res.SetJson(200, out);
}

void MakeTicket(const Client& c, HttpRequest& req, HttpResponse& res) {
  if (!c.can("files.read")) return res.SetError(403, "No read permission");
  Json b;
  if (!ParseBody(req, res, b)) return;
  auto f = WebFolder(b.str("folder"));
  if (!f) return res.SetError(404, "Shared folder not found");
  std::wstring p;
  if (auto e = fs::Resolve(*f, b.str("path"), p)) return Fail(res, e);
  DWORD a = GetFileAttributesW(p.c_str());
  if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) return res.SetError(404, "File not found");
  std::string t = Base64Url(RandomBytes(24));
  {
    std::lock_guard lk(ticketMu);
    int64_t now = NowMs();
    for (auto it = tickets.begin(); it != tickets.end();) it = it->second.expiresAt < now ? tickets.erase(it) : std::next(it);
    tickets[t] = {c.id, f->id, b.str("path"), now + 60 * 1000};
  }
  std::string base;
  if (req.secure) {
    base = "https://" + req.header("host");  // validated in HandleApi
  } else {
    std::lock_guard lk(App::I().mu);
    base = "http://127.0.0.1:" + std::to_string(App::I().cfg.port);
  }
  res.SetJson(200, Json::Object({{"url", base + "/api/v1/fs/download?ticket=" + t}}));
}

void Download(HttpRequest& req, HttpResponse& res) {
  Ticket t;
  {
    std::lock_guard lk(ticketMu);
    auto it = tickets.find(req.param("ticket"));
    if (it == tickets.end() || it->second.expiresAt < NowMs()) return res.SetError(403, "Download link expired");
    t = it->second;  // reusable until expiry, so the browser can resume
  }
  std::string clientName;
  {
    std::lock_guard lk(App::I().mu);
    bool ok = false;
    for (auto& c : App::I().cfg.clients)
      if (c.id == t.clientId && c.can("files.read")) ok = true, clientName = c.name;
    if (!ok) return res.SetError(403, "Access revoked");
  }
  auto f = WebFolder(t.folderId);
  if (!f) return res.SetError(404, "Shared folder not found");
  std::wstring p;
  if (auto e = fs::Resolve(*f, t.path, p)) return Fail(res, e);
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
    return res.SetError(404, "File not found");
  uint64_t size = ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
  uint64_t from = 0, to = size ? size - 1 : 0;
  std::string range = req.header("range");
  if (range.rfind("bytes=", 0) == 0 && size) {
    size_t dash = range.find('-');
    from = _strtoui64(range.substr(6, dash - 6).c_str(), nullptr, 10);
    if (dash + 1 < range.size()) to = std::min(size - 1, _strtoui64(range.substr(dash + 1).c_str(), nullptr, 10));
    if (from > to) {
      res.headers.push_back({"Content-Range", "bytes */" + std::to_string(size)});
      return res.SetError(416, "Bad range");
    }
    res.status = 206;
    res.headers.push_back({"Content-Range", "bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" + std::to_string(size)});
  }
  std::string name = t.path.substr(t.path.find_last_of('/') + 1);
  res.isFile = true;
  res.filePath = p;
  res.fileOffset = from;
  res.fileLength = size ? to - from + 1 : 0;
  res.contentType = "application/octet-stream";
  res.headers.push_back({"Accept-Ranges", "bytes"});
  res.headers.push_back({"Content-Disposition", "attachment; filename*=UTF-8''" + [&] {
                           std::string enc;
                           for (unsigned char ch : name) {
                             if (isalnum(ch) || strchr("-._~", ch)) enc += (char)ch;
                             else {
                               char b[4];
                               snprintf(b, sizeof b, "%%%02X", ch);
                               enc += b;
                             }
                           }
                           return enc;
                         }()});
  if (from == 0) App::I().Log(0, W(clientName) + L" downloaded " + W(name) + L" (" + FormatBytes(size) + L")");
}

void Upload(const Client& c, HttpRequest& req, HttpResponse& res) {
  if (!c.can("files.write")) return res.SetError(403, "No upload permission. Allow it in the CloudAx app on this PC.");
  auto f = WebFolder(req.param("folder"));
  if (!f) return res.SetError(404, "Shared folder not found");
  if (f->readOnly) return res.SetError(403, "This folder is read-only");
  std::string name = req.param("name"), parent = req.param("path").empty() ? "/" : req.param("path");
  if (auto e = fs::ValidateName(name)) return Fail(res, e);
  std::wstring dir, dest;
  if (auto e = fs::Resolve(*f, parent, dir)) return Fail(res, e);
  if (auto e = fs::Resolve(*f, fs::Join(parent, name), dest)) return Fail(res, e);
  bool overwrite = req.param("overwrite") == "1";
  if (!overwrite && GetFileAttributesW(dest.c_str()) != INVALID_FILE_ATTRIBUTES)
    return res.SetError(409, "A file with that name already exists");
  ULARGE_INTEGER freeBytes;
  if (GetDiskFreeSpaceExW(dir.c_str(), &freeBytes, nullptr, nullptr) && freeBytes.QuadPart < req.contentLength + (64ull << 20))
    return res.SetError(507, "Not enough free space on this PC");

  std::wstring part = dest + L".cloudax-part";
  HANDLE h = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (h == INVALID_HANDLE_VALUE) return res.SetError(403, "Cannot write in this folder");

  ++App::I().activeTransfers;
  Sha256Stream hash;
  std::string buf(256 * 1024, '\0');
  bool ok = true;
  for (;;) {
    int n = req.ReadSome(buf.data(), (int)buf.size());
    if (n == 0) break;
    if (n < 0) {
      ok = false;
      break;
    }
    hash.Update(buf.data(), n);
    DWORD w = 0;
    if (!WriteFile(h, buf.data(), n, &w, nullptr) || w != (DWORD)n) {
      ok = false;
      break;
    }
  }
  CloseHandle(h);
  --App::I().activeTransfers;
  if (!ok || req.consumed != req.contentLength) {
    DeleteFileW(part.c_str());
    return res.SetError(400, "Upload interrupted");
  }
  std::string digest = hash.FinalHex(), expected = ToLower(req.param("sha256"));
  if (!expected.empty() && expected != digest) {
    DeleteFileW(part.c_str());
    return res.SetError(422, "Integrity check failed: SHA-256 does not match");
  }
  if (!MoveFileExW(part.c_str(), dest.c_str(), overwrite ? MOVEFILE_REPLACE_EXISTING : 0)) {
    DeleteFileW(part.c_str());
    return res.SetError(409, "Could not save file (it may exist or be open)");
  }
  App::I().Log(0, W(c.name) + L" uploaded " + W(name) + L" (" + FormatBytes(req.contentLength) + L") to " + W(f->name));
  res.SetJson(201, Json::Object({{"name", name}, {"size", req.contentLength}, {"sha256", digest}, {"verified", !expected.empty()}}));
}

void FileOp(const Client& c, const std::string& op, HttpRequest& req, HttpResponse& res) {
  const char* need = op == "delete" ? "files.delete" : "files.write";
  if (!c.can(need)) return res.SetError(403, std::string("Missing permission ") + need + ". Allow it in the CloudAx app on this PC.");
  Json b;
  if (!ParseBody(req, res, b)) return;
  auto f = WebFolder(b.str("folder"));
  if (!f) return res.SetError(404, "Shared folder not found");
  if (f->readOnly) return res.SetError(403, "This folder is read-only");
  std::string path = b.str("path");
  FsError e;
  std::wstring what;
  if (op == "mkdir") e = fs::Mkdir(*f, path, b.str("name")), what = L"created folder " + W(b.str("name"));
  else if (op == "rename") e = fs::Rename(*f, path, b.str("name")), what = L"renamed " + W(path) + L" to " + W(b.str("name"));
  else if (op == "move") e = fs::Move(*f, path, b.str("target")), what = L"moved " + W(path) + L" to " + W(b.str("target"));
  else if (op == "delete") e = fs::Delete(*f, path), what = L"deleted " + W(path) + L" (Recycle Bin)";
  if (e) return Fail(res, e);
  App::I().Log(op == "delete" ? 1 : 0, W(c.name) + L" " + what + L" in " + W(f->name));
  res.SetJson(200, Json::Object({{"ok", true}}));
}

void Peers(HttpResponse& res) {
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  Json arr = Json::Array();
  for (auto& p : app.peers)
    arr.push(Json::Object({{"id", p.id}, {"name", p.name}, {"platform", p.platform}, {"fingerprint", p.fingerprint}, {"ip", p.ip}, {"lastSeen", p.lastSeen}}));
  res.SetJson(200, arr);
}

void Unpair(const Client& c, HttpResponse& res) {
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  std::erase_if(app.cfg.clients, [&](const Client& x) { return x.id == c.id; });
  app.SaveLocked();
  app.Log(0, W(c.name) + L" unpaired itself");
  res.SetJson(200, Json::Object({{"ok", true}}));
}

}  // namespace

void HandleApi(HttpRequest& req, HttpResponse& res) {
  int port;
  {
    std::lock_guard lk(App::I().mu);
    port = App::I().cfg.port;
  }
  std::string origin = req.header("origin");
  std::string host = req.header("host");
  if (req.secure) {
    // LAN listener (TLS): addressed by IP. A DNS-rebinding page can't get here because the TLS
    // certificate would not match its host name.
    if (host.empty() || host.size() > 64 || host.find_first_not_of("0123456789abcdefABCDEF.:[]-") != std::string::npos)
      return res.SetError(400, "Bad host");
  } else if (!HostAllowed(host, port)) {
    return res.SetError(403, "Bad host");
  }

  // The web panel served by this device is same-origin; other browser origins need the allow-list (CORS).
  bool sameOrigin = origin == std::string(req.secure ? "https://" : "http://") + host;
  if (!origin.empty() && !sameOrigin) {
    if (!OriginAllowed(origin)) return res.SetError(403, "Origin not allowed");
    res.headers.push_back({"Access-Control-Allow-Origin", origin});
    res.headers.push_back({"Vary", "Origin"});
  }
  if (req.method == "OPTIONS") {
    res.status = 204;
    res.headers.push_back({"Access-Control-Allow-Methods", "GET, POST, PUT, OPTIONS"});
    res.headers.push_back({"Access-Control-Allow-Headers", "authorization, content-type"});
    res.headers.push_back({"Access-Control-Allow-Private-Network", "true"});
    res.headers.push_back({"Access-Control-Max-Age", "600"});
    return;
  }

  // Everything outside /api/ is the web panel (http://127.0.0.1:47100, https://<pc-ip>:47102).
  if (ServeWebPanel(req, res)) return;

  const std::string& p = req.path;
  const std::string& m = req.method;
  if (p == "/api/v1/info" && m == "GET") return Info(res);
  if (p == "/api/v1/pair" && m == "POST") return Pair(req, res);
  if (p == "/api/v1/fs/download" && m == "GET") return Download(req, res);

  auto client = Authenticate(req);
  if (!client) return res.SetError(401, "Not paired or access revoked");

  if (p == "/api/v1/device" && m == "GET") return res.SetJson(200, DeviceJson(*client));
  if (p == "/api/v1/folders" && m == "GET") return Folders(*client, res);
  if (p == "/api/v1/fs/list" && m == "GET") return List(*client, req, res);
  if (p == "/api/v1/fs/ticket" && m == "POST") return MakeTicket(*client, req, res);
  if (p == "/api/v1/fs/upload" && m == "PUT") return Upload(*client, req, res);
  if (p.rfind("/api/v1/fs/", 0) == 0 && m == "POST") {
    std::string op = p.substr(11);
    if (op == "mkdir" || op == "rename" || op == "move" || op == "delete") return FileOp(*client, op, req, res);
  }
  if (p == "/api/v1/peers" && m == "GET") return Peers(res);
  if (p == "/api/v1/unpair" && m == "POST") return Unpair(*client, res);
  res.SetError(404, "Unknown endpoint");
}

}  // namespace cx
