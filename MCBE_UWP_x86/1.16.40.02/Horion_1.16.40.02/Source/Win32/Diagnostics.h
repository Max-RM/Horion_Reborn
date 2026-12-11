#pragma once

#include <string>

namespace BuildHelper::Win32::Diagnostics {

void initialize() noexcept;
void shutdown() noexcept;
std::string logPath();
void write(const char* format, ...) noexcept;

}  // namespace BuildHelper::Win32::Diagnostics
