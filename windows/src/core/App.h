#pragma once
#include "Platform.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "Config.h"
#include "Identity.h"
#include "SysInfo.h"

namespace cx {

constexpr UINT WM_APP_REFRESH = WM_APP + 1;
constexpr UINT WM_APP_TRAY = WM_APP + 2;
/** Sent by the installer/uninstaller: quit for real (not just hide to tray). */
constexpr UINT WM_APP_QUIT = WM_APP + 3;
/** Sent by a second launch: bring the existing window to the front. */
constexpr UINT WM_APP_SHOW = WM_APP + 4;

struct Peer {
  std::string id, name, platform, fingerprint, ip, appVersion;
  int port = 0;
  int tlsPort = 0;  // >0 when the device accepts paired apps over the LAN
  int64_t lastSeen = 0;
};

struct LogLine {
  int64_t time;
  int level;  // 0 info, 1 warn, 2 error
  std::wstring text;
};

/** A device asking to pair without a code (protocol 6.4). The user accepts or rejects it on this PC. */
struct PairRequest {
  std::string id;      // public: shown in lists, used to answer
  std::string secret;  // known only to the requester, used to collect the answer
  std::string name, platform, fingerprint, deviceId, ip;
  int backPort = 0;       // the requester also lets this PC in (two-way pairing) ...
  std::string backToken;  // ... with this token, once accepted
  int64_t createdAt = 0, expiresAt = 0;
  int state = 0;  // 0 pending, 1 accepted, 2 rejected
  std::string token, clientId;  // filled on accept, collected once by the requester
};

struct PairingCode {
  std::string code;
  int64_t expiresAt = 0;
  int attempts = 0;
};

/** Process-wide state shared by the UI thread, the HTTP server and discovery. */
class App {
 public:
  static App& I();

  bool Init(std::wstring& error);
  void Shutdown();

  // --- configuration (guarded by mu)
  std::mutex mu;
  Config cfg;
  void SaveLocked();  // call with mu held

  Identity identity;
  SysInfo sys;
  int64_t startedAt = 0;
  bool agentRunning = false;
  std::string agentError;

  // --- LAN (HTTPS) listener for phones and other devices
  bool lanRunning = false;
  std::string lanError;
  std::function<bool(bool on)> setLan;  // installed by main(); starts/stops the listener

  // --- pairing (guarded by mu)
  PairingCode pairing;
  std::string NewPairingCode();
  void CancelPairing();
  /** Returns the new client + bearer token, or nullopt with an error message. */
  std::optional<std::pair<Client, std::string>> CompletePairing(const std::string& code, const std::string& name,
                                                                const std::string& fingerprint, const std::string& platform,
                                                                std::string& error);

  /** Registers a client with a fresh token. Call with mu held. Returns (client, token). */
  std::pair<Client, std::string> AddClientLocked(const std::string& name, const std::string& fingerprint, const std::string& platform);

  // --- pairing requests (guarded by mu)
  std::vector<PairRequest> requests;
  /** Returns the secret the requester polls with, or empty + error. */
  std::string AddPairRequest(PairRequest r, std::string& error);
  bool AnswerPairRequest(const std::string& id, bool accept, std::string& error);
  /** Drops expired requests. Call with mu held. */
  void PruneRequestsLocked();
  int PendingRequests();

  // --- clients this PC reserved for a device it sent a request to (two-way pairing; guarded by mu)
  struct Reserved {
    Client client;
    int64_t expiresAt = 0;
  };
  std::vector<Reserved> reserved;
  std::string ReserveClient(const std::string& name, const std::string& fingerprint, const std::string& platform);
  void ActivateReserved(const std::string& token, bool keep);

  // --- peers found on the LAN (guarded by mu)
  std::vector<Peer> peers;

  // --- activity log (guarded by logMu)
  std::mutex logMu;
  std::deque<LogLine> logs;
  void Log(int level, const std::wstring& text);

  // --- counters
  std::atomic<uint64_t> bytesIn{0}, bytesOut{0};
  std::atomic<int> activeTransfers{0};

  // --- UI notification
  HWND hwnd = nullptr;
  std::atomic<bool> refreshPending{false};
  void Notify();

  // --- start with Windows (unpackaged builds only)
  static bool SetRunAtStartup(bool on);

 private:
  App() = default;
};

}  // namespace cx
