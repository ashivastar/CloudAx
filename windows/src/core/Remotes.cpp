#include "Remotes.h"

#include <shlobj.h>

#include <algorithm>

#include "../net/Relay.h"
#include "../net/Remote.h"
#include "App.h"
#include "FileService.h"
#include "Util.h"

namespace cx {

bool RemoteStatus::can(const std::string& p) const { return std::find(perms.begin(), perms.end(), p) != perms.end(); }

Remotes& Remotes::I() {
  static Remotes r;
  return r;
}

void Remotes::Start() {
  if (running_.exchange(true)) return;
  thread_ = std::thread(&Remotes::Loop, this);
}

void Remotes::Stop() {
  if (!running_.exchange(false)) return;
  if (thread_.joinable()) thread_.join();
}

bool Remotes::LinkFor(const std::string& deviceId, RemoteLink& out) {
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  for (auto& r : app.cfg.remotes)
    if (r.deviceId == deviceId) {
      out = r;
      return true;
    }
  return false;
}

static std::string Join(const std::string& parent, const std::string& name) { return parent == "/" ? "/" + name : parent + "/" + name; }

// Folders a *browser* shares through this PC have device ids "web~<clientId>" (see net/Relay).
static bool IsWeb(const std::string& deviceId) { return deviceId.rfind("web~", 0) == 0; }
static std::string WebClient(const std::string& deviceId) { return deviceId.substr(4); }
static std::string WebName(const std::string& deviceId) {
  for (auto& b : relay::Online())
    if (b.clientId == WebClient(deviceId)) return b.clientName;
  return "Browser";
}

// ------------------------------------------------------------ polling

void Remotes::Loop() {
  int64_t last = 0;
  while (running_) {
    int64_t now = NowMs();
    if (pollNow_.exchange(false) || now - last >= 5000) {
      last = now;
      std::vector<RemoteLink> links;
      {
        auto& app = App::I();
        std::lock_guard lk(app.mu);
        // Follow a device whose IP changed: same id and key, announced on the LAN.
        bool changed = false;
        for (auto& r : app.cfg.remotes)
          for (auto& p : app.peers)
            if (p.id == r.deviceId && p.tlsPort > 0 && p.fingerprint == r.fingerprint && (p.ip != r.host || p.tlsPort != r.port)) {
              r.host = p.ip;
              r.port = p.tlsPort;
              changed = true;
            }
        if (changed) app.SaveLocked();
        links = app.cfg.remotes;
      }
      std::vector<std::thread> ts;
      for (auto& l : links) ts.emplace_back(&Remotes::PollOne, this, l);
      for (auto& t : ts) t.join();
      App::I().Notify();
    }
    Sleep(200);
  }
}

void Remotes::RefreshNow() { pollNow_ = true; }

void Remotes::PollOne(RemoteLink l) {
  RemoteClient c(l.host, l.port, l.fingerprint, l.token);
  int64_t t0 = NowMs();
  HttpResult d = c.Call("GET", "/api/v1/device");
  HttpResult f = d.ok() ? c.Call("GET", "/api/v1/folders") : HttpResult{};
  RemoteStatus s;
  {
    std::lock_guard lk(mu);
    s = status[l.deviceId];
  }
  s.checked = true;
  Json dj, fj;
  if (d.ok() && Json::Parse(d.body, dj)) {
    s.online = true;
    s.revoked = false;
    s.error.clear();
    s.latencyMs = (NowMs() - t0) / 2;
    s.lastSeen = NowMs();
    s.os = dj.str("os");
    s.localIp = dj["localIp"].asString();
    s.perms.clear();
    for (auto& p : dj["permissions"].items()) s.perms.push_back(p.asString());
    if (f.ok() && Json::Parse(f.body, fj)) {
      s.folders.clear();
      for (auto& x : fj.items()) s.folders.push_back({x.str("id"), x.str("name"), x["readOnly"].asBool()});
    }
    std::string name = dj.str("name");
    if (!name.empty() && name != l.name) {
      auto& app = App::I();
      std::lock_guard lk(app.mu);
      for (auto& r : app.cfg.remotes)
        if (r.deviceId == l.deviceId) r.name = name;
      app.SaveLocked();
    }
  } else {
    s.revoked = d.status == 401;
    s.online = s.revoked;
    s.latencyMs = -1;
    s.error = s.revoked ? "This phone removed this PC's access. Remove it here and pair again." : d.message();
    if (s.revoked) s.perms.clear();
  }
  std::lock_guard lk(mu);
  status[l.deviceId] = s;
}

// ------------------------------------------------------------ pairing

bool Remotes::Probe(const std::string& host, int port, std::string& name, std::string& fingerprint, std::string& error) {
  RemoteClient c(host, port, "", "");
  HttpResult r = c.Call("GET", "/api/v1/info");
  Json j;
  if (!r.ok() || !Json::Parse(r.body, j)) {
    error = r.message();
    return false;
  }
  if (j.str("service") != "cloudax-agent" || j.str("fingerprint") != c.seenFingerprint()) {
    error = "That isn't a CloudAx device.";
    return false;
  }
  name = j.str("name");
  fingerprint = c.seenFingerprint();
  return true;
}

bool Remotes::Pair(const std::string& host, int port, const std::string& fingerprint, const std::string& code, std::string& error) {
  auto& app = App::I();
  std::string myName;
  {
    std::lock_guard lk(app.mu);
    myName = app.cfg.deviceName;
  }
  RemoteClient c(host, port, fingerprint, "");
  Json body = Json::Object({{"code", code}, {"name", myName + " (Windows)"}, {"fingerprint", app.identity.fingerprint()}, {"platform", "windows"}});
  HttpResult r = c.Call("POST", "/api/v1/pair", &body);
  Json j;
  if (!r.ok() || !Json::Parse(r.body, j)) {
    error = r.message();
    return false;
  }
  RemoteLink l;
  l.deviceId = j["device"].str("id");
  l.name = j["device"].str("name");
  l.platform = j["device"].str("platform");
  l.host = host;
  l.port = port;
  l.fingerprint = fingerprint;
  l.token = j.str("token");
  l.pairedAt = NowMs();
  if (l.deviceId.empty() || l.token.empty()) {
    error = "Unexpected answer from the device";
    return false;
  }
  {
    std::lock_guard lk(app.mu);
    std::erase_if(app.cfg.remotes, [&](const RemoteLink& x) { return x.deviceId == l.deviceId; });
    app.cfg.remotes.push_back(l);
    app.SaveLocked();
  }
  app.Log(0, L"Paired with " + Widen(l.name) + L" — you can now open its shared folders");
  RefreshNow();
  return true;
}

void Remotes::Forget(const std::string& deviceId) {
  RemoteLink l;
  if (!LinkFor(deviceId, l)) return;
  std::thread([l] {
    RemoteClient c(l.host, l.port, l.fingerprint, l.token);
    Json empty = Json::Object();
    c.Call("POST", "/api/v1/unpair", &empty);  // best effort
  }).detach();
  auto& app = App::I();
  {
    std::lock_guard lk(app.mu);
    std::erase_if(app.cfg.remotes, [&](const RemoteLink& x) { return x.deviceId == deviceId; });
    app.SaveLocked();
  }
  {
    std::lock_guard lk(mu);
    status.erase(deviceId);
    if (browse.deviceId == deviceId) browse = {};
  }
  app.Log(0, L"Removed " + Widen(l.name));
}

// ------------------------------------------------------------ folder view

void Remotes::Open(const std::string& deviceId, const std::string& folderId, const std::string& folderName, const std::string& path) {
  {
    std::lock_guard lk(mu);
    browse.deviceId = deviceId;
    browse.folderId = folderId;
    browse.folderName = folderName;
    browse.path = path;
    browse.entries.clear();
    browse.error.clear();
  }
  Reload();
}

void Remotes::Close() {
  std::lock_guard lk(mu);
  browse = {};
}

void Remotes::Fail(const std::string& msg) {
  App::I().Log(2, Widen(msg));
  std::lock_guard lk(mu);
  browse.error = msg;
}

void Remotes::Reload() {
  Browse b;
  {
    std::lock_guard lk(mu);
    browse.loading = true;
    b = browse;
    b.gen = ++browse.gen;
  }
  RemoteLink l;
  if (!IsWeb(b.deviceId) && !LinkFor(b.deviceId, l)) return;
  std::thread([this, b, l] {
    Json j;
    std::vector<RemoteEntry> list;
    std::string err;
    bool got;
    if (IsWeb(b.deviceId)) {
      FsError e = relay::Control(WebClient(b.deviceId), Json::Object({{"op", "list"}, {"folder", b.folderId}, {"path", b.path}}), j);
      got = !e;
      err = e.message;
    } else {
      RemoteClient c(l.host, l.port, l.fingerprint, l.token);
      HttpResult r = c.Call("GET", "/api/v1/fs/list?folder=" + RemoteClient::Encode(b.folderId) + "&path=" + RemoteClient::Encode(b.path));
      got = r.ok() && Json::Parse(r.body, j);
      if (!got) err = r.message();
    }
    if (got) {
      for (auto& x : j.items()) list.push_back({x.str("name"), x.str("kind") == "dir", (uint64_t)x["size"].asNumber(), x["modified"].asInt()});
      std::sort(list.begin(), list.end(), [](const RemoteEntry& a, const RemoteEntry& b2) {
        if (a.dir != b2.dir) return a.dir;
        return _stricmp(a.name.c_str(), b2.name.c_str()) < 0;
      });
    }
    {
      std::lock_guard lk(mu);
      if (browse.gen != b.gen) return;  // user navigated away meanwhile
      browse.loading = false;
      browse.entries = std::move(list);
      browse.error = err;
    }
    App::I().Notify();
  }).detach();
}

static std::wstring DownloadPath(const std::string& name) {
  PWSTR p = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_CREATE, nullptr, &p))) dir = p;
  CoTaskMemFree(p);
  dir += L"\\CloudAx";
  CreateDirectoryW(dir.c_str(), nullptr);
  std::wstring base = Widen(name), stem = base, ext;
  size_t dot = base.find_last_of(L'.');
  if (dot != std::wstring::npos && dot > 0) {
    stem = base.substr(0, dot);
    ext = base.substr(dot);
  }
  std::wstring path = dir + L"\\" + base;
  for (int i = 1; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; ++i) path = dir + L"\\" + stem + L" (" + std::to_wstring(i) + L")" + ext;
  return path;
}

