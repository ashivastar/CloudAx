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
  /** IPv4 addresses other devices can use: adapters with a default gateway first (skips VPN/VM-only adapters when possible). */
  static std::vector<std::string> LanIps();
  /** Name of the connected network (usually the Wi-Fi name), "" if unknown. Cached for 15 s. */
  static std::string NetworkName();
};

}  // namespace cx
