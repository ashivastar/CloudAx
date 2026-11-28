#pragma once
#include "Platform.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Config.h"
#include "Json.h"

namespace cx {

struct RemoteFolder {
  std::string id, name;
  bool readOnly = false;
};

struct RemoteStatus {
  bool checked = false, online = false, revoked = false;
  int64_t latencyMs = -1, lastSeen = 0;
  std::string os, localIp, error;
  std::vector<RemoteFolder> folders;
  std::vector<std::string> perms;
  bool can(const std::string& p) const;
};

struct RemoteEntry {
  std::string name;
  bool dir = false;
  uint64_t size = 0;
  int64_t modified = 0;
};

struct RTransfer {
  int id = 0;
  bool upload = false;
  std::wstring name;
  std::string device;
  uint64_t done = 0, total = 0;
  int state = 0;  // 0 running, 1 done, 2 failed, 3 canceled
  std::string error;
  std::wstring savedTo;
  std::shared_ptr<std::atomic<bool>> cancel;
};

/**
 * This PC as a *client* of other CloudAx devices (phones sharing folders).
 * Links live in App::cfg.remotes (App::mu). Status, the open folder view and
 * transfers live here under Remotes::mu. Never hold both locks at once.
 */
class Remotes {
 public:
  static Remotes& I();
  void Start();
  void Stop();

  std::mutex mu;
  std::map<std::string, RemoteStatus> status;
  std::vector<RTransfer> transfers;

  struct Browse {
    std::string deviceId, folderId, folderName, path = "/";
    std::vector<RemoteEntry> entries;
    bool loading = false;
    std::string error;
    int gen = 0;
  } browse;

  // --- pairing (blocking; call from a worker thread or accept a short wait)
  bool Probe(const std::string& host, int port, std::string& name, std::string& fingerprint, std::string& error);
  bool Pair(const std::string& host, int port, const std::string& fingerprint, const std::string& code, std::string& error);
  void Forget(const std::string& deviceId);
  void RefreshNow();

  // --- folder view (async; results land in `browse`, then App::Notify())
  void Open(const std::string& deviceId, const std::string& folderId, const std::string& folderName, const std::string& path);
  void Close();
  void Reload();
  void Download(const RemoteEntry& e);
  void Upload(const std::vector<std::wstring>& files);
  void Mkdir(const std::string& name);
  void Remove(const RemoteEntry& e);
  void Cancel(int transferId);

 private:
  Remotes() = default;
  void Loop();
  void PollOne(RemoteLink link);
  bool LinkFor(const std::string& deviceId, RemoteLink& out);
  void Fail(const std::string& msg);
  std::thread thread_;
  std::atomic<bool> running_{false};
  std::atomic<int> nextId_{1};
  std::atomic<bool> pollNow_{false};
};

}  // namespace cx