void Remotes::Download(const RemoteEntry& e) {
  Browse b;
  {
    std::lock_guard lk(mu);
    b = browse;
  }
  RemoteLink l;
  bool web = IsWeb(b.deviceId);
  if (web) l.name = WebName(b.deviceId);
  else if (!LinkFor(b.deviceId, l)) return;
  RTransfer t;
  t.id = nextId_++;
  t.name = Widen(e.name);
  t.device = l.name;
  t.total = e.size;
  t.cancel = std::make_shared<std::atomic<bool>>(false);
  {
    std::lock_guard lk(mu);
    transfers.insert(transfers.begin(), t);
  }
  std::thread([this, b, l, e, web, id = t.id, cancel = t.cancel] {
    auto update = [&](auto fn) {
      {
        std::lock_guard lk(mu);
        for (auto& x : transfers)
          if (x.id == id) fn(x);
      }
      App::I().Notify();
    };
    if (web) {
      std::wstring tmp;
      uint64_t size = 0;
      FsError fe = relay::Fetch(WebClient(b.deviceId), b.folderId, Join(b.path, e.name), tmp, size);
      std::wstring dest = DownloadPath(e.name);
      if (!fe && MoveFileExW(tmp.c_str(), dest.c_str(), MOVEFILE_COPY_ALLOWED)) {
        update([&](RTransfer& x) { x.state = 1, x.done = x.total = size, x.savedTo = dest; });
        App::I().Log(0, L"Downloaded " + Widen(e.name) + L" from " + Widen(l.name) + L" to " + dest);
      } else {
        if (!tmp.empty()) DeleteFileW(tmp.c_str());
        update([&](RTransfer& x) { x.state = 2, x.error = fe ? fe.message : "Could not save the file"; });
      }
      return;
    }
    RemoteClient c(l.host, l.port, l.fingerprint, l.token);
    Json body = Json::Object({{"folder", b.folderId}, {"path", Join(b.path, e.name)}});
    HttpResult r = c.Call("POST", "/api/v1/fs/ticket", &body);
    Json j;
    if (!r.ok() || !Json::Parse(r.body, j)) return update([&](RTransfer& x) { x.state = 2, x.error = r.message(); });
    std::string url = j.str("url");
    size_t p = url.find("/api/v1/");
    if (p == std::string::npos) return update([&](RTransfer& x) { x.state = 2, x.error = "Bad download link"; });
    std::wstring dest = DownloadPath(e.name);
    HttpResult d = c.Download(url.substr(p), dest, [&](uint64_t done, uint64_t total) { update([&](RTransfer& x) { x.done = done, x.total = total; }); }, *cancel);
    if (d.ok() && d.error.empty()) {
      update([&](RTransfer& x) { x.state = 1, x.done = x.total, x.savedTo = dest; });
      App::I().Log(0, L"Downloaded " + Widen(e.name) + L" from " + Widen(l.name) + L" to " + dest);
    } else {
      update([&](RTransfer& x) { x.state = *cancel ? 3 : 2, x.error = d.message(); });
    }
  }).detach();
}

