#include "Api.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>

#include "../core/App.h"
#include "../core/FileService.h"
#include "../core/Util.h"
#include "../core/Remotes.h"
#include "Relay.h"
#include "Remote.h"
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
  // Panels served by CloudAx devices on the LAN (e.g. a phone): https://<ip>:471xx
  if (origin.rfind("https://", 0) == 0) {
    size_t c = origin.rfind(':');
    std::string host = origin.substr(8, c == std::string::npos ? 0 : c - 8), port = c == std::string::npos ? "" : origin.substr(c + 1);
    if (!host.empty() && host.find_first_not_of("0123456789abcdefABCDEF.:[]") == std::string::npos && port.size() == 5 && port.rfind("471", 0) == 0 &&
        port.find_first_not_of("0123456789") == std::string::npos)
      return true;
  }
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

// ------------------------------------------------------------------ hub: folders of other devices

/**
 * Folders this PC passes through to its paired apps:
 *   via~<deviceId>~<folderId>  a folder a paired phone/device shares with this PC (PC is its client)
 *   web~<clientId>~<shareId>   a folder a browser shares through this PC (relay)
 */
struct VFolder {
  enum Kind { Via, Web } kind;
  std::string id, name, deviceName;
  bool readOnly = false;
  RemoteLink link;                  // Via
  std::string remoteFolder;         // Via
  std::vector<std::string> remotePerms;  // Via: what the phone lets this PC do
  std::string clientId, shareId;    // Web
  bool canRead() const { return kind == Web || std::find(remotePerms.begin(), remotePerms.end(), "files.read") != remotePerms.end(); }
  bool can(const char* p) const { return kind == Web ? !readOnly : (!readOnly && std::find(remotePerms.begin(), remotePerms.end(), p) != remotePerms.end()); }
};

bool IsVirtual(const std::string& id) { return id.find('~') != std::string::npos; }

std::optional<VFolder> FindVirtual(const std::string& id) {
  size_t a = id.find('~'), b = id.find('~', a + 1);
  if (a == std::string::npos || b == std::string::npos) return std::nullopt;
  std::string kind = id.substr(0, a), owner = id.substr(a + 1, b - a - 1), folder = id.substr(b + 1);
  VFolder v;
  v.id = id;
  if (kind == "web") {
    relay::Share s;
    std::string cname;
    if (!relay::FindShare(owner, folder, s, cname)) return std::nullopt;
    v.kind = VFolder::Web;
    v.clientId = owner;
    v.shareId = folder;
    v.name = s.name;
    v.deviceName = cname;
    v.readOnly = s.readOnly;
    return v;
  }
  if (kind != "via") return std::nullopt;
  {
    auto& app = App::I();
    std::lock_guard lk(app.mu);
    auto it = std::find_if(app.cfg.remotes.begin(), app.cfg.remotes.end(), [&](const RemoteLink& r) { return r.deviceId == owner; });
    if (it == app.cfg.remotes.end()) return std::nullopt;
    v.link = *it;
  }
  auto& R = Remotes::I();
  std::lock_guard lk(R.mu);
  auto st = R.status.find(owner);
  if (st == R.status.end() || !st->second.online || st->second.revoked) return std::nullopt;
  for (auto& f : st->second.folders)
    if (f.id == folder) {
      v.kind = VFolder::Via;
      v.remoteFolder = folder;
      v.name = f.name;
      v.readOnly = f.readOnly;
      v.deviceName = v.link.name;
      v.remotePerms = st->second.perms;
      return v;
    }
  return std::nullopt;
}

