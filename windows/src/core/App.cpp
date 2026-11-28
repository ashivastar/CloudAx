#include "App.h"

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
  cfg.clients.push_back(c);
  SaveLocked();
  Log(0, L"Paired with " + Widen(c.name) + L" (read-only access)");
  return std::make_pair(c, token);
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