void Remotes::Upload(const std::vector<std::wstring>& files) {
  Browse b;
  {
    std::lock_guard lk(mu);
    b = browse;
  }
  RemoteLink l;
  bool web = IsWeb(b.deviceId);
  if (web) l.name = WebName(b.deviceId);
  else if (!LinkFor(b.deviceId, l)) return;
  for (auto& f : files) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
    uint64_t size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    std::wstring name = f.substr(f.find_last_of(L'\\') + 1);
    RTransfer t;
    t.id = nextId_++;
    t.upload = true;
    t.name = name;
    t.device = l.name;
    t.total = size;
    t.cancel = std::make_shared<std::atomic<bool>>(false);
    {
      std::lock_guard lk(mu);
      transfers.insert(transfers.begin(), t);
    }
    std::thread([this, b, l, f, name, size, web, id = t.id, cancel = t.cancel] {
      auto update = [&](auto fn) {
        {
          std::lock_guard lk(mu);
          for (auto& x : transfers)
            if (x.id == id) fn(x);
        }
        App::I().Notify();
      };
      if (web) {
        FsError fe = relay::Store(WebClient(b.deviceId), b.folderId, b.path, Narrow(name), f, size);
        if (!fe) {
          update([&](RTransfer& x) { x.state = 1, x.done = x.total; });
          App::I().Log(0, L"Uploaded " + name + L" to " + Widen(l.name));
          Reload();
        } else {
          update([&](RTransfer& x) { x.state = 2, x.error = fe.message; });
        }
        return;
      }
      // Hash first so the phone can verify what it stored.
      Sha256Stream h;
      HANDLE fh = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
      if (fh == INVALID_HANDLE_VALUE) return update([&](RTransfer& x) { x.state = 2, x.error = "Can't open the file"; });
      std::string buf(256 * 1024, '\0');
      DWORD got = 0;
      while (ReadFile(fh, buf.data(), (DWORD)buf.size(), &got, nullptr) && got) h.Update(buf.data(), got);
      CloseHandle(fh);
      std::string sha = h.FinalHex();
      RemoteClient c(l.host, l.port, l.fingerprint, l.token);
      std::string path = "/api/v1/fs/upload?folder=" + RemoteClient::Encode(b.folderId) + "&path=" + RemoteClient::Encode(b.path) +
                         "&name=" + RemoteClient::Encode(Narrow(name)) + "&sha256=" + sha;
      HttpResult r = c.Upload(path, f, size, [&](uint64_t done, uint64_t) { update([&](RTransfer& x) { x.done = done; }); }, *cancel);
      if (r.ok()) {
        update([&](RTransfer& x) { x.state = 1, x.done = x.total; });
        App::I().Log(0, L"Uploaded " + name + L" to " + Widen(l.name) + L" (SHA-256 verified by the phone)");
        Reload();
      } else {
        update([&](RTransfer& x) { x.state = *cancel ? 3 : 2, x.error = r.message(); });
      }
    }).detach();
  }
}

