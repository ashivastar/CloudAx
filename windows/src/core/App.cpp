#include "App.h"

#include <algorithm>
#include <fstream>

#include "Util.h"

namespace cx {

App& App::I() {
  static App app;
  return app;
}

bool App::Init(std::wstring& error) {
  startedAt = NowMs();
  std::string err;
  if (!identity.Load(err)) {
    error = Widen(err);
    return false;
  }
  sys = SysInfo::Query();
  std::lock_guard lk(mu);
  cfg.Load();
  if (cfg.deviceName.empty()) cfg.deviceName = sys.hostname.empty() ? "Windows PC" : sys.hostname;
  if (cfg.port < 1024 || cfg.port > 65535) cfg.port = 47100;
  SaveLocked();
  return true;
}

void App::Shutdown() {
  std::lock_guard lk(mu);
  SaveLocked();
}

void App::SaveLocked() {
  if (!cfg.Save()) Log(2, L"Could not save settings to " + Config::FilePath());
}

std::string App::NewPairingCode() {
  std::lock_guard lk(mu);
  pairing.code = RandomCode();
  pairing.expiresAt = NowMs() + 5 * 60 * 1000;
  pairing.attempts = 0;
  Log(0, L"New pairing code created (valid for 5 minutes)");
  return pairing.code;
}

void App::CancelPairing() {
  std::lock_guard lk(mu);
  pairing = {};
}

std::optional<std::pair<Client, std::string>> App::CompletePairing(const std::string& codeIn, const std::string& name,
                                                                   const std::string& fingerprint, const std::string& platform,
                                                                   std::string& error) {
  std::string code;
  for (char c : codeIn)
    if (isalnum((unsigned char)c)) code += (char)toupper((unsigned char)c);

  std::lock_guard lk(mu);
  if (pairing.code.empty() || NowMs() > pairing.expiresAt) {
    pairing = {};
    error = "No active pairing code. Create one in the CloudAx app on this PC.";
    return std::nullopt;
  }
  if (!ConstantTimeEquals(code, pairing.code)) {
    if (++pairing.attempts >= 5) {
      pairing = {};
      Log(1, L"Pairing code cancelled after 5 wrong attempts");
      error = "Too many wrong attempts. Create a new code on this PC.";
    } else {
      error = "Wrong pairing code.";
    }
    return std::nullopt;
  }
  pairing = {};  // single use
  auto r = AddClientLocked(name, fingerprint, platform);
  Log(0, L"Paired with " + Widen(r.first.name) + L" (read-only access)");
  return r;
}

std::pair<Client, std::string> App::AddClientLocked(const std::string& name, const std::string& fingerprint, const std::string& platform) {
  std::string token = Base64Url(RandomBytes(32));
  Client c;
  c.id = "cli-" + HexEncode(RandomBytes(6));
  c.name = name.empty() ? "Web browser" : name.substr(0, 80);
  c.fingerprint = fingerprint.substr(0, 64);
  c.platform = platform == "android" || platform == "windows" || platform == "chromeos" ? platform : "web";
  c.tokenHash = Sha256Hex(token);
  // Read-only by default. Write/delete are granted from this PC, never from the paired app itself.
  c.permissions = {"files.read", "diagnostics"};
  c.pairedAt = c.lastSeen = NowMs();
  // Pairing the same key again replaces the old entry (and its token) instead of adding a duplicate.
  if (!c.fingerprint.empty())
    std::erase_if(cfg.clients, [&](const Client& x) { return x.fingerprint == c.fingerprint && x.platform == c.platform; });
  cfg.clients.push_back(c);
  SaveLocked();
  return {c, token};
}

static std::string Clean(const std::string& s, size_t max) {
  std::string o;
  for (unsigned char ch : s)
    if (ch >= 0x20 && ch != 0x7f) o += (char)ch;
  return o.substr(0, max);
}

static std::string Platform(const std::string& p) {
  return p == "android" || p == "windows" || p == "chromeos" ? p : "web";
}

void App::PruneRequestsLocked() {
  int64_t now = NowMs();
  std::erase_if(requests, [&](const PairRequest& r) { return now > r.expiresAt; });
  std::erase_if(reserved, [&](const Reserved& r) { return now > r.expiresAt; });
}

int App::PendingRequests() {
  std::lock_guard lk(mu);
  PruneRequestsLocked();
  int n = 0;
  for (auto& r : requests) n += r.state == 0;
  return n;
}

std::string App::AddPairRequest(PairRequest r, std::string& error) {
  r.name = Clean(r.name, 80);
  r.platform = Platform(r.platform);
  r.fingerprint = Clean(r.fingerprint, 64);
  r.deviceId = Clean(r.deviceId, 64);
  if (r.name.empty() || r.fingerprint.size() < 8) {
    error = "name and fingerprint are required";
    return {};
  }
  if (r.fingerprint == identity.fingerprint()) {
    error = "A device can't pair with itself";
    return {};
  }
  std::lock_guard lk(mu);
  PruneRequestsLocked();
  // one open request per key; a new one replaces the old
  std::erase_if(requests, [&](const PairRequest& x) { return x.state == 0 && x.fingerprint == r.fingerprint; });
  int pending = 0;
  for (auto& x : requests) pending += x.state == 0;
  if (pending >= 5) {
    error = "This PC already has 5 pairing requests waiting. Try again in a couple of minutes.";
    return {};
  }
  r.id = "req-" + HexEncode(RandomBytes(6));
  r.secret = Base64Url(RandomBytes(24));
  r.createdAt = NowMs();
  r.expiresAt = r.createdAt + 2 * 60 * 1000;
  r.state = 0;
  requests.push_back(r);
  Log(0, Widen(r.name) + L" wants to pair (from " + Widen(r.ip) + L"). Accept or reject it under Pair a device.");
  return r.secret;
}

bool App::AnswerPairRequest(const std::string& id, bool accept, std::string& error) {
  std::lock_guard lk(mu);
  PruneRequestsLocked();
  for (auto& r : requests) {
    if (r.id != id) continue;
    if (r.state != 0) {
      error = "This request was already answered.";
      return false;
    }
    if (!accept) {
      r.state = 2;
      Log(0, L"Rejected the pairing request from " + Widen(r.name));
      return true;
    }
    auto [c, token] = AddClientLocked(r.name, r.fingerprint, r.platform);
    r.state = 1;
    r.token = token;
    r.clientId = c.id;
    r.expiresAt = NowMs() + 2 * 60 * 1000;  // time for the requester to collect it
    if (r.backPort > 0 && !r.backToken.empty() && !r.deviceId.empty()) {
      RemoteLink l;
      l.deviceId = r.deviceId;
      l.name = r.name;
      for (const char* suffix : {" (Android)", " (Windows)", " (ChromeOS)"}) {
        size_t n = strlen(suffix);
        if (l.name.size() > n && l.name.compare(l.name.size() - n, n, suffix) == 0) l.name.resize(l.name.size() - n);
      }
      l.platform = r.platform;
      l.host = r.ip;
      l.port = r.backPort;
      l.fingerprint = r.fingerprint;
      l.token = r.backToken;
      l.pairedAt = NowMs();
      // Already linked to that device's key: keep the address that works.
      bool known = std::any_of(cfg.remotes.begin(), cfg.remotes.end(),
                               [&](const RemoteLink& x) { return x.deviceId == l.deviceId && x.fingerprint == l.fingerprint; });
      if (!known) {
        cfg.remotes.push_back(l);
        SaveLocked();
      }
      Log(0, L"Paired with " + Widen(r.name) + L" both ways — you can open its shared folders too");
    } else {
      Log(0, L"Paired with " + Widen(r.name) + L" (read-only access)");
    }
    return true;
  }
  error = "That request has expired.";
  return false;
}

std::string App::ReserveClient(const std::string& name, const std::string& fingerprint, const std::string& platform) {
  std::string token = Base64Url(RandomBytes(32));
  Reserved r;
  r.client.id = "cli-" + HexEncode(RandomBytes(6));
  r.client.name = Clean(name, 80);
  r.client.fingerprint = Clean(fingerprint, 64);
  r.client.platform = Platform(platform);
  r.client.tokenHash = Sha256Hex(token);
  r.client.permissions = {"files.read", "diagnostics"};
  r.expiresAt = NowMs() + 3 * 60 * 1000;
  std::lock_guard lk(mu);
  PruneRequestsLocked();
  reserved.push_back(r);
  return token;
}

void App::ActivateReserved(const std::string& token, bool keep) {
  std::string h = Sha256Hex(token);
  std::lock_guard lk(mu);
  for (auto it = reserved.begin(); it != reserved.end(); ++it) {
    if (it->client.tokenHash != h) continue;
    if (keep) {
      Client c = it->client;
      c.pairedAt = c.lastSeen = NowMs();
      std::erase_if(cfg.clients, [&](const Client& x) { return x.fingerprint == c.fingerprint && x.platform == c.platform; });
      cfg.clients.push_back(c);
      SaveLocked();
    }
    reserved.erase(it);
    return;
  }
}

void App::Log(int level, const std::wstring& text) {
  {
    std::lock_guard lk(logMu);
    logs.push_front({NowMs(), level, text});
    while (logs.size() > 500) logs.pop_back();
  }
  // Append to a log file too. Never log tokens, keys or codes.
  static std::mutex fileMu;
  std::lock_guard fl(fileMu);
  std::ofstream f(AppDataDir() + L"\\cloudax.log", std::ios::app | std::ios::binary);
  if (f) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char ts[32];
    snprintf(ts, sizeof ts, "%04d-%02d-%02d %02d:%02d:%02d ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    f << ts << (level == 2 ? "ERROR " : level == 1 ? "WARN  " : "INFO  ") << Narrow(text) << "\n";
  }
  Notify();
}

void App::Notify() {
  if (hwnd && !refreshPending.exchange(true)) PostMessageW(hwnd, WM_APP_REFRESH, 0, 0);
}

bool App::SetRunAtStartup(bool on) {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS)
    return false;
  LSTATUS rc;
  if (on) {
    std::wstring cmd = L"\"" + ExePath() + L"\" --background";
    rc = RegSetValueExW(k, L"CloudAx", 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
  } else {
    rc = RegDeleteValueW(k, L"CloudAx");
    if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
  }
  RegCloseKey(k);
  return rc == ERROR_SUCCESS;
}

}  // namespace cx
