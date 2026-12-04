#pragma once

#include <cstddef>
#include <future>
#include <string>

namespace BuildHelper::Win32::Clipboard {

struct Result {
	bool ok = false;
	std::string text;
};

// Clipboard access is dispatched to the UWP foreground view. Never wait on
// these futures from the game or UI thread; consume only completed results.
std::future<Result> copy(std::string text);
std::future<Result> paste(std::size_t maxBytes);
void stop();
bool idle() noexcept;

}  // namespace BuildHelper::Win32::Clipboard
