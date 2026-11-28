// CloudAx Setup — per-user installer and uninstaller (no administrator rights needed).
//
//   CloudAx-Setup.exe               install or update, then start CloudAx
//   CloudAx-Setup.exe /quiet        same, without dialogs
//   "Uninstall CloudAx.exe" /uninstall [/quiet]
//
// Installs to %LOCALAPPDATA%\Programs\CloudAx, adds a Start menu shortcut (and optionally a
// desktop one) and registers in Settings > Apps under HKCU, like other per-user Windows apps.

#include "../src/core/Platform.h"

#include <commctrl.h>
#include <ncrypt.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <string>

#include "setup_resource.h"

namespace {

const wchar_t* kTitle = L"CloudAx Setup";
const wchar_t* kUninstKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CloudAx";
const wchar_t* kAppExe = L"CloudAx.exe";
const wchar_t* kUninstExe = L"Uninstall CloudAx.exe";
constexpr UINT WM_APP_QUIT = WM_APP + 3;

bool g_quiet = false;

std::wstring Known(REFKNOWNFOLDERID id) {
  PWSTR p = nullptr;
  std::wstring s;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) s = p;
  CoTaskMemFree(p);
  return s;
}

std::wstring InstallDir() { return Known(FOLDERID_LocalAppData) + L"\\Programs\\CloudAx"; }
std::wstring StartMenuLink() { return Known(FOLDERID_Programs) + L"\\CloudAx.lnk"; }
std::wstring DesktopLink() { return Known(FOLDERID_Desktop) + L"\\CloudAx.lnk"; }

std::wstring SelfPath() {
  wchar_t b[MAX_PATH * 2];
  DWORD n = GetModuleFileNameW(nullptr, b, (DWORD)std::size(b));
  return std::wstring(b, n);
}

bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

void Message(const wchar_t* main, const std::wstring& content, PCWSTR icon = TD_INFORMATION_ICON) {
  if (g_quiet) return;
  TaskDialog(nullptr, nullptr, kTitle, main, content.c_str(), TDCBF_OK_BUTTON, icon, nullptr);
}

/** Asks a running CloudAx (any copy) to quit, and waits for it. */
void CloseRunningApp() {
  for (int round = 0; round < 3; ++round) {
    HWND w = FindWindowW(L"CloudAxMainWindow", nullptr);
    if (!w) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    PostMessageW(w, WM_APP_QUIT, 0, 0);
    if (p) {
      if (WaitForSingleObject(p, 6000) != WAIT_OBJECT_0) {
        TerminateProcess(p, 0);  // older build without WM_APP_QUIT, or hung
        WaitForSingleObject(p, 3000);
      }
      CloseHandle(p);
    } else {
      Sleep(1500);
    }
  }
}

bool ExtractApp(const std::wstring& dest, std::wstring& err) {
  HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_APP_EXE), RT_RCDATA);
  HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
  const void* data = g ? LockResource(g) : nullptr;
  DWORD size = r ? SizeofResource(nullptr, r) : 0;
  if (!data || !size) {
    err = L"The setup file is damaged (missing CloudAx.exe).";
    return false;
  }
  std::wstring tmp = dest + L".new";
  HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    err = L"Cannot write to " + tmp;
    return false;
  }
  DWORD w = 0;
  BOOL ok = WriteFile(h, data, size, &w, nullptr) && w == size;
  CloseHandle(h);
  if (!ok) {
    DeleteFileW(tmp.c_str());
    err = L"Not enough disk space to install CloudAx.";
    return false;
  }
  for (int i = 0; i < 10; ++i) {
    if (MoveFileExW(tmp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    Sleep(300);  // the old exe may still be closing
  }
  DeleteFileW(tmp.c_str());
  err = L"CloudAx.exe is in use. Quit CloudAx from its tray icon and run Setup again.";
  return false;
}

bool MakeShortcut(const std::wstring& target, const std::wstring& link, const std::wstring& dir) {
  IShellLinkW* sl = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return false;
  sl->SetPath(target.c_str());
  sl->SetWorkingDirectory(dir.c_str());
  sl->SetDescription(L"CloudAx - your private device network");
  sl->SetIconLocation(target.c_str(), 0);
  IPersistFile* pf = nullptr;
  bool ok = SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf))) && SUCCEEDED(pf->Save(link.c_str(), TRUE));
  if (pf) pf->Release();
  sl->Release();
  return ok;
}

