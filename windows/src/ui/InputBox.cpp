#include "InputBox.h"

#include <vector>

namespace cx {

namespace {

constexpr WORD kEdit = 100;

struct State {
  std::wstring initial, result;
};

// Builds an in-memory dialog template (DLGTEMPLATE + DLGITEMTEMPLATEs).
struct Tpl {
  std::vector<WORD> w;
  void dword(DWORD v) {
    w.push_back(LOWORD(v));
    w.push_back(HIWORD(v));
  }
  void str(const wchar_t* s) {
    for (; *s; ++s) w.push_back((WORD)*s);
    w.push_back(0);
  }
  void align() {
    if (w.size() % 2) w.push_back(0);
  }
  void item(DWORD style, short x, short y, short cx, short cy, WORD id, WORD atom, const wchar_t* text) {
    align();
    dword(style | WS_CHILD | WS_VISIBLE);
    dword(0);
    w.push_back((WORD)x);
    w.push_back((WORD)y);
    w.push_back((WORD)cx);
    w.push_back((WORD)cy);
    w.push_back(id);
    w.push_back(0xFFFF);
    w.push_back(atom);
    str(text);
    w.push_back(0);  // no creation data
  }
};

INT_PTR CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_INITDIALOG: {
      auto s = reinterpret_cast<State*>(lp);
      SetWindowLongPtrW(h, DWLP_USER, lp);
      SetDlgItemTextW(h, kEdit, s->initial.c_str());
      SendDlgItemMessageW(h, kEdit, EM_SETSEL, 0, -1);
      SetFocus(GetDlgItem(h, kEdit));
      return FALSE;
    }
    case WM_COMMAND:
      if (LOWORD(wp) == IDOK) {
        auto s = reinterpret_cast<State*>(GetWindowLongPtrW(h, DWLP_USER));
        wchar_t buf[512];
        GetDlgItemTextW(h, kEdit, buf, 512);
        s->result = buf;
        EndDialog(h, 1);
        return TRUE;
      }
      if (LOWORD(wp) == IDCANCEL) {
        EndDialog(h, 0);
        return TRUE;
      }
      break;
  }
  return FALSE;
}

}  // namespace

std::optional<std::wstring> InputBox(HWND owner, const std::wstring& title, const std::wstring& prompt, const std::wstring& initial) {
  Tpl t;
  t.dword(DS_MODALFRAME | DS_CENTER | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU);
  t.dword(0);
  t.w.push_back(4);  // items
  t.w.push_back(0);
  t.w.push_back(0);
  t.w.push_back(270);
  t.w.push_back(112);
  t.w.push_back(0);  // menu
  t.w.push_back(0);  // class
  t.str(title.c_str());
  t.w.push_back(9);
  t.str(L"Segoe UI");
  t.item(SS_LEFT, 10, 8, 250, 52, 0xFFFF, 0x0082, prompt.c_str());
  t.item(ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 10, 64, 250, 14, kEdit, 0x0081, L"");
  t.item(BS_DEFPUSHBUTTON | WS_TABSTOP, 146, 88, 56, 15, IDOK, 0x0080, L"OK");
  t.item(BS_PUSHBUTTON | WS_TABSTOP, 206, 88, 54, 15, IDCANCEL, 0x0080, L"Cancel");
  State s{initial, {}};
  INT_PTR r = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), reinterpret_cast<LPCDLGTEMPLATEW>(t.w.data()), owner, Proc, (LPARAM)&s);
  if (r != 1) return std::nullopt;
  return s.result;
}

}  // namespace cx