void AppendVirtualFolders(const Client& c, Json& arr) {
  std::vector<RemoteLink> links;
  {
    std::lock_guard lk(App::I().mu);
    links = App::I().cfg.remotes;
  }
  {
    auto& R = Remotes::I();
    std::lock_guard lk(R.mu);
    for (auto& l : links) {
      if (!c.fingerprint.empty() && l.fingerprint == c.fingerprint) continue;  // don't show a device its own folders
      auto st = R.status.find(l.deviceId);
      if (st == R.status.end() || !st->second.online || st->second.revoked) continue;
      bool canRead = std::find(st->second.perms.begin(), st->second.perms.end(), "files.read") != st->second.perms.end();
      if (!canRead) continue;
      for (auto& f : st->second.folders)
        arr.push(Json::Object({{"id", "via~" + l.deviceId + "~" + f.id},
                               {"deviceId", App::I().identity.deviceId()},
                               {"name", l.name + " · " + f.name},
                               {"path", "On " + l.name + " (through this PC)"},
                               {"webAccess", true},
                               {"readOnly", f.readOnly || std::find(st->second.perms.begin(), st->second.perms.end(), "files.write") == st->second.perms.end()},
                               {"via", l.name}}));
    }
  }
  for (auto& b : relay::Online()) {
    if (b.clientId == c.id) continue;
    for (auto& s : b.shares)
      arr.push(Json::Object({{"id", "web~" + b.clientId + "~" + s.id},
                             {"deviceId", App::I().identity.deviceId()},
                             {"name", b.clientName + " · " + s.name},
                             {"path", "Shared from a browser (through this PC)"},
                             {"webAccess", true},
                             {"readOnly", s.readOnly},
                             {"via", b.clientName}}));
  }
}

std::string ContentDisposition(const std::string& name) {
  std::string enc;
  for (unsigned char ch : name) {
    if (isalnum(ch) || strchr("-._~", ch)) enc += (char)ch;
    else {
      char b[4];
      snprintf(b, sizeof b, "%%%02X", ch);
      enc += b;
    }
  }
  return "attachment; filename*=UTF-8''" + enc;
}

Json Rewrite(const Json& entries, const std::string& vid, const std::string& parent) {
  Json out = Json::Array();
  for (auto& e : entries.items()) {
    std::string name = e.str("name");
    out.push(Json::Object({{"id", vid + ":" + fs::Join(parent, name)},
                           {"folderId", vid},
                           {"parentPath", parent},
                           {"name", name},
                           {"kind", e.str("kind") == "dir" ? "dir" : "file"},
                           {"size", (uint64_t)e["size"].asNumber()},
                           {"modified", e["modified"].asInt()}}));
  }
  return out;
}

FsError FromHttp(const HttpResult& r) { return {r.status ? r.status : 502, r.message()}; }

void VList(const VFolder& v, const std::string& path, HttpResponse& res) {
  if (!v.canRead()) return res.SetError(403, "This PC isn't allowed to browse that device's folder");
  if (v.kind == VFolder::Via) {
    RemoteClient rc(v.link.host, v.link.port, v.link.fingerprint, v.link.token);
    HttpResult r = rc.Call("GET", "/api/v1/fs/list?folder=" + RemoteClient::Encode(v.remoteFolder) + "&path=" + RemoteClient::Encode(path));
    Json j;
    if (!r.ok() || !Json::Parse(r.body, j)) return Fail(res, FromHttp(r));
    return res.SetJson(200, Rewrite(j, v.id, path));
  }
  Json result;
  if (auto e = relay::Control(v.clientId, Json::Object({{"op", "list"}, {"folder", v.shareId}, {"path", path}}), result)) return Fail(res, e);
  res.SetJson(200, Rewrite(result, v.id, path));
}

/** Stages the request body in a temp file, checking its SHA-256. */
FsError StageBody(HttpRequest& req, const std::wstring& path, std::string& digest) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (h == INVALID_HANDLE_VALUE) return {500, "Can't stage the upload on this PC"};
  Sha256Stream hash;
  std::string buf(256 * 1024, '\0');
  bool ok = true;
  for (;;) {
    int n = req.ReadSome(buf.data(), (int)buf.size());
    if (n == 0) break;
    DWORD w = 0;
    if (n < 0 || !WriteFile(h, buf.data(), n, &w, nullptr) || w != (DWORD)n) {
      ok = false;
      break;
    }
    hash.Update(buf.data(), n);
  }
  CloseHandle(h);
  if (!ok || req.consumed != req.contentLength) return {400, "Upload interrupted"};
  digest = hash.FinalHex();
  std::string expected = ToLower(req.param("sha256"));
  if (!expected.empty() && expected != digest) return {422, "Integrity check failed: SHA-256 does not match"};
  return {};
}

