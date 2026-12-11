#pragma once

#include <string>

namespace Horion::Win32::Diagnostics {

void initialize() noexcept;
void shutdown() noexcept;
const std::wstring& localDataFolder() noexcept;
std::string logPath();
void write(const char* format, ...) noexcept;

}  // namespace Horion::Win32::Diagnostics
