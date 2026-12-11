#include "Clipboard.h"
#include "Diagnostics.h"

#include <Windows.h>
#include <roapi.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>
#include <utility>

namespace BuildHelper::Win32::Clipboard {
namespace {

using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::UI::Core;
using Promise = std::shared_ptr<std::promise<Result>>;
std::mutex dispatchMutex;
bool stopped = false;

struct Apartment {
	HRESULT status = RoInitialize(RO_INIT_MULTITHREADED);
	~Apartment() { if (SUCCEEDED(status)) RoUninitialize(); }
};

void logError(const char* stage, winrt::hresult error) {
	Diagnostics::write("Clipboard: %s failed (0x%08lX).", stage, static_cast<unsigned long>(error.value));
}

template <typename Action>
bool onUiThread(const Action& action) {
	const Apartment apartment;
	try {
		if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE)
			winrt::throw_hresult(apartment.status);
		const auto dispatcher = Core::CoreApplication::MainView().Dispatcher();
		if (dispatcher.HasThreadAccess())
			action();
		else
			dispatcher.RunAsync(CoreDispatcherPriority::Normal, action);
		return true;
	} catch (...) {
		logError("UWP dispatcher", winrt::to_hresult());
		return false;
	}
}

struct DesktopAccess {
	explicit DesktopAccess(HWND owner) : open(OpenClipboard(owner) != FALSE) {}
	~DesktopAccess() { if (open) CloseClipboard(); }
	const bool open;
};

bool copyDesktop(const winrt::hstring& text) {
	const auto owner = GetForegroundWindow();
	DWORD process = 0;
	if (!owner || !GetWindowThreadProcessId(owner, &process) || process != GetCurrentProcessId())
		return false;
	const DesktopAccess access(owner);
	if (!access.open)
		return false;
	const auto size = (static_cast<std::size_t>(text.size()) + 1) * sizeof(wchar_t);
	const auto buffer = GlobalAlloc(GMEM_MOVEABLE, size);
	if (!buffer)
		return false;
	if (auto* data = GlobalLock(buffer)) {
		std::memcpy(data, text.c_str(), size);
		GlobalUnlock(buffer);
		if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, buffer))
			return true;  // Windows owns the handle now.
	}
	GlobalFree(buffer);
	return false;
}

Result narrowText(std::wstring_view text, std::size_t maxBytes) {
	if (text.empty() || text.size() > maxBytes)
		return {};
	auto utf8 = winrt::to_string(text);
	if (utf8.size() > maxBytes)
		return {};
	return {true, std::move(utf8)};
}

Result pasteDesktop(std::size_t maxBytes) {
	const DesktopAccess access(nullptr);
	if (!access.open)
		return {};
	const auto buffer = GetClipboardData(CF_UNICODETEXT);
	if (!buffer)
		return {};
	const auto* data = static_cast<const wchar_t*>(GlobalLock(buffer));
	if (!data)
		return {};
	struct Unlock { HANDLE handle; ~Unlock() { GlobalUnlock(handle); } } unlock{buffer};
	const std::size_t count = GlobalSize(buffer) / sizeof(wchar_t);
	const auto* end = std::wmemchr(data, L'\0', std::min(count, maxBytes + 1));
	return end ? narrowText({data, static_cast<std::size_t>(end - data)}, maxBytes) : Result{};
}

Result tryPasteDesktop(std::size_t maxBytes) {
	try { return pasteDesktop(maxBytes); }
	catch (...) { return {}; }
}

void readWinRt(const Promise& reply, std::size_t maxBytes) {
	try {
		const auto data = DataTransfer::Clipboard::GetContent();
		if (data && data.Contains(DataTransfer::StandardDataFormats::Text())) {
			data.GetTextAsync().Completed([reply, maxBytes](const auto& operation, auto status) {
				try {
					if (status == winrt::Windows::Foundation::AsyncStatus::Completed) {
						reply->set_value(narrowText(operation.GetResults(), maxBytes));
						return;
					}
					logError("reading text", operation.ErrorCode());
				} catch (...) {
					logError("reading text", winrt::to_hresult());
				}
				reply->set_value(tryPasteDesktop(maxBytes));
			});
			return;
		}
	} catch (...) {
		logError("reading clipboard", winrt::to_hresult());
	}
	reply->set_value(tryPasteDesktop(maxBytes));
}

}  // namespace

std::future<Result> copy(std::string text) {
	auto reply = std::make_shared<std::promise<Result>>();
	auto future = reply->get_future();
	const std::lock_guard<std::mutex> lock(dispatchMutex);
	if (stopped) {
		reply->set_value({});
		return future;
	}
	const auto wide = winrt::to_hstring(text);
	if (!onUiThread([reply, wide] {
		try {
			DataTransfer::DataPackage package;
			package.SetText(wide);
			DataTransfer::Clipboard::SetContent(package);
			// SetContent succeeded even if the OS declines to persist the copy
			// after the game exits.
			try { DataTransfer::Clipboard::Flush(); }
			catch (...) { logError("persisting text", winrt::to_hresult()); }
			reply->set_value({true, {}});
		} catch (...) {
			logError("setting text", winrt::to_hresult());
			reply->set_value({copyDesktop(wide), {}});
		}
	}))
		reply->set_value({copyDesktop(wide), {}});
	return future;
}

std::future<Result> paste(std::size_t maxBytes) {
	auto reply = std::make_shared<std::promise<Result>>();
	auto future = reply->get_future();
	const std::lock_guard<std::mutex> lock(dispatchMutex);
	if (stopped) {
		reply->set_value({});
		return future;
	}
	if (!onUiThread([reply, maxBytes] { readWinRt(reply, maxBytes); }))
		reply->set_value(tryPasteDesktop(maxBytes));
	return future;
}

void stop() {
	const std::lock_guard<std::mutex> lock(dispatchMutex);
	stopped = true;
}

bool idle() noexcept {
	// C++/WinRT counts live dispatcher and GetTextAsync delegates. Once new
	// submissions are closed, a completion can only be created by a counted
	// dispatcher delegate and cannot make the count nonzero again after zero.
	return !winrt::get_module_lock();
}

}  // namespace BuildHelper::Win32::Clipboard
