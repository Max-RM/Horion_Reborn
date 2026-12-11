#include "Clipboard.h"
#include "DesktopClipboard.h"
#include "Diagnostics.h"
#include "SchematicImport.h"
#include "../Schematic/schematic.hpp"

#include <Windows.h>
#include <roapi.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <memory>
#include <mutex>
#include <utility>

namespace Horion::Win32::Clipboard {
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

Result narrowText(std::wstring_view text, std::size_t maxBytes) {
	if (text.empty() || text.size() > maxBytes)
		return {};
	auto utf8 = winrt::to_string(text);
	if (utf8.size() > maxBytes)
		return {};
	return {true, std::move(utf8)};
}

Result tryPasteDesktop(std::size_t maxBytes) {
	try { return narrowText(readDesktopText(maxBytes), maxBytes); }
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
			reply->set_value({copyDesktopText({wide.c_str(), wide.size()}), {}});
		}
	}))
		reply->set_value({copyDesktopText({wide.c_str(), wide.size()}), {}});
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

}  // namespace Horion::Win32::Clipboard

namespace Horion::Win32::SchematicImport {

namespace {

void stageFile(const winrt::Windows::Storage::StorageFile& file, const std::shared_ptr<std::promise<File>>& reply) {
	using namespace winrt::Windows::Storage;
	using winrt::Windows::Foundation::AsyncStatus;
	file.GetBasicPropertiesAsync().Completed([file, reply](const auto& properties, AsyncStatus status) {
		try {
			if (status == AsyncStatus::Completed) {
				if (properties.GetResults().Size() > maxSchematicFileSize) {
					reply->set_value({{}, false, "Schematic file is larger than 64 MiB."});
					return;
				}
				const auto folder = ApplicationData::Current().TemporaryFolder();
				file.CopyAsync(folder, L"Horion-import.schematic", NameCollisionOption::GenerateUniqueName)
				    .Completed([reply](const auto& copied, AsyncStatus copyStatus) {
					    try {
						    if (copyStatus == AsyncStatus::Completed) {
							    const auto path = copied.GetResults().Path();
							    reply->set_value({std::wstring(path.c_str(), path.size()), true});
							    return;
						    }
					    } catch (...) {}
					    reply->set_value({{}, false, "Could not copy the selected schematic into the game package."});
				    });
				return;
			}
		} catch (...) {}
		reply->set_value({{}, false, "Could not read the selected schematic's properties."});
	});
}

}  // namespace

std::future<File> pickUwpFile() {
	using namespace winrt::Windows::Storage;
	using winrt::Windows::Foundation::AsyncStatus;
	auto reply = std::make_shared<std::promise<File>>();
	auto result = reply->get_future();
	if (!Clipboard::onUiThread([reply] {
		try {
			Pickers::FileOpenPicker picker;
			picker.SettingsIdentifier(L"HorionAutoBuilderSchematicPicker");
			picker.FileTypeFilter().Append(L".schematic");
			picker.PickSingleFileAsync().Completed([reply](const auto& operation, AsyncStatus status) {
				try {
					if (status == AsyncStatus::Error) {
						reply->set_value({{}, false, "The UWP file picker failed."});
						return;
					}
					const auto file = status == AsyncStatus::Completed ? operation.GetResults() : StorageFile{nullptr};
					if (file) {
						stageFile(file, reply);
						return;
					}
				} catch (...) {}
				reply->set_value({});
			});
		} catch (...) { reply->set_value({{}, false, "Could not open the UWP file picker."}); }
	})) reply->set_value({{}, false, "Could not reach the UWP file picker dispatcher."});
	return result;
}

}  // namespace Horion::Win32::SchematicImport
