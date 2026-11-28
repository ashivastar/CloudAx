#pragma once
#include "../core/Platform.h"

#include <cstdint>
#include <string>
#include <vector>

#include "../core/Config.h"
#include "../core/FileService.h"
#include "../core/Json.h"
#include "HttpServer.h"

namespace cx::relay {

/**
 * Folders shared by a *browser* (e.g. Chrome on a Chromebox) through this PC.
 *
 * A browser can't accept connections, so it keeps asking this PC for work
 * (long-poll /api/v1/relay/next). When another device opens one of its
 * folders, the PC queues a job, the browser performs it with the File System
 * Access API and answers; file bytes are staged in a temp file on the PC.
 * Shares exist only while the browser tab keeps polling.
 */
struct Share {
  std::string id, name;
  bool readOnly = false;
};

struct BrowserShares {
  std::string clientId, clientName;
  std::vector<Share> shares;
  int64_t lastPoll = 0;
};

/** Browsers that polled within the last ~40 s. */
std::vector<BrowserShares> Online();
bool FindShare(const std::string& clientId, const std::string& shareId, Share& out, std::string& clientName);

// --- used by the agent API (other devices) and the PC's own UI
FsError Control(const std::string& clientId, Json job, Json& result);  // list / mkdir / rename / delete
FsError Fetch(const std::string& clientId, const std::string& folder, const std::string& path, std::wstring& tempFile, uint64_t& size);
FsError Store(const std::string& clientId, const std::string& folder, const std::string& parent, const std::string& name,
              const std::wstring& srcFile, uint64_t size);

/** A temp file path in %LOCALAPPDATA%\CloudAx\relay (cleared at start-up). */
std::wstring TempFile();
void ClearTemp();

// --- HTTP endpoints called by the sharing browser itself
void HandleShares(const Client& c, HttpRequest& req, HttpResponse& res);
void HandleNext(const Client& c, HttpRequest& req, HttpResponse& res);
void HandleDone(const Client& c, HttpRequest& req, HttpResponse& res);
void HandleDataPut(const Client& c, HttpRequest& req, HttpResponse& res);
void HandleDataGet(const Client& c, HttpRequest& req, HttpResponse& res);

}  // namespace cx::relay