void VUpload(const Client& c, const VFolder& v, HttpRequest& req, HttpResponse& res) {
  if (!v.can("files.write")) return res.SetError(403, "That folder doesn't accept changes from this PC");
  std::string name = req.param("name"), parent = req.param("path").empty() ? "/" : req.param("path");
  if (auto e = fs::ValidateName(name)) return Fail(res, e);
  std::wstring tmp = relay::TempFile();
  std::string digest;
  FsError e = StageBody(req, tmp, digest);
  if (!e) {
    if (v.kind == VFolder::Via) {
      RemoteClient rc(v.link.host, v.link.port, v.link.fingerprint, v.link.token);
      std::string q = "/api/v1/fs/upload?folder=" + RemoteClient::Encode(v.remoteFolder) + "&path=" + RemoteClient::Encode(parent) +
                      "&name=" + RemoteClient::Encode(name) + "&sha256=" + digest;
      std::atomic<bool> never{false};
      HttpResult r = rc.Upload(q, tmp, req.contentLength, [](uint64_t, uint64_t) {}, never);
      if (!r.ok()) e = FromHttp(r);
    } else {
      e = relay::Store(v.clientId, v.shareId, parent, name, tmp, req.contentLength);
    }
  }
  DeleteFileW(tmp.c_str());
  if (e) return Fail(res, e);
  App::I().Log(0, W(c.name) + L" uploaded " + W(name) + L" to " + W(v.deviceName) + L" through this PC");
  res.SetJson(201, Json::Object({{"name", name}, {"size", req.contentLength}, {"sha256", digest}, {"verified", !req.param("sha256").empty()}}));
}

void VDownload(const std::string& clientName, const VFolder& v, const std::string& path, HttpResponse& res) {
  if (!v.canRead()) return res.SetError(403, "This PC isn't allowed to read that device's folder");
  std::wstring tmp;
  uint64_t size = 0;
  if (v.kind == VFolder::Via) {
    RemoteClient rc(v.link.host, v.link.port, v.link.fingerprint, v.link.token);
    Json body = Json::Object({{"folder", v.remoteFolder}, {"path", path}});
    HttpResult r = rc.Call("POST", "/api/v1/fs/ticket", &body);
    Json j;
    if (!r.ok() || !Json::Parse(r.body, j)) return Fail(res, FromHttp(r));
    std::string url = j.str("url");
    size_t p = url.find("/api/v1/");
    if (p == std::string::npos) return res.SetError(502, "Bad download link from the device");
    tmp = relay::TempFile();
    std::atomic<bool> never{false};
    HttpResult d = rc.Download(url.substr(p), tmp, [](uint64_t, uint64_t) {}, never);
    if (!d.ok() || !d.error.empty()) {
      DeleteFileW(tmp.c_str());
      return Fail(res, FromHttp(d));
    }
    WIN32_FILE_ATTRIBUTE_DATA a{};
    GetFileAttributesExW(tmp.c_str(), GetFileExInfoStandard, &a);
    size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
  } else if (auto e = relay::Fetch(v.clientId, v.shareId, path, tmp, size)) {
    return Fail(res, e);
  }
  std::string name = path.substr(path.find_last_of('/') + 1);
  res.isFile = true;
  res.deleteAfter = true;
  res.filePath = tmp;
  res.fileOffset = 0;
  res.fileLength = size;
  res.contentType = "application/octet-stream";
  res.headers.push_back({"Content-Disposition", ContentDisposition(name)});
  App::I().Log(0, W(clientName) + L" downloaded " + W(name) + L" from " + W(v.deviceName) + L" through this PC");
}

