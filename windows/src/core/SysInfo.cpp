#include "Platform.h"
#include "SysInfo.h"
#include "Util.h"

#include <iphlpapi.h>

#include <algorithm>

namespace cx {

static std::wstring RegString(const wchar_t* name) {
  wchar_t buf[256];
  DWORD sz = sizeof buf;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, RRF_RT_REG_SZ, nullptr, buf, &sz) ==
      ERROR_SUCCESS)
    return buf;
  return {};
}

static DWORD RegDword(const wchar_t* name) {
  DWORD v = 0, sz = sizeof v;
  RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, RRF_RT_REG_DWORD, nullptr, &v, &sz);
  return v;
}

std::vector<std::string> SysInfo::LocalIps() {
  std::vector<std::string> out;
  ULONG size = 16 * 1024;
  std::string buf;
  ULONG rc;
  do {
    buf.resize(size);
    rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                              (PIP_ADAPTER_ADDRESSES)buf.data(), &size);
  } while (rc == ERROR_BUFFER_OVERFLOW);
  if (rc != NO_ERROR) return out;
  for (auto a = (PIP_ADAPTER_ADDRESSES)buf.data(); a; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    for (auto u = a->FirstUnicastAddress; u; u = u->Next) {
      auto sa = u->Address.lpSockaddr;
      char ip[INET6_ADDRSTRLEN] = {};
      if (sa->sa_family == AF_INET) {
        inet_ntop(AF_INET, &((sockaddr_in*)sa)->sin_addr, ip, sizeof ip);
        if (strncmp(ip, "169.254.", 8) == 0) continue;  // link-local
      } else if (sa->sa_family == AF_INET6) {
        auto& a6 = ((sockaddr_in6*)sa)->sin6_addr;
        if (IN6_IS_ADDR_LINKLOCAL(&a6) || IN6_IS_ADDR_LOOPBACK(&a6)) continue;
        if (u->SuffixOrigin == IpSuffixOriginRandom) continue;  // skip temporary privacy addresses
        inet_ntop(AF_INET6, &a6, ip, sizeof ip);
      } else {
        continue;
      }
      out.push_back(ip);
    }
  }
  // IPv4 first (shorter, what people recognise), then IPv6.
  std::stable_partition(out.begin(), out.end(), [](const std::string& s) { return s.find(':') == std::string::npos; });
  return out;
}

SysInfo SysInfo::Query() {
  SysInfo s;
  wchar_t host[256];
  DWORD n = (DWORD)std::size(host);
  if (GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &n)) s.hostname = Narrow(host);

  std::wstring product = RegString(L"ProductName");
  std::wstring display = RegString(L"DisplayVersion");
  std::wstring build = RegString(L"CurrentBuildNumber");
  DWORD ubr = RegDword(L"UBR");
  // ProductName still says "Windows 10" on Windows 11; the build number tells them apart.
  if (_wtoi(build.c_str()) >= 22000) {
    auto p = product.find(L"Windows 10");
    if (p != std::wstring::npos) product.replace(p, 10, L"Windows 11");
  }
  s.osName = Narrow(product + (display.empty() ? L"" : L" " + display));
  s.osBuild = Narrow(build) + "." + std::to_string(ubr);
  s.ips = LocalIps();
  return s;
}

}  // namespace cx