void SetStr(HKEY k, const wchar_t* name, const std::wstring& v) {
  RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}
void SetDword(HKEY k, const wchar_t* name, DWORD v) { RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v); }

void RegisterUninstall(const std::wstring& dir, DWORD sizeKb) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
  std::wstring uninst = L"\"" + dir + L"\\" + kUninstExe + L"\" /uninstall";
  SYSTEMTIME st;
  GetLocalTime(&st);
  wchar_t date[16];
  swprintf_s(date, L"%04d%02d%02d", st.wYear, st.wMonth, st.wDay);
  SetStr(k, L"DisplayName", L"CloudAx");
  SetStr(k, L"DisplayVersion", CLOUDAX_VERSION_W);
  SetStr(k, L"Publisher", L"Axaption");
  SetStr(k, L"DisplayIcon", dir + L"\\" + kAppExe + L",0");
  SetStr(k, L"InstallLocation", dir);
  SetStr(k, L"UninstallString", uninst);
  SetStr(k, L"QuietUninstallString", uninst + L" /quiet");
  SetStr(k, L"URLInfoAbout", L"https://axaption.com");
  SetStr(k, L"InstallDate", date);
  SetDword(k, L"EstimatedSize", sizeKb);
  SetDword(k, L"NoModify", 1);
  SetDword(k, L"NoRepair", 1);
  RegCloseKey(k);
}

bool IsInstalled() {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
  RegCloseKey(k);
  return true;
}

