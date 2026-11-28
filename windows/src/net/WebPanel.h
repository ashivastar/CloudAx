#pragma once
#include <cstddef>

#include "HttpServer.h"

namespace cx {

/** One file of the embedded web panel (generated table, see tools/embed_web.py). */
struct WebFile {
  const char* path;
  int resourceId;
  const char* contentType;
};
extern const WebFile kWebFiles[];
extern const size_t kWebFileCount;

/**
 * Serves the web panel (static export of web/) for GET requests outside /api/.
 * Returns false if the request isn't for the panel.
 */
bool ServeWebPanel(const HttpRequest& req, HttpResponse& res);

}  // namespace cx
