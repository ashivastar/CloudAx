#include "core/Platform.h"

#include <objbase.h>
#include <shellapi.h>

#include "core/App.h"
#include "core/Firewall.h"
#include "core/Remotes.h"
#include "net/Relay.h"
#include "core/Util.h"
#include "net/Api.h"
#include "net/Discovery.h"
#include "net/HttpServer.h"
#include "ui/MainWindow.h"

using namespace cx;

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
  // Elevated helper started by "Fix firewall" (UAC). Runs before the single-instance check.
  if (cmdLine && wcsstr(cmdLine, L"--fix-firewall")) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int rc = fw::FixMain(wcsstr(cmdLine, L"--private") != nullptr);
    CoUninitialize();
    return rc;
  }

  // One CloudAx per user session: a second launch just brings the first window forward.
  HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\Axaption.CloudAx.Windows");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    // We were started by the user, so we may hand our right to take the foreground to the
    // running copy; it then shows and activates itself.
    for (int i = 0; i < 20; ++i) {
      if (HWND other = FindWindowW(L"CloudAxMainWindow", nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(other, &pid);
        AllowSetForegroundWindow(pid);
        PostMessageW(other, WM_APP_SHOW, 0, 0);
        break;
      }
      Sleep(100);  // the first copy may still be creating its window
    }
    return 0;
  }

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);

  auto& app = App::I();
  std::wstring error;
  if (!app.Init(error)) {
    MessageBoxW(nullptr, (L"CloudAx could not start:\n\n" + error).c_str(), L"CloudAx", MB_ICONERROR);
    return 1;
  }
  app.Log(0, L"CloudAx " CLOUDAX_VERSION_W L" started on " + Widen(app.sys.osName));

  // Local agent API: loopback only. Browsers on this PC reach it; nothing on the network can.
  HttpServer server;
  int port;
  {
    std::lock_guard lk(app.mu);
    port = app.cfg.port;
  }
  std::string err;
  app.agentRunning = server.Start("127.0.0.1", port, HandleApi, err);
  if (app.agentRunning) app.Log(0, L"Agent listening on 127.0.0.1:" + std::to_wstring(port));
  else {
    app.agentError = err;
    app.Log(2, L"Agent could not start: " + Widen(err));
  }

  // LAN listener (HTTPS, pinned to this device's key) for paired phones and devices. Off by default.
  static TlsCredentials tls;
  static bool tlsReady = false;
  static HttpServer lan;
  app.setLan = [&app](bool on) -> bool {
    if (!on) {
      lan.Stop();
      app.lanRunning = false;
      app.Log(0, L"Local network access turned off");
      return true;
    }
    if (app.lanRunning) return true;
    std::string e;
    if (!tlsReady && !(tlsReady = tls.Init(Identity::KeyName(), e))) {
      app.lanError = e;
      app.Log(2, L"Local network access failed: " + Widen(e));
      return false;
    }
    int lanPort;
    std::string bindIp;
    {
      std::lock_guard lk(app.mu);
      lanPort = app.cfg.lanPort;
      bindIp = app.cfg.lanBind.empty() ? "0.0.0.0" : app.cfg.lanBind;
    }
    if (!lan.Start(bindIp.c_str(), lanPort, HandleApi, e, &tls)) {
      app.lanError = e;
      app.Log(2, L"Local network access failed: " + Widen(e));
      return false;
    }
    app.lanRunning = true;
    app.lanError.clear();
    app.Log(0, L"Paired devices on this network can connect (HTTPS port " + std::to_wstring(lanPort) + L")");
    return true;
  };
  bool lanWanted;
  {
    std::lock_guard lk(app.mu);
    lanWanted = app.cfg.lanEnabled;
  }
  if (lanWanted) app.setLan(true);

  Discovery discovery;
  discovery.Start();
  Remotes::I().Start();
  relay::ClearTemp();  // leftovers from a previous run

  bool background = cmdLine && wcsstr(cmdLine, L"--background");
  MainWindow window;
  if (!window.Create(inst, background)) {
    MessageBoxW(nullptr, L"Could not create the CloudAx window.", L"CloudAx", MB_ICONERROR);
    return 1;
  }

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  app.Log(0, L"CloudAx stopped");
  Remotes::I().Stop();
  discovery.Stop();
  lan.Stop();
  server.Stop();
  app.Shutdown();
  WSACleanup();
  CoUninitialize();
  ReleaseMutex(single);
  CloseHandle(single);
  return 0;
}