std::wstring InstalledVersion() {
  wchar_t buf[64];
  DWORD sz = sizeof buf;
  if (RegGetValueW(HKEY_CURRENT_USER, kUninstKey, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return {};
  return buf;
}

/** Starts the installed app in front. We are the foreground process, so we can let it take focus. */
void LaunchApp(const std::wstring& exe, const std::wstring& dir) {
  AllowSetForegroundWindow(ASFW_ANY);
  ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
}

/** Same version already installed: offer to just open it instead of closing and replacing it. */
enum class SameVersion { Open, Reinstall, Cancel };
SameVersion AskSameVersion() {
  TASKDIALOG_BUTTON buttons[] = {{100, L"Open CloudAx"}, {101, L"Reinstall"}};
  TASKDIALOGCONFIG c{sizeof c};
  c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
  c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
  c.pszWindowTitle = kTitle;
  c.hInstance = GetModuleHandleW(nullptr);
  c.pszMainIcon = MAKEINTRESOURCEW(IDI_SETUP);
  c.pszMainInstruction = L"CloudAx " CLOUDAX_VERSION_W L" is already installed";
  c.pszContent = L"This is the CloudAx installer. To use CloudAx, open it from the Start menu or the desktop shortcut.\n\n"
                 L"Reinstall closes CloudAx and installs it again; your settings and pairings are kept.";
  c.pButtons = buttons;
  c.cButtons = 2;
  c.nDefaultButton = 100;
  int button = 0;
  if (FAILED(TaskDialogIndirect(&c, &button, nullptr, nullptr))) return SameVersion::Cancel;
  return button == 100 ? SameVersion::Open : button == 101 ? SameVersion::Reinstall : SameVersion::Cancel;
}

// ------------------------------------------------------------------ install

int Install() {
  bool update = IsInstalled();
  BOOL desktop = !update || Exists(DesktopLink());
  bool confirmed = false;
  if (!g_quiet && update && InstalledVersion() == CLOUDAX_VERSION_W && Exists(InstallDir() + L"\\" + kAppExe)) {
    switch (AskSameVersion()) {
      case SameVersion::Open: LaunchApp(InstallDir() + L"\\" + kAppExe, InstallDir()); return 0;
      case SameVersion::Cancel: return 1;
      case SameVersion::Reinstall: confirmed = true; break;
    }
  }
  if (!g_quiet && !confirmed) {
    std::wstring content = std::wstring(update ? L"CloudAx is already installed. Setup will replace it with version " CLOUDAX_VERSION_W
                                                L". Your shared folders, pairings and settings are kept."
                                              : L"CloudAx will be installed for your Windows account. No administrator rights are needed.") +
                           L"\n\nLocation: " + InstallDir();
    TASKDIALOG_BUTTON buttons[] = {{IDOK, update ? L"Update" : L"Install"}};
    TASKDIALOGCONFIG c{sizeof c};
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | (desktop ? TDF_VERIFICATION_FLAG_CHECKED : 0);
    c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    c.pszWindowTitle = kTitle;
    c.hInstance = GetModuleHandleW(nullptr);
    c.pszMainIcon = MAKEINTRESOURCEW(IDI_SETUP);
    c.pszMainInstruction = update ? L"Update CloudAx" : L"Install CloudAx " CLOUDAX_VERSION_W;
    c.pszContent = content.c_str();
    c.pszVerificationText = L"Create a desktop shortcut";
    c.pButtons = buttons;
    c.cButtons = 1;
    c.nDefaultButton = IDOK;
    c.pszFooter = L"By Axaption. CloudAx only shares the folders you choose.";
    c.pszFooterIcon = TD_SHIELD_ICON;
    int button = 0;
    if (FAILED(TaskDialogIndirect(&c, &button, nullptr, &desktop)) || button != IDOK) return 1;
  }

  CloseRunningApp();
  std::wstring dir = InstallDir();
  SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
  std::wstring exe = dir + L"\\" + kAppExe, err;
  if (!ExtractApp(exe, err)) {
    Message(L"CloudAx could not be installed", err, TD_ERROR_ICON);
    return 2;
  }
  // The setup program doubles as the uninstaller.
  std::wstring uninst = dir + L"\\" + kUninstExe;
  if (SelfPath() != uninst) CopyFileW(SelfPath().c_str(), uninst.c_str(), FALSE);

  MakeShortcut(exe, StartMenuLink(), dir);
  if (desktop) MakeShortcut(exe, DesktopLink(), dir);
  else DeleteFileW(DesktopLink().c_str());

  WIN32_FILE_ATTRIBUTE_DATA a{};
  GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &a);
  RegisterUninstall(dir, (a.nFileSizeLow / 1024) * 2 + 64);
  SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, Known(FOLDERID_Programs).c_str(), nullptr);

  // If "Start with Windows" was on, point it at the installed copy.
  HKEY run;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &run) ==
      ERROR_SUCCESS) {
    if (RegQueryValueExW(run, L"CloudAx", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
      SetStr(run, L"CloudAx", L"\"" + exe + L"\" --background");
    RegCloseKey(run);
  }

  LaunchApp(exe, dir);
  return 0;
}

// ------------------------------------------------------------------ uninstall

bool DeleteWithRetry(const std::wstring& p) {
  for (int i = 0; i < 20; ++i) {
    if (DeleteFileW(p.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND) return true;
    Sleep(250);
  }
  return false;
}

void DeleteTree(const std::wstring& dir) {
  std::wstring from = dir + L'\0';
  SHFILEOPSTRUCTW op{};
  op.wFunc = FO_DELETE;
  op.pFrom = from.c_str();
  op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
  SHFileOperationW(&op);
}

/** Stage 2: runs from a temp copy so the installed files can be removed. */
int UninstallRun(bool purge) {
  Sleep(400);
  CloseRunningApp();
  std::wstring dir = InstallDir();
  DeleteWithRetry(dir + L"\\" + kAppExe);
  DeleteWithRetry(dir + L"\\" + kUninstExe);
  RemoveDirectoryW(dir.c_str());
  DeleteFileW(StartMenuLink().c_str());
  DeleteFileW(DesktopLink().c_str());
  RegDeleteTreeW(HKEY_CURRENT_USER, kUninstKey);
  HKEY run;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &run) == ERROR_SUCCESS) {
    RegDeleteValueW(run, L"CloudAx");
    RegCloseKey(run);
  }
  if (purge) {
    DeleteTree(Known(FOLDERID_LocalAppData) + L"\\CloudAx");
    NCRYPT_PROV_HANDLE prov = 0;
    NCRYPT_KEY_HANDLE key = 0;
    if (NCryptOpenStorageProvider(&prov, MS_KEY_STORAGE_PROVIDER, 0) == ERROR_SUCCESS) {
      if (NCryptOpenKey(prov, &key, L"CloudAx-Device-Identity-v1", 0, 0) == ERROR_SUCCESS) NCryptDeleteKey(key, 0);
      NCryptFreeObject(prov);
    }
  }
  SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, Known(FOLDERID_Programs).c_str(), nullptr);
  Message(L"CloudAx was removed", purge ? L"The app, its settings, pairings and this PC's CloudAx key were deleted."
                                        : L"The app was removed. Your settings and pairings were kept in case you install CloudAx again.");

  // Remove this temporary copy once we've exited.
  std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 > nul & del /f /q \"" + SelfPath() + L"\"";
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  return 0;
}

