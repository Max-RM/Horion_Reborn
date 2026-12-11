#pragma once

#include <Windows.h>

#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <string_view>

namespace Horion::Win32::Clipboard {

struct DesktopAccess {
	explicit DesktopAccess(HWND owner) : open(OpenClipboard(owner) != FALSE) {}
	~DesktopAccess() { if (open) CloseClipboard(); }
	const bool open;
};

inline bool copyDesktopText(std::wstring_view text) {
	const HWND owner = GetForegroundWindow();
	DWORD process = 0;
	if (!owner || !GetWindowThreadProcessId(owner, &process) || process != GetCurrentProcessId() ||
	    text.size() >= std::numeric_limits<std::size_t>::max() / sizeof(wchar_t)) return false;
	const DesktopAccess access(owner);
	if (!access.open) return false;
	const auto buffer = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
	if (!buffer) return false;
	if (auto* data = static_cast<wchar_t*>(GlobalLock(buffer))) {
		if (!text.empty()) std::memcpy(data, text.data(), text.size() * sizeof(wchar_t));
		data[text.size()] = L'\0';
		GlobalUnlock(buffer);
		if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, buffer)) return true;
	}
	GlobalFree(buffer);
	return false;
}

inline std::wstring readDesktopText(std::size_t maxChars) {
	const DesktopAccess access(nullptr);
	if (!access.open) return {};
	const auto buffer = GetClipboardData(CF_UNICODETEXT);
	if (!buffer) return {};
	const auto* data = static_cast<const wchar_t*>(GlobalLock(buffer));
	if (!data) return {};
	struct Unlock { HANDLE handle; ~Unlock() { GlobalUnlock(handle); } } unlock{buffer};
	const auto count = GlobalSize(buffer) / sizeof(wchar_t);
	const auto* end = std::wmemchr(data, L'\0', count > maxChars ? maxChars + 1 : count);
	return end ? std::wstring(data, end) : std::wstring{};
}

}  // namespace Horion::Win32::Clipboard