void Remotes::Mkdir(const std::string& name) {
  Browse b;
  {
    std::lock_guard lk(mu);
    b = browse;
  }
  RemoteLink l;
  if (IsWeb(b.deviceId)) {
    std::thread([this, b, name] {
      Json r;
      if (auto e = relay::Control(WebClient(b.deviceId), Json::Object({{"op", "mkdir"}, {"folder", b.folderId}, {"path", b.path}, {"name", name}}), r))
        Fail(e.message);
      Reload();
    }).detach();
    return;
  }
  if (!LinkFor(b.deviceId, l)) return;
  std::thread([this, b, l, name] {
    RemoteClient c(l.host, l.port, l.fingerprint, l.token);
    Json body = Json::Object({{"folder", b.folderId}, {"path", b.path}, {"name", name}});
    HttpResult r = c.Call("POST", "/api/v1/fs/mkdir", &body);
    if (!r.ok()) Fail(r.message());
    Reload();
  }).detach();
}

void Remotes::Remove(const RemoteEntry& e) {
  Browse b;
  {
    std::lock_guard lk(mu);
    b = browse;
  }
  RemoteLink l;
  if (IsWeb(b.deviceId)) {
    std::thread([this, b, e] {
      Json r;
      if (auto fe = relay::Control(WebClient(b.deviceId), Json::Object({{"op", "delete"}, {"folder", b.folderId}, {"path", Join(b.path, e.name)}}), r))
        Fail(fe.message);
      else
        App::I().Log(1, L"Deleted " + Widen(e.name) + L" on " + Widen(WebName(b.deviceId)));
      Reload();
    }).detach();
    return;
  }
  if (!LinkFor(b.deviceId, l)) return;
  std::thread([this, b, l, e] {
    RemoteClient c(l.host, l.port, l.fingerprint, l.token);
    Json body = Json::Object({{"folder", b.folderId}, {"path", Join(b.path, e.name)}});
    HttpResult r = c.Call("POST", "/api/v1/fs/delete", &body);
    if (r.ok()) App::I().Log(1, L"Deleted " + Widen(e.name) + L" on " + Widen(l.name));
    else Fail(r.message());
    Reload();
  }).detach();
}

void Remotes::Cancel(int transferId) {
  std::lock_guard lk(mu);
  for (auto& t : transfers)
    if (t.id == transferId && t.cancel) *t.cancel = true;
}

}  // namespace cx
