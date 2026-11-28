#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "Config.h"
#include "Json.h"

namespace cx {

struct FsError {
  int status = 0;  // HTTP status; 0 = ok
  std::string message;
  explicit operator bool() const { return status != 0; }
};

/**
 * File operations confined to one shared folder.
 * Paths from clients are "/a/b" style, UTF-8, relative to the folder root.
 * Every path is validated component by component; "..", drive letters, ADS
 * (":"), reserved device names and reparse points (symlinks/junctions) are refused.
 */
namespace fs {

FsError Resolve(const SharedFolder& f, const std::string& relPath, std::wstring& out);
FsError List(const SharedFolder& f, const std::string& relPath, Json& out);
FsError Mkdir(const SharedFolder& f, const std::string& parent, const std::string& name);
FsError Rename(const SharedFolder& f, const std::string& relPath, const std::string& newName);
FsError Move(const SharedFolder& f, const std::string& relPath, const std::string& targetDir);
FsError Delete(const SharedFolder& f, const std::string& relPath);  // to Recycle Bin
FsError ValidateName(const std::string& name);
std::string Join(const std::string& parent, const std::string& name);

}  // namespace fs
}  // namespace cx
