#pragma once
#include <atomic>
#include <thread>

namespace cx {

/**
 * LAN discovery: every 5 s each CloudAx device announces itself on UDP
 * multicast 239.255.67.88:47101 (TTL 1, never leaves the local network) and
 * listens for others. Announcements only carry public info: id, name,
 * platform, key fingerprint. Discovering a device never grants it access.
 */
class Discovery {
 public:
  void Start();
  void Stop();
  ~Discovery() { Stop(); }

 private:
  void Run();
  std::thread thread_;
  std::atomic<bool> running_{false};
};

}  // namespace cx
