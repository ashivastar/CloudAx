#include "WebPanel.h"

#include <string>

namespace cx {

static const WebFile* Find(const std::string& path) {
  for (size_t i = 0; i < kWebFileCount; ++i)
    if (path == kWebFiles[i].path) return &kWebFiles[i];
  return nullptr;
}

static bool Load(const WebFile* f, std::string& out) {
  HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(f->resourceId), RT_RCDATA);
  HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
  const void* data = g ? LockResource(g) : nullptr;
  if (!data) return false;
  out.assign(static_cast<const char*>(data), SizeofResource(nullptr, r));
  return true;
}

bool ServeWebPanel(const HttpRequest& req, HttpResponse& res) {
  if (req.method != "GET" && req.method != "HEAD") return false;
  const std::string& p = req.path;
  if (p.rfind("/api/", 0) == 0 || p.find("..") != std::string::npos) return false;

  // Static export with trailing slashes: /files/ -> /files/index.html, also accept /files.
  const WebFile* f = nullptr;
  if (!p.empty() && p.back() == '/') f = Find(p + "index.html");
  else if (!(f = Find(p))) f = Find(p + "/index.html");

  res.headers.push_back({"X-Frame-Options", "DENY"});
  res.headers.push_back({"Referrer-Policy", "no-referrer"});
  if (!f) {
    if (kWebFileCount == 0 || !kWebFiles[0].resourceId) {
      res.status = 200;
      res.contentType = "text/html; charset=utf-8";
      res.body = "<!doctype html><title>CloudAx</title><p style='font-family:system-ui'>CloudAx is running. "
                 "The web panel was not included in this build (run <code>npm run build</code> in <code>web/</code>, then rebuild).</p>";
      return true;
    }
    const WebFile* nf = Find("/404.html");
    res.status = 404;
    res.contentType = "text/html; charset=utf-8";
    if (!nf || !Load(nf, res.body)) res.body = "Not found";
    return true;
  }
  if (!Load(f, res.body)) {
    res.SetError(500, "Panel file missing");
    return true;
  }
  res.status = 200;
  res.contentType = f->contentType;
  // Hashed build assets never change; pages must always be fresh.
  bool immutable = std::string(f->path).rfind("/_next/static/", 0) == 0;
  res.headers.push_back({"Cache-Control", immutable ? "public, max-age=31536000, immutable" : "no-cache"});
  if (req.method == "HEAD") res.body.clear();
  return true;
}

}  // namespace cx
