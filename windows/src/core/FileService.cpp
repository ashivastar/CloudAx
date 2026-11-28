#include "Platform.h"
#include "FileService.h"
#include "Util.h"

#include <shellapi.h>

#include <algorithm>
#include <cwctype>

namespace cx::fs {

static const wchar_t* kPartSuffix = L".cloudax-part";

std::string Join(const std::string& parent, const std::string& name) {
  return parent == "/" || parent.empty() ? "/" + name : parent + "/" + name;
}

FsError ValidateName(const std::string& name) {
  if (name.empty() || name.size() > 240) return {400, "Invalid name length"};
  if (name == "." || name == "..") return {400, "Invalid name"};
  for (unsigned char c : name)
    if (c < 0x20 || strchr("<>:\"/\\|?*", c)) return {400, "Name contains characters Windows does not allow"};
  if (name.back() == ' ' || name.back() == '.') return {400, "Name cannot end with a space or dot"};
  std::string base = ToLower(name.substr(0, name.find('.')));
  static const char* reserved[] = {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8",
                                   "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
  for (auto r : reserved)
    if (base == r) return {400, "That name is reserved by Windows"};
  return {};
}

FsError Resolve(const SharedFolder& f, const std::string& rel, std::wstring& out) {
  if (rel.empty() || rel[0] != '/') return {400, "Path must start with /"};
  DWORD rootAttr = GetFileAttributesW(f.path.c_str());
  if (rootAttr == INVALID_FILE_ATTRIBUTES || !(rootAttr & FILE_ATTRIBUTE_DIRECTORY))
    return {404, "Shared folder is missing on this PC"};

  out = f.path;
  if (!out.empty() && out.back() == L'\\') out.pop_back();
  size_t i = 1;
  while (i <= rel.size()) {
    size_t j = rel.find('/', i);
    if (j == std::string::npos) j = rel.size();
    std::string comp = rel.substr(i, j - i);
    i = j + 1;
    if (comp.empty()) {
      if (j == rel.size()) break;
      return {400, "Invalid path"};
    }
    if (auto e = ValidateName(comp)) return e;
    out += L'\\';
    out += Widen(comp);
    DWORD a = GetFileAttributesW(out.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) return {403, "Links and junctions are not followed"};
  }
  if (out.size() >= 32000) return {400, "Path too long"};
  return {};
}

static Json Entry(const SharedFolder& f, const std::string& parent, const WIN32_FIND_DATAW& d) {
  std::string name = Narrow(d.cFileName);
  bool dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  uint64_t size = ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
  uint64_t ft = ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
  return Json::Object({{"id", f.id + ":" + Join(parent, name)},
                       {"folderId", f.id},
                       {"parentPath", parent},
                       {"name", name},
                       {"kind", dir ? "dir" : "file"},
                       {"size", dir ? (uint64_t)0 : size},
                       {"modified", FileTimeToUnixMs(ft)}});
}

FsError List(const SharedFolder& f, const std::string& rel, Json& out) {
  std::wstring dir;
  if (auto e = Resolve(f, rel, dir)) return e;
  WIN32_FIND_DATAW d;
  HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
  if (h == INVALID_HANDLE_VALUE) {
    DWORD err = GetLastError();
    if (err == ERROR_PATH_NOT_FOUND || err == ERROR_FILE_NOT_FOUND) return {404, "Folder not found"};
    if (err == ERROR_DIRECTORY) return {400, "Not a folder"};
    if (err == ERROR_ACCESS_DENIED) return {403, "Windows denied access to this folder"};
    return {500, "Cannot read folder"};
  }
  out = Json::Array();
  std::string parent = rel.size() > 1 && rel.back() == '/' ? rel.substr(0, rel.size() - 1) : rel;
  do {
    std::wstring n = d.cFileName;
    if (n == L"." || n == L"..") continue;
    if (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
    if (n.size() > wcslen(kPartSuffix) && n.ends_with(kPartSuffix)) continue;
    out.push(Entry(f, parent, d));
  } while (FindNextFileW(h, &d));
  FindClose(h);
  return {};
}

static FsError WinErr(DWORD e, const char* what) {
  switch (e) {
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS: return {409, "Something with that name already exists"};
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return {404, "Not found"};
    case ERROR_ACCESS_DENIED: return {403, "Windows denied access"};
    case ERROR_SHARING_VIOLATION: return {423, "The file is open in another program"};
    case ERROR_DISK_FULL: return {507, "Disk is full"};
    default: return {500, std::string(what) + " failed (Windows error " + std::to_string(e) + ")"};
  }
}

FsError Mkdir(const SharedFolder& f, const std::string& parent, const std::string& name) {
  if (auto e = ValidateName(name)) return e;
  std::wstring p;
  if (auto e = Resolve(f, Join(parent, name), p)) return e;
  if (!CreateDirectoryW(p.c_str(), nullptr)) return WinErr(GetLastError(), "Create folder");
  return {};
}

FsError Rename(const SharedFolder& f, const std::string& rel, const std::string& newName) {
  if (rel == "/") return {400, "The shared folder itself can't be renamed here"};
  if (auto e = ValidateName(newName)) return e;
  std::wstring from, to;
  if (auto e = Resolve(f, rel, from)) return e;
  std::string parent = rel.substr(0, rel.find_last_of('/'));
  if (parent.empty()) parent = "/";
  if (auto e = Resolve(f, Join(parent, newName), to)) return e;
  if (!MoveFileExW(from.c_str(), to.c_str(), 0)) return WinErr(GetLastError(), "Rename");
  return {};
}

FsError Move(const SharedFolder& f, const std::string& rel, const std::string& targetDir) {
  if (rel == "/") return {400, "The shared folder itself can't be moved"};
  std::string name = rel.substr(rel.find_last_of('/') + 1);
  std::string dest = Join(targetDir == "" ? "/" : targetDir, name);
  if (dest == rel) return {};
  if (dest.starts_with(rel + "/")) return {400, "A folder can't be moved into itself"};
  std::wstring from, to;
  if (auto e = Resolve(f, rel, from)) return e;
  if (auto e = Resolve(f, dest, to)) return e;
  if (!MoveFileExW(from.c_str(), to.c_str(), 0)) return WinErr(GetLastError(), "Move");
  return {};
}

FsError Delete(const SharedFolder& f, const std::string& rel) {
  if (rel == "/") return {400, "The shared folder itself can't be deleted"};
  std::wstring p;
  if (auto e = Resolve(f, rel, p)) return e;
  if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) return {404, "Not found"};
  std::wstring dbl = p + L'\0';  // SHFileOperation wants a double-null-terminated list
  SHFILEOPSTRUCTW op{};
  op.wFunc = FO_DELETE;
  op.pFrom = dbl.c_str();
  op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
  int rc = SHFileOperationW(&op);
  if (rc != 0 || op.fAnyOperationsAborted) return {500, "Delete failed (code " + std::to_string(rc) + ")"};
  return {};
}

}  // namespace cx::fs
