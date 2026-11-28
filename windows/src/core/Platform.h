#pragma once
// Include this before any other Windows header: winsock2 must come before windows.h.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#define CLOUDAX_VERSION "0.1.0"
#define CLOUDAX_VERSION_W L"0.1.0"