void VFileOp(const Client& c, const VFolder& v, const std::string& op, const Json& b, HttpResponse& res) {
  if (!v.can(op == "delete" ? "files.delete" : "files.write")) return res.SetError(403, "That folder doesn't accept changes from this PC");
  if (v.kind == VFolder::Via) {
    RemoteClient rc(v.link.host, v.link.port, v.link.fingerprint, v.link.token);
    Json fwd = b;
    fwd.set("folder", v.remoteFolder);
    HttpResult r = rc.Call("POST", "/api/v1/fs/" + op, &fwd);
    if (!r.ok()) return Fail(res, FromHttp(r));
  } else {
    Json job = Json::Object({{"op", op}, {"folder", v.shareId}, {"path", b.str("path")}, {"name", b.str("name")}, {"target", b.str("target")}});
    Json result;
    if (auto e = relay::Control(v.clientId, job, result)) return Fail(res, e);
  }
  App::I().Log(op == "delete" ? 1 : 0, W(c.name) + L": " + W(op) + L" " + W(b.str("path")) + L" on " + W(v.deviceName) + L" through this PC");
  res.SetJson(200, Json::Object({{"ok", true}}));
}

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

// ------------------------------------------------------------------ pairing requests (6.4)

void PairRequestPost(HttpRequest& req, HttpResponse& res) {
  Json b;
  if (!ParseBody(req, res, b)) return;
  PairRequest r;
  r.name = b.str("name");
  r.platform = b.str("platform");
  r.fingerprint = b.str("fingerprint");
  r.deviceId = b.str("deviceId");
  r.ip = req.peerIp;
  // Two-way pairing only makes sense for devices on the network (not the loopback panel).
  if (req.secure && b["back"].isObject()) {
    int64_t port = b["back"]["port"].asInt();
    std::string token = b["back"].str("token");
    if (port > 0 && port < 65536 && token.size() >= 16 && token.size() <= 128) {
      r.backPort = (int)port;
      r.backToken = token;
    }
  }
  std::string err;
  std::string secret = App::I().AddPairRequest(r, err);
  if (secret.empty()) return res.SetError(err.rfind("This PC already", 0) == 0 ? 429 : 400, err);
  res.SetJson(202, Json::Object({{"id", secret}, {"expiresIn", 120}}));
}

void PairRequestGet(HttpRequest& req, HttpResponse& res) {
  std::string secret = req.param("id");
  auto& app = App::I();
  Client c;
  std::string token, state;
  {
    std::lock_guard lk(app.mu);
    app.PruneRequestsLocked();
    auto it = std::find_if(app.requests.begin(), app.requests.end(),
                           [&](const PairRequest& r) { return !secret.empty() && ConstantTimeEquals(r.secret, secret); });
    if (it == app.requests.end()) return res.SetError(404, "No such pairing request (it may have expired)");
    if (it->state == 0) return res.SetJson(200, Json::Object({{"state", "pending"}}));
    if (it->state == 2) {
      app.requests.erase(it);
      return res.SetJson(200, Json::Object({{"state", "rejected"}}));
    }
    token = it->token;
    for (auto& k : app.cfg.clients)
      if (k.id == it->clientId) c = k;
    app.requests.erase(it);  // collected once
  }
  if (c.id.empty()) return res.SetError(404, "The pairing was removed on this PC");
  res.SetJson(200, Json::Object({{"state", "accepted"}, {"token", token}, {"clientId", c.id}, {"device", DeviceJson(c)}}));
}

// The pairing screen, for a paired browser with the "pairing" permission (e.g. a Chromebox):
// lets it receive requests and pair devices on this PC's behalf.
Json PeerJson(const std::string& id, const std::string& name, const std::string& platform, const std::string& fp, const std::string& ip,
              int port) {
  return Json::Object({{"id", id}, {"name", name}, {"platform", platform}, {"fingerprint", fp}, {"ip", ip}, {"tlsPort", port}});
}

