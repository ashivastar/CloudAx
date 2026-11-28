#pragma once
#include "HttpServer.h"

namespace cx {

/** CloudAx local agent API (protocol v1). See protocol/PROTOCOL.md §6. */
void HandleApi(HttpRequest& req, HttpResponse& res);

}  // namespace cx
