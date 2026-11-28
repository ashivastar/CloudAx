#include "Relay.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>

#include "../core/App.h"
#include "../core/Util.h"

namespace cx::relay {

namespace {

struct Job {
  std::string id, clientId;
  Json body;
  bool done = false;
  FsError err;
  Json result;
  std::wstring dataFile;  // read: browser -> here; write: here -> browser
  uint64_t dataSize = 0;
};

std::mutex m;
std::condition_variable cv;
std::map<std::string, BrowserShares> browsers;
std::map<std::string, std::deque<std::shared_ptr<Job>>> queues;
std::map<std::string, std::shared_ptr<Job>> jobs;

constexpr int64_t kOnlineMs = 40000;

std::shared_ptr<Job> Enqueue(const std::string& clientId, Json body, std::wstring dataFile = L"", uint64_t dataSize = 0) {
  auto j = std::make_shared<Job>();
  j->id = "job-" + HexEncode(RandomBytes(8));
  j->clientId = clientId;
  j->dataFile = std::move(dataFile);  // set before the job is visible to the browser
  j->dataSize = dataSize;
  body.set("id", j->id);
  j->body = std::move(body);
  std::lock_guard lk(m);
  jobs[j->id] = j;
  queues[clientId].push_back(j);
  cv.notify_all();
  return j;
}

/** Waits for the browser to finish the job. Times out if it never picks it up. */
FsError Wait(const std::shared_ptr<Job>& j, int pickupMs, int totalMs) {
  std::unique_lock lk(m);
  auto start = std::chrono::steady_clock::now();
  auto picked = [&] {
    auto& q = queues[j->clientId];
    return std::find(q.begin(), q.end(), j) == q.end();
  };
  bool ok = cv.wait_for(lk, std::chrono::milliseconds(pickupMs), [&] { return j->done || picked(); }) &&
            cv.wait_until(lk, start + std::chrono::milliseconds(totalMs), [&] { return j->done; });
  if (!ok) {
    auto& q = queues[j->clientId];
    q.erase(std::remove(q.begin(), q.end(), j), q.end());
    jobs.erase(j->id);
    return {504, "The browser sharing this folder didn't answer. Is its CloudAx tab still open?"};
  }
  jobs.erase(j->id);
  return j->err;
}

std::shared_ptr<Job> JobFor(const Client& c, const std::string& id) {
  std::lock_guard lk(m);
  auto it = jobs.find(id);
  return it != jobs.end() && it->second->clientId == c.id ? it->second : nullptr;
}

}  // namespace

std::vector<BrowserShares> Online() {
  std::vector<BrowserShares> out;
  int64_t now = NowMs();
  std::lock_guard lk(m);
  for (auto& [id, b] : browsers)
    if (now - b.lastPoll < kOnlineMs && !b.shares.empty()) out.push_back(b);
  return out;
}

bool FindShare(const std::string& clientId, const std::string& shareId, Share& out, std::string& clientName) {
  std::lock_guard lk(m);
  auto it = browsers.find(clientId);
  if (it == browsers.end() || NowMs() - it->second.lastPoll >= kOnlineMs) return false;
  for (auto& s : it->second.shares)
    if (s.id == shareId) {
      out = s;
      clientName = it->second.clientName;
      return true;
    }
  return false;
}

FsError Control(const std::string& clientId, Json job, Json& result) {
  auto j = Enqueue(clientId, std::move(job));
  FsError e = Wait(j, 30000, 60000);
  if (!e) result = j->result;
  return e;
}

FsError Fetch(const std::string& clientId, const std::string& folder, const std::string& path, std::wstring& tempFile, uint64_t& size) {
  auto j = Enqueue(clientId, Json::Object({{"op", "read"}, {"folder", folder}, {"path", path}}), TempFile());
  FsError e = Wait(j, 30000, 30 * 60 * 1000);
  if (e) {
    DeleteFileW(j->dataFile.c_str());
    return e;
  }
  tempFile = j->dataFile;
  size = j->dataSize;
  return {};
}

FsError Store(const std::string& clientId, const std::string& folder, const std::string& parent, const std::string& name,
              const std::wstring& srcFile, uint64_t size) {
  auto j = Enqueue(clientId, Json::Object({{"op", "write"}, {"folder", folder}, {"path", parent}, {"name", name}, {"size", size}}), srcFile, size);
  return Wait(j, 30000, 30 * 60 * 1000);
}

std::wstring TempFile() {
  std::wstring dir = AppDataDir() + L"\\relay";
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir + L"\\" + Widen(HexEncode(RandomBytes(12))) + L".tmp";
}

void ClearTemp() {
  std::wstring dir = AppDataDir() + L"\\relay";
  WIN32_FIND_DATAW d;
  HANDLE h = FindFirstFileW((dir + L"\\*.tmp").c_str(), &d);
  if (h == INVALID_HANDLE_VALUE) return;
  do DeleteFileW((dir + L"\\" + d.cFileName).c_str());
  while (FindNextFileW(h, &d));
  FindClose(h);
}

// ------------------------------------------------------------ browser side

void HandleShares(const Client& c, HttpRequest& req, HttpResponse& res) {
  std::string raw;
  Json b;
  if (!req.ReadAll(raw, 64 * 1024) || !Json::Parse(raw, b)) return res.SetError(400, "Invalid JSON body");
  BrowserShares bs;
  bs.clientId = c.id;
  bs.clientName = c.name;
  bs.lastPoll = NowMs();
  for (auto& f : b["folders"].items()) {
    Share s{f.str("id").substr(0, 40), f.str("name").substr(0, 80), f["readOnly"].asBool()};
    if (!s.id.empty() && s.id.find('~') == std::string::npos) bs.shares.push_back(s);
  }
  bool changed;
  {
    std::lock_guard lk(m);
    auto& cur = browsers[c.id];
    changed = cur.shares.size() != bs.shares.size();
    cur = bs;
  }
  if (changed) App::I().Log(0, Widen(c.name) + L" is sharing " + std::to_wstring(bs.shares.size()) + L" folder(s) through this PC");
  App::I().Notify();
  res.SetJson(200, Json::Object({{"ok", true}}));
}

void HandleNext(const Client& c, HttpRequest&, HttpResponse& res) {
  std::unique_lock lk(m);
  browsers[c.id].lastPoll = NowMs();
  if (browsers[c.id].clientId.empty()) browsers[c.id].clientId = c.id, browsers[c.id].clientName = c.name;
  auto& q = queues[c.id];
  cv.wait_for(lk, std::chrono::seconds(25), [&] { return !q.empty(); });
  browsers[c.id].lastPoll = NowMs();
  if (q.empty()) {
    res.status = 204;
    return;
  }
  auto j = q.front();
  q.pop_front();
  cv.notify_all();  // "picked up"
  res.SetJson(200, j->body);
}

void HandleDone(const Client& c, HttpRequest& req, HttpResponse& res) {
  std::string raw;
  Json b;
  if (!req.ReadAll(raw, 16 * 1024 * 1024) || !Json::Parse(raw, b)) return res.SetError(400, "Invalid JSON body");
  auto j = JobFor(c, b.str("id"));
  if (!j) return res.SetError(404, "Unknown job");
  {
    std::lock_guard lk(m);
    if (!b["ok"].asBool()) j->err = {(int)b["status"].asInt(500), b.str("error").empty() ? "Failed on the sharing browser" : b.str("error")};
    j->result = b["result"];
    j->done = true;
  }
  cv.notify_all();
  res.SetJson(200, Json::Object({{"ok", true}}));
}

void HandleDataPut(const Client& c, HttpRequest& req, HttpResponse& res) {
  auto j = JobFor(c, req.param("id"));
  if (!j || j->dataFile.empty()) return res.SetError(404, "Unknown job");
  HANDLE h = CreateFileW(j->dataFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
  if (h == INVALID_HANDLE_VALUE) return res.SetError(500, "Can't stage the file on the PC");
  std::string buf(256 * 1024, '\0');
  uint64_t total = 0;
  bool ok = true;
  for (;;) {
    int n = req.ReadSome(buf.data(), (int)buf.size());
    if (n == 0) break;
    DWORD w = 0;
    if (n < 0 || !WriteFile(h, buf.data(), n, &w, nullptr)) {
      ok = false;
      break;
    }
    total += n;
  }
  CloseHandle(h);
  if (!ok || total != req.contentLength) return res.SetError(400, "Transfer interrupted");
  {
    std::lock_guard lk(m);
    j->dataSize = total;
  }
  res.SetJson(200, Json::Object({{"ok", true}}));
}

void HandleDataGet(const Client& c, HttpRequest& req, HttpResponse& res) {
  auto j = JobFor(c, req.param("id"));
  if (!j || j->dataFile.empty()) return res.SetError(404, "Unknown job");
  res.isFile = true;
  res.filePath = j->dataFile;
  res.fileOffset = 0;
  res.fileLength = j->dataSize;
  res.contentType = "application/octet-stream";
}

}  // namespace cx::relay
