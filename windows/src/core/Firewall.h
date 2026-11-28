#pragma once
#include "Platform.h"

#include <string>
#include <vector>

namespace cx::fw {

struct Status {
  bool checked = false;
  bool firewallOn = true;      // Windows Firewall enabled for the active profile(s)
  bool ruleOk = false;         // our inbound allow rule exists for this exe on Private networks
  std::vector<std::wstring> publicNetworks;  // connected networks Windows treats as Public
  /** Phones are blocked if the firewall is on and either the rule is missing or the network is Public. */
  bool blocked() const { return checked && firewallOn && (!ruleOk || !publicNetworks.empty()); }
};

/** Reads firewall + network state. No admin rights needed. */
Status Check();

/**
 * Starts an elevated copy of CloudAx (UAC prompt) that adds the inbound rules
 * and, if makePrivate, marks the currently connected Public networks as Private.
 * Returns false if the user declined UAC or it failed.
 */
bool FixElevated(HWND owner, bool makePrivate, std::wstring& error);

/** Entry point of the elevated helper: CloudAx.exe --fix-firewall [--private]. */
int FixMain(bool makePrivate);

}  // namespace cx::fw
