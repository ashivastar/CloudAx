#include "../core/Platform.h"
#include "Discovery.h"

#include "../core/App.h"
#include "../core/Json.h"
#include "../core/Util.h"

namespace cx {

static const char* kGroup = "239.255.67.88";
static const u_short kPort = 47101;

void Discovery::Start() {
  if (running_.exchange(true)) return;
  thread_ = std::thread(&Discovery::Run, this);
}

void Discovery::Stop() {
  if (!running_.exchange(false)) return;
  if (thread_.joinable()) thread_.join();
}

void Discovery::Run() {
  auto& app = App::I();
  SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s == INVALID_SOCKET) {
    app.Log(2, L"Discovery: cannot open UDP socket");
    return;
  }
  BOOL reuse = TRUE;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof reuse);
  sockaddr_in local{};
  local.sin_family = AF_INET;
  local.sin_port = htons(kPort);
  local.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(s, (sockaddr*)&local, sizeof local) != 0) {
    app.Log(2, L"Discovery: UDP port 47101 is busy; nearby devices won't be found");
    closesocket(s);
    return;
  }
  ip_mreq mreq{};
  inet_pton(AF_INET, kGroup, &mreq.imr_multiaddr);
  mreq.imr_interface.s_addr = htonl(INADDR_ANY);
  setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&mreq, sizeof mreq);
  DWORD ttl = 1;
  setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, (const char*)&ttl, sizeof ttl);
  DWORD timeout = 1000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof timeout);

  sockaddr_in group{};
  group.sin_family = AF_INET;
  group.sin_port = htons(kPort);
  inet_pton(AF_INET, kGroup, &group.sin_addr);

  app.Log(0, L"LAN discovery started (UDP multicast 239.255.67.88:47101)");
  int64_t lastSend = 0;
  char buf[2048];
  while (running_) {
    int64_t now = NowMs();
    if (now - lastSend >= 5000) {
      lastSend = now;
      std::string name;
      int port, tlsPort;
      {
        std::lock_guard lk(app.mu);
        name = app.cfg.deviceName;
        port = app.cfg.port;
        tlsPort = app.cfg.lanEnabled && app.lanRunning ? app.cfg.lanPort : 0;
        // Forget devices not heard from for 20 s.
        size_t before = app.peers.size();
        std::erase_if(app.peers, [&](const Peer& p) { return now - p.lastSeen > 20000; });
        if (app.peers.size() != before) app.Notify();
      }
      std::string msg = Json::Object({{"cloudax", 1},
                                      {"id", app.identity.deviceId()},
                                      {"name", name},
                                      {"platform", "windows"},
                                      {"appVersion", CLOUDAX_VERSION},
                                      {"fingerprint", app.identity.fingerprint()},
                                      {"port", port},
                                      {"tlsPort", tlsPort}})
                            .dump();
      sendto(s, msg.data(), (int)msg.size(), 0, (sockaddr*)&group, sizeof group);
    }

    sockaddr_in from{};
    int fromLen = sizeof from;
    int n = recvfrom(s, buf, sizeof buf, 0, (sockaddr*)&from, &fromLen);
    if (n <= 0) continue;
    Json j;
    if (!Json::Parse(std::string_view(buf, n), j) || j["cloudax"].asInt() != 1) continue;
    std::string id = j.str("id");
    if (id.empty() || id == app.identity.deviceId() || id.size() > 64) continue;
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);

    std::lock_guard lk(app.mu);
    Peer* p = nullptr;
    for (auto& x : app.peers)
      if (x.id == id) p = &x;
    bool isNew = !p;
    if (!p) p = &app.peers.emplace_back();
    p->id = id;
    p->name = j.str("name").substr(0, 80);
    p->platform = j.str("platform").substr(0, 16);
    p->fingerprint = j.str("fingerprint").substr(0, 64);
    p->appVersion = j.str("appVersion").substr(0, 16);
    p->port = (int)j["port"].asInt();
    p->tlsPort = (int)j["tlsPort"].asInt();
    p->ip = ip;
    p->lastSeen = NowMs();
    if (isNew) app.Log(0, L"Found " + Widen(p->name) + L" on the local network (" + Widen(ip) + L")");
  }
  setsockopt(s, IPPROTO_IP, IP_DROP_MEMBERSHIP, (const char*)&mreq, sizeof mreq);
  closesocket(s);
}

}  // namespace cx
