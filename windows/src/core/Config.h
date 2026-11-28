#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace cx {

struct SharedFolder {
  std::string id;
  std::string name;
  std::wstring path;
  bool webAccess = true;
  bool readOnly = false;
};

/** A paired app (browser or another device) allowed to talk to this PC. */
struct Client {
  std::string id;
  std::string name;
  std::string fingerprint;
  std::string platform;  // "web", "android", ...
  std::string tokenHash;  // SHA-256 hex of the bearer token; the token itself is never stored
  std::vector<std::string> permissions;
  int64_t pairedAt = 0;
  int64_t lastSeen = 0;
  bool can(const std::string& p) const;
};

/** Another device (e.g. a phone) whose shared folders this PC can open. */
struct RemoteLink {
  std::string deviceId;
  std::string name;
  std::string platform;
  std::string host;
  int port = 0;
  std::string fingerprint;  // pinned TLS key
  std::string token;        // in memory only; stored DPAPI-encrypted
  int64_t pairedAt = 0;
};

struct Config {
  std::string deviceName;
  int port = 47100;
  bool closeToTray = true;
  bool startWithWindows = false;
  /** Accept paired phones/devices on the local network (HTTPS, port lanPort). Off until the user allows it. */
  bool lanEnabled = false;
  int lanPort = 47102;
  /** Developer option: address the LAN listener binds to ("0.0.0.0" = all networks). */
  std::string lanBind = "0.0.0.0";
  std::string webPanelUrl = "http://127.0.0.1:47100";  // built-in panel (see net/WebPanel)
  std::vector<SharedFolder> folders;
  std::vector<Client> clients;
  std::vector<RemoteLink> remotes;

  bool Load();
  bool Save() const;
  static std::wstring FilePath();
};

}  // namespace cx
