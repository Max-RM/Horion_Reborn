#pragma once

#include "../../Memory/MinHook.h"

namespace BuildHelper::Win32::HookLifetime {

// Initialization worker only. Remember the executable pages that MinHook will
// release, including trampolines entered by the naked mid-function bridges.
MH_STATUS create(void* target, void* detour, void** original) noexcept;
// Call only once all hooks are disabled and external dispatch is idle.
bool quiescent(HMODULE self) noexcept;

}  // namespace BuildHelper::Win32::HookLifetime
