#pragma once
#include <string>
#include <vector>

namespace cx {

struct SysInfo {
  std::string hostname;
  std::string osName;     // e.g. "Windows 11 Pro 24H2"
  std::string osBuild;    // e.g. "26100.4061"
  std::vector<std::string> ips;  // operational, non-loopback IPv4 + global IPv6

  static SysInfo Query();
  static std::vector<std::string> LocalIps();
};

}  // namespace cx