void PairingGet(HttpResponse& res) {
  auto& app = App::I();
  Json reqs = Json::Array(), addrs = Json::Array(), out = Json::Array(), nearList = Json::Array();
  Json code;
  int64_t expires = 0;
  bool lan;
  int lanPort;
  std::string name;
  std::vector<std::string> pairedIds;
  {
    std::lock_guard lk(app.mu);
    app.PruneRequestsLocked();
    if (!app.pairing.code.empty() && NowMs() < app.pairing.expiresAt) {
      code = app.pairing.code;
      expires = app.pairing.expiresAt;
    }
    for (auto& r : app.requests)
      if (r.state == 0)
        reqs.push(Json::Object({{"id", r.id}, {"name", r.name}, {"platform", r.platform}, {"fingerprint", r.fingerprint}, {"ip", r.ip},
                                {"createdAt", r.createdAt}, {"expiresAt", r.expiresAt}}));
    lan = app.cfg.lanEnabled && app.lanRunning;
    lanPort = app.cfg.lanPort;
    name = app.cfg.deviceName;
    for (auto& r : app.cfg.remotes) pairedIds.push_back(r.deviceId);
    for (auto& p : app.peers)
      if (p.tlsPort > 0 && std::find(pairedIds.begin(), pairedIds.end(), p.id) == pairedIds.end())
        nearList.push(PeerJson(p.id, p.name, p.platform, p.fingerprint, p.ip, p.tlsPort));
  }
  for (auto& ip : SysInfo::LanIps()) addrs.push(ip);
  auto& R = Remotes::I();
  bool scanning = R.scanning;
  {
    std::lock_guard lk(R.mu);
    for (auto& o : R.outgoing)
      out.push(Json::Object({{"id", o.id}, {"name", o.name}, {"host", o.host}, {"port", o.port}, {"state", o.state}, {"error", o.error}, {"at", o.at}}));
    for (auto& h : R.scan) {
      bool dup = std::find(pairedIds.begin(), pairedIds.end(), h.id) != pairedIds.end();
      for (auto& n : nearList.items()) dup = dup || n.str("id") == h.id;
      if (!dup) nearList.push(PeerJson(h.id, h.name, h.platform, h.fingerprint, h.ip, h.port));
    }
  }
  res.SetJson(200, Json::Object({{"name", name},
                                 {"fingerprint", app.identity.fingerprint()},
                                 {"code", code},
                                 {"codeExpiresAt", expires},
                                 {"lan", lan},
                                 {"port", lanPort},
                                 {"addresses", addrs},
                                 {"network", SysInfo::NetworkName()},
                                 {"requests", reqs},
                                 {"outgoing", out},
                                 {"nearby", nearList},
                                 {"scanning", scanning}}));
}

void PairingPost(const Client& c, const std::string& what, HttpRequest& req, HttpResponse& res) {
  Json b;
  if (!ParseBody(req, res, b)) return;
  auto& app = App::I();
  if (what == "code") {
    if (b["cancel"].asBool()) {
      app.CancelPairing();
      return res.SetJson(200, Json::Object({{"ok", true}}));
    }
    std::string code = app.NewPairingCode();
    app.Log(0, W(c.name) + L" created a pairing code for this PC");
    return res.SetJson(200, Json::Object({{"code", code}}));
  }
  if (what == "answer") {
    std::string err;
    if (!app.AnswerPairRequest(b.str("id"), b["accept"].asBool(), err)) return res.SetError(409, err);
    Remotes::I().RefreshNow();
    return res.SetJson(200, Json::Object({{"ok", true}}));
  }
  if (what == "scan") {
    Remotes::I().Scan();
    return res.SetJson(202, Json::Object({{"ok", true}}));
  }
  if (what == "send") {
    std::string host = b.str("host");
    int64_t port = b["port"].asInt(47102);
    if (host.empty() || host.size() > 64 || host.find_first_not_of("0123456789abcdefABCDEF.:") != std::string::npos || port <= 0 || port > 65535)
      return res.SetError(400, "Give an IP address, like 192.168.1.23");
    std::string code = b.str("code");
    if (code.empty()) {
      Remotes::I().SendRequest(host, (int)port, b.str("fingerprint"));
      return res.SetJson(202, Json::Object({{"ok", true}}));
    }
    std::string name, seen, err;
    if (!Remotes::I().Probe(host, (int)port, name, seen, err)) return res.SetError(502, err);
    if (!b.str("fingerprint").empty() && b.str("fingerprint") != seen)
      return res.SetError(409, "The device at that address presented a different key than it announced. Not pairing.");
    if (!Remotes::I().Pair(host, (int)port, seen, code, err)) return res.SetError(403, err);
    return res.SetJson(200, Json::Object({{"ok", true}, {"name", name}}));
  }
  res.SetError(404, "Unknown endpoint");
}

