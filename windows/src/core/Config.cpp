#include "Platform.h"
#include "Config.h"
#include "Json.h"
#include "Util.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace cx {

bool Client::can(const std::string& p) const {
  return std::find(permissions.begin(), permissions.end(), p) != permissions.end();
}

std::wstring Config::FilePath() { return AppDataDir() + L"\\config.json"; }

bool Config::Load() {
  std::ifstream f(FilePath(), std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  Json j;
  if (!Json::Parse(ss.str(), j) || !j.isObject()) return false;

  deviceName = j.str("deviceName");
  port = (int)j["port"].asInt(47100);
  closeToTray = j["closeToTray"].asBool(true);
  startWithWindows = j["startWithWindows"].asBool(false);
  lanEnabled = j["lanEnabled"].asBool(false);
  lanPort = (int)j["lanPort"].asInt(47102);
  if (j.has("lanBind")) lanBind = j.str("lanBind");
  if (j.has("webPanelUrl")) webPanelUrl = j.str("webPanelUrl");
  if (webPanelUrl == "http://localhost:3000") webPanelUrl = "http://127.0.0.1:47100";  // old dev-server default

  folders.clear();
  for (auto& f2 : j["folders"].items()) {
    SharedFolder s;
    s.id = f2.str("id");
    s.name = f2.str("name");
    s.path = Widen(f2.str("path"));
    s.webAccess = f2["webAccess"].asBool(true);
    s.readOnly = f2["readOnly"].asBool(false);
    if (!s.id.empty() && !s.path.empty()) folders.push_back(s);
  }
  clients.clear();
  for (auto& c : j["clients"].items()) {
    Client k;
    k.id = c.str("id");
    k.name = c.str("name");
    k.fingerprint = c.str("fingerprint");
    k.platform = c.str("platform");
    k.tokenHash = c.str("tokenHash");
    k.pairedAt = c["pairedAt"].asInt();
    k.lastSeen = c["lastSeen"].asInt();
    for (auto& p : c["permissions"].items()) k.permissions.push_back(p.asString());
    if (!k.id.empty() && k.tokenHash.size() == 64) clients.push_back(k);
  }
  remotes.clear();
  for (auto& r : j["remotes"].items()) {
    RemoteLink l;
    l.deviceId = r.str("deviceId");
    l.name = r.str("name");
    l.platform = r.str("platform");
    l.host = r.str("host");
    l.port = (int)r["port"].asInt();
    l.fingerprint = r.str("fingerprint");
    l.token = Unprotect(r.str("tokenEnc"));
    l.pairedAt = r["pairedAt"].asInt();
    if (!l.deviceId.empty() && !l.token.empty()) remotes.push_back(l);
  }
  return true;
}

bool Config::Save() const {
  Json j = Json::Object({
      {"version", 1},
      {"deviceName", deviceName},
      {"port", port},
      {"closeToTray", closeToTray},
      {"startWithWindows", startWithWindows},
      {"lanEnabled", lanEnabled},
      {"lanPort", lanPort},
      {"lanBind", lanBind},
      {"webPanelUrl", webPanelUrl},
  });
  Json fs = Json::Array();
  for (auto& f : folders)
    fs.push(Json::Object({{"id", f.id}, {"name", f.name}, {"path", Narrow(f.path)}, {"webAccess", f.webAccess}, {"readOnly", f.readOnly}}));
  j.set("folders", fs);
  Json cs = Json::Array();
  for (auto& c : clients) {
    Json perms = Json::Array();
    for (auto& p : c.permissions) perms.push(p);
    cs.push(Json::Object({{"id", c.id},
                          {"name", c.name},
                          {"fingerprint", c.fingerprint},
                          {"platform", c.platform},
                          {"tokenHash", c.tokenHash},
                          {"permissions", perms},
                          {"pairedAt", c.pairedAt},
                          {"lastSeen", c.lastSeen}}));
  }
  j.set("clients", cs);
  Json rs = Json::Array();
  for (auto& r : remotes)
    rs.push(Json::Object({{"deviceId", r.deviceId},
                          {"name", r.name},
                          {"platform", r.platform},
                          {"host", r.host},
                          {"port", r.port},
                          {"fingerprint", r.fingerprint},
                          {"tokenEnc", Protect(r.token)},
                          {"pairedAt", r.pairedAt}}));
  j.set("remotes", rs);

  // Write to a temp file, then atomically replace.
  std::wstring path = FilePath(), tmp = path + L".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    std::string s = j.dump();
    f.write(s.data(), (std::streamsize)s.size());
    if (!f) return false;
  }
  return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

}  // namespace cx
