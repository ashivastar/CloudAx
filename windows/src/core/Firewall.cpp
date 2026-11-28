#include "Firewall.h"

#include <netfw.h>
#include <netlistmgr.h>
#include <shellapi.h>
#include <wrl/client.h>

#include "Util.h"

using Microsoft::WRL::ComPtr;

namespace cx::fw {

static const wchar_t* kRuleTcp = L"CloudAx - phones on this network";
static const wchar_t* kRuleUdp = L"CloudAx - LAN discovery";

static bool SamePath(const wchar_t* a, const std::wstring& b) { return a && _wcsicmp(a, b.c_str()) == 0; }

static bool RuleOk(INetFwRules* rules, const wchar_t* name, const std::wstring& exe) {
  ComPtr<INetFwRule> r;
  BSTR bname = SysAllocString(name);
  HRESULT hr = rules->Item(bname, &r);
  SysFreeString(bname);
  if (FAILED(hr) || !r) return false;
  VARIANT_BOOL enabled = VARIANT_FALSE;
  long profiles = 0;
  NET_FW_ACTION action = NET_FW_ACTION_BLOCK;
  NET_FW_RULE_DIRECTION dir = NET_FW_RULE_DIR_OUT;
  BSTR app = nullptr;
  r->get_Enabled(&enabled);
  r->get_Profiles(&profiles);
  r->get_Action(&action);
  r->get_Direction(&dir);
  r->get_ApplicationName(&app);
  bool ok = enabled == VARIANT_TRUE && (profiles & NET_FW_PROFILE2_PRIVATE) && action == NET_FW_ACTION_ALLOW && dir == NET_FW_RULE_DIR_IN &&
            SamePath(app, exe);
  SysFreeString(app);
  return ok;
}

Status Check() {
  Status s;
  std::wstring exe = ExePath();

  ComPtr<INetFwPolicy2> policy;
  if (SUCCEEDED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy)))) {
    long current = 0;
    policy->get_CurrentProfileTypes(&current);
    s.firewallOn = false;
    for (long p : {NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC}) {
      if (!(current & p)) continue;
      VARIANT_BOOL on = VARIANT_FALSE;
      policy->get_FirewallEnabled((NET_FW_PROFILE_TYPE2)p, &on);
      if (on == VARIANT_TRUE) s.firewallOn = true;
    }
    ComPtr<INetFwRules> rules;
    if (SUCCEEDED(policy->get_Rules(&rules))) s.ruleOk = RuleOk(rules.Get(), kRuleTcp, exe);
  }

  ComPtr<INetworkListManager> nlm;
  if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&nlm)))) {
    ComPtr<IEnumNetworks> nets;
    if (SUCCEEDED(nlm->GetNetworks(NLM_ENUM_NETWORK_CONNECTED, &nets))) {
      ComPtr<INetwork> n;
      ULONG got = 0;
      while (nets->Next(1, &n, &got) == S_OK && got) {
        NLM_NETWORK_CATEGORY cat;
        BSTR name = nullptr;
        if (SUCCEEDED(n->GetCategory(&cat)) && cat == NLM_NETWORK_CATEGORY_PUBLIC && SUCCEEDED(n->GetName(&name))) {
          s.publicNetworks.push_back(name ? name : L"Unnamed network");
        }
        SysFreeString(name);
        n.Reset();
      }
    }
  }
  s.checked = true;
  return s;
}

bool FixElevated(HWND owner, bool makePrivate, std::wstring& error) {
  std::wstring exe = ExePath();
  std::wstring args = makePrivate ? L"--fix-firewall --private" : L"--fix-firewall";
  SHELLEXECUTEINFOW sei{sizeof sei};
  sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
  sei.hwnd = owner;
  sei.lpVerb = L"runas";
  sei.lpFile = exe.c_str();
  sei.lpParameters = args.c_str();
  sei.nShow = SW_HIDE;
  if (!ShellExecuteExW(&sei)) {
    error = GetLastError() == ERROR_CANCELLED ? L"Administrator permission was not given." : L"Could not start the firewall helper.";
    return false;
  }
  DWORD code = 1;
  if (sei.hProcess) {
    WaitForSingleObject(sei.hProcess, 30000);
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
  }
  if (code != 0) error = L"Windows did not accept the firewall change (code " + std::to_wstring(code) + L").";
  return code == 0;
}

static HRESULT AddRule(INetFwRules* rules, const wchar_t* name, const std::wstring& exe, NET_FW_IP_PROTOCOL proto, const wchar_t* port,
                       const wchar_t* desc) {
  BSTR bname = SysAllocString(name);
  rules->Remove(bname);  // replace any older copy (e.g. pointing at a previous install path)
  ComPtr<INetFwRule> r;
  HRESULT hr = CoCreateInstance(__uuidof(NetFwRule), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&r));
  if (SUCCEEDED(hr)) {
    BSTR app = SysAllocString(exe.c_str()), bport = SysAllocString(port), bdesc = SysAllocString(desc), group = SysAllocString(L"CloudAx");
    r->put_Name(bname);
    r->put_Description(bdesc);
    r->put_Grouping(group);
    r->put_ApplicationName(app);
    r->put_Protocol(proto);
    r->put_LocalPorts(bport);
    r->put_Direction(NET_FW_RULE_DIR_IN);
    r->put_Profiles(NET_FW_PROFILE2_PRIVATE);  // never on Public (cafés, hotels)
    r->put_Action(NET_FW_ACTION_ALLOW);
    r->put_Enabled(VARIANT_TRUE);
    hr = rules->Add(r.Get());
    SysFreeString(app);
    SysFreeString(bport);
    SysFreeString(bdesc);
    SysFreeString(group);
  }
  SysFreeString(bname);
  return hr;
}

int FixMain(bool makePrivate) {
  std::wstring exe = ExePath();
  int rc = 0;
  if (makePrivate) {
    ComPtr<INetworkListManager> nlm;
    if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&nlm)))) {
      ComPtr<IEnumNetworks> nets;
      if (SUCCEEDED(nlm->GetNetworks(NLM_ENUM_NETWORK_CONNECTED, &nets))) {
        ComPtr<INetwork> n;
        ULONG got = 0;
        while (nets->Next(1, &n, &got) == S_OK && got) {
          NLM_NETWORK_CATEGORY cat;
          if (SUCCEEDED(n->GetCategory(&cat)) && cat == NLM_NETWORK_CATEGORY_PUBLIC && FAILED(n->SetCategory(NLM_NETWORK_CATEGORY_PRIVATE)))
            rc = 3;
          n.Reset();
        }
      }
    }
  }
  ComPtr<INetFwPolicy2> policy;
  ComPtr<INetFwRules> rules;
  if (FAILED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy))) || FAILED(policy->get_Rules(&rules)))
    return 2;
  if (FAILED(AddRule(rules.Get(), kRuleTcp, exe, NET_FW_IP_PROTOCOL_TCP, L"47102", L"Lets paired phones and devices reach CloudAx on private networks.")))
    rc = 4;
  if (FAILED(AddRule(rules.Get(), kRuleUdp, exe, NET_FW_IP_PROTOCOL_UDP, L"47101", L"Lets CloudAx find devices on private networks.")))
    rc = 5;
  return rc;
}

}  // namespace cx::fw