void Folders(const Client& c, HttpResponse& res) {
  auto& app = App::I();
  Json arr = Json::Array();
  {
  std::lock_guard lk(app.mu);
  for (auto& f : app.cfg.folders) {
    if (!f.webAccess) continue;
    arr.push(Json::Object({{"id", f.id},
                           {"deviceId", app.identity.deviceId()},
                           {"name", f.name},
                           {"path", Narrow(f.path)},
                           {"webAccess", true},
                           {"readOnly", f.readOnly}}));
  }
  }
  AppendVirtualFolders(c, arr);
  res.SetJson(200, arr);
}

void List(const Client& c, HttpRequest& req, HttpResponse& res) {
  if (!c.can("files.read")) return res.SetError(403, "No read permission");
  if (IsVirtual(req.param("folder"))) {
    auto v = FindVirtual(req.param("folder"));
    if (!v) return res.SetError(404, "That device is offline or stopped sharing this folder");
    return VList(*v, req.param("path").empty() ? "/" : req.param("path"), res);
  }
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
  std::string folderId = b.str("folder");
  if (IsVirtual(folderId)) {
    if (!FindVirtual(folderId)) return res.SetError(404, "That device is offline or stopped sharing this folder");
  } else {
    auto f = WebFolder(folderId);
    if (!f) return res.SetError(404, "Shared folder not found");
    std::wstring p;
    if (auto e = fs::Resolve(*f, b.str("path"), p)) return Fail(res, e);
    DWORD a = GetFileAttributesW(p.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) return res.SetError(404, "File not found");
  }
  std::string t = Base64Url(RandomBytes(24));
  {
    std::lock_guard lk(ticketMu);
    int64_t now = NowMs();
    for (auto it = tickets.begin(); it != tickets.end();) it = it->second.expiresAt < now ? tickets.erase(it) : std::next(it);
    tickets[t] = {c.id, folderId, b.str("path"), now + 60 * 1000};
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
  if (IsVirtual(t.folderId)) {
    auto v = FindVirtual(t.folderId);
    if (!v) return res.SetError(404, "That device is offline or stopped sharing this folder");
    return VDownload(clientName, *v, t.path, res);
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
  if (IsVirtual(req.param("folder"))) {
    auto v = FindVirtual(req.param("folder"));
    if (!v) return res.SetError(404, "That device is offline or stopped sharing this folder");
    return VUpload(c, *v, req, res);
  }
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
  if (IsVirtual(b.str("folder"))) {
    auto v = FindVirtual(b.str("folder"));
    if (!v) return res.SetError(404, "That device is offline or stopped sharing this folder");
    return VFileOp(c, *v, op, b, res);
  }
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
    arr.push(Json::Object({{"id", p.id}, {"name", p.name}, {"platform", p.platform}, {"fingerprint", p.fingerprint}, {"ip", p.ip},
                           {"tlsPort", p.tlsPort}, {"lastSeen", p.lastSeen}}));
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
  if (p == "/api/v1/pair/request" && m == "POST") return PairRequestPost(req, res);
  if (p == "/api/v1/pair/request" && m == "GET") return PairRequestGet(req, res);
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
  if (p == "/api/v1/relay/shares" && m == "PUT") return relay::HandleShares(*client, req, res);
  if (p == "/api/v1/relay/next" && m == "GET") return relay::HandleNext(*client, req, res);
  if (p == "/api/v1/relay/done" && m == "POST") return relay::HandleDone(*client, req, res);
  if (p == "/api/v1/relay/data" && m == "PUT") return relay::HandleDataPut(*client, req, res);
  if (p == "/api/v1/relay/data" && m == "GET") return relay::HandleDataGet(*client, req, res);
  if (p == "/api/v1/unpair" && m == "POST") return Unpair(*client, res);
  if (p == "/api/v1/pairing" || p.rfind("/api/v1/pairing/", 0) == 0) {
    if (!client->can("pairing")) return res.SetError(403, "This browser may not manage pairing. Allow “Manage pairing” for it on the PC under Connected apps.");
    if (p == "/api/v1/pairing" && m == "GET") return PairingGet(res);
    if (m == "POST") return PairingPost(*client, p.substr(16), req, res);
  }
  res.SetError(404, "Unknown endpoint");
}

}  // namespace cx
