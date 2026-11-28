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
  std::string tokenHash;  // SHA-256 hex of the bearer token; the token itself is never stored
  std::vector<std::string> permissions;
  int64_t pairedAt = 0;
  int64_t lastSeen = 0;
  bool can(const std::string& p) const;
};

struct Config {
  std::string deviceName;
  int port = 47100;
  bool closeToTray = true;
  bool startWithWindows = false;
  std::string webPanelUrl = "http://localhost:3000";
  std::vector<SharedFolder> folders;
  std::vector<Client> clients;

  bool Load();
  bool Save() const;
  static std::wstring FilePath();
};

}  // namespace cx
