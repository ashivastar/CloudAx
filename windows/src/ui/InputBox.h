#pragma once
#include "../core/Platform.h"

#include <optional>
#include <string>

namespace cx {

/** Small modal text prompt. Returns nullopt if cancelled. */
std::optional<std::wstring> InputBox(HWND owner, const std::wstring& title, const std::wstring& prompt, const std::wstring& initial = L"");

}  // namespace cx