int Uninstall() {
  BOOL purge = FALSE;
  if (!g_quiet) {
    TASKDIALOG_BUTTON buttons[] = {{IDOK, L"Uninstall"}};
    TASKDIALOGCONFIG c{sizeof c};
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    c.pszWindowTitle = L"Uninstall CloudAx";
    c.hInstance = GetModuleHandleW(nullptr);
    c.pszMainIcon = MAKEINTRESOURCEW(IDI_SETUP);
    c.pszMainInstruction = L"Uninstall CloudAx?";
    c.pszContent = L"CloudAx will be closed and removed. Paired browsers and devices will no longer reach this PC.\n\n"
                   L"Files in your shared folders are not touched.";
    c.pszVerificationText = L"Also delete settings, pairings and this PC's CloudAx key";
    c.pButtons = buttons;
    c.cButtons = 1;
    c.nDefaultButton = IDCANCEL;
    int button = 0;
    if (FAILED(TaskDialogIndirect(&c, &button, nullptr, &purge)) || button != IDOK) return 1;
  }
  // Continue from a temp copy: a running exe can't delete itself.
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  std::wstring copy = std::wstring(tmp) + L"CloudAx-uninstall-" + std::to_wstring(GetCurrentProcessId()) + L".exe";
  if (!CopyFileW(SelfPath().c_str(), copy.c_str(), FALSE)) return UninstallRun(purge);
  std::wstring cmd = L"\"" + copy + L"\" /uninstall-run" + (purge ? L" /purge" : L"") + (g_quiet ? L" /quiet" : L"");
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return UninstallRun(purge);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return 0;
}

bool HasArg(const wchar_t* cmdLine, const wchar_t* arg) { return cmdLine && wcsstr(cmdLine, arg) != nullptr; }

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmdLine, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);
  g_quiet = HasArg(cmdLine, L"/quiet") || HasArg(cmdLine, L"/S");
  int rc;
  if (HasArg(cmdLine, L"/uninstall-run")) rc = UninstallRun(HasArg(cmdLine, L"/purge"));
  else if (HasArg(cmdLine, L"/uninstall")) rc = Uninstall();
  else rc = Install();
  CoUninitialize();
  return rc;
}
