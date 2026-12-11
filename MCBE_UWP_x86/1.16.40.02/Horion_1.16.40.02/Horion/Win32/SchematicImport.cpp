#include "SchematicImport.h"
#include "Diagnostics.h"
#include "WorldTools.h"
#include "../Schematic/convert.hpp"

#include <Windows.h>
#include <ShObjIdl.h>
#include <wrl/client.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace Horion::Win32::SchematicImport {
namespace {

struct Plan {
	std::vector<SchematicPlacement> placements;
	std::string message;
};

struct Job {
	BuildContext world;
	BlockPosition origin;
	SchematicSettings settings;
	std::future<File> picker;
	std::future<Plan> plan;
};
std::mutex mutex;
std::optional<Job> job;
bool stopped = false;
std::mutex dialogMutex;
HWND desktopDialog = nullptr;
bool dialogStopping = false;

// IFileDialog::Show pumps messages on its own STA. Close it on that same
// thread when the unload worker posts to this private message-only window.
LRESULT CALLBACK dialogMessages(HWND window, UINT message, WPARAM w, LPARAM l) {
	if (message == WM_NCCREATE) {
		const auto* create = reinterpret_cast<const CREATESTRUCTW*>(l);
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
	} else if (message == WM_CLOSE) {
		if (auto* dialog = reinterpret_cast<IFileOpenDialog*>(GetWindowLongPtrW(window, GWLP_USERDATA)))
			dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
		return 0;
	}
	return DefWindowProcW(window, message, w, l);
}

struct DialogCancelWindow {
	static constexpr wchar_t className[] = L"HorionSchematicCancelWindow";
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	ATOM registration = 0;
	HWND window = nullptr;

	explicit DialogCancelWindow(IFileOpenDialog* dialog) {
		WNDCLASSW type{};
		type.hInstance = instance;
		type.lpszClassName = className;
		type.lpfnWndProc = &dialogMessages;
		registration = RegisterClassW(&type);
		if (registration)
			window = CreateWindowExW(0, className, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, dialog);
	}
	~DialogCancelWindow() {
		{
			const std::lock_guard lock(dialogMutex);
			if (desktopDialog == window) desktopDialog = nullptr;
		}
		if (window) DestroyWindow(window);
		if (registration) UnregisterClassW(className, instance);
	}
};

File desktopPickerError(HRESULT error) {
	Diagnostics::write("AutoBuilder: Windows file dialog failed (0x%08lX).", static_cast<unsigned long>(error));
	return {{}, false, "Could not select a file in the Windows file picker."};
}

File showDesktopPicker(HWND owner) {
	DWORD ownerProcess = 0;
	GetWindowThreadProcessId(owner, &ownerProcess);
	if (ownerProcess != GetCurrentProcessId()) return {{}, false, "The Minecraft window is not in focus."};
	struct Apartment {
		HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		~Apartment() { if (SUCCEEDED(status)) CoUninitialize(); }
	} apartment;
	if (FAILED(apartment.status)) return desktopPickerError(apartment.status);
	using Microsoft::WRL::ComPtr;
	ComPtr<IFileOpenDialog> dialog;
	auto status = CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
	if (FAILED(status)) return desktopPickerError(status);
	DWORD options = 0;
	const COMDLG_FILTERSPEC filter{L"Schematics (*.schematic)", L"*.schematic"};
	status = dialog->GetOptions(&options);
	if (SUCCEEDED(status)) status = dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT);
	if (SUCCEEDED(status)) status = dialog->SetFileTypes(1, &filter);
	if (SUCCEEDED(status)) status = dialog->SetDefaultExtension(L"schematic");
	if (SUCCEEDED(status)) status = dialog->SetTitle(L"Import schematic");
	if (FAILED(status)) return desktopPickerError(status);

	const DialogCancelWindow cancellation(dialog.Get());
	if (!cancellation.window) return desktopPickerError(HRESULT_FROM_WIN32(GetLastError()));
	{
		const std::lock_guard lock(dialogMutex);
		if (dialogStopping) return {};
		desktopDialog = cancellation.window;
	}
	status = dialog->Show(owner);
	if (status == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
	ComPtr<IShellItem> item;
	if (SUCCEEDED(status)) status = dialog->GetResult(&item);
	wchar_t* rawPath = nullptr;
	if (SUCCEEDED(status)) status = item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath);
	const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(rawPath, &CoTaskMemFree);
	if (FAILED(status)) return desktopPickerError(status);
	return path ? File{path.get()} : File{};
}

bool sameWorld(const BuildContext& a, const BuildContext& b) {
	return a.level == b.level && a.player == b.player && a.localServer == b.localServer && a.dimension == b.dimension;
}

bool parseInt(std::string_view text, int& value) {
	if (!text.empty() && text.front() == '+') text.remove_prefix(1);
	if (text.empty()) return false;
	const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
	return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::string_view word(std::string_view& line) {
	while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
	const auto token = line.substr(0, line.find(' '));
	line.remove_prefix(token.size());
	return token;
}

std::optional<BlockPosition> originFor(const SchematicRequest& request) {
	const auto& settings = request.settings;
	const auto player = floorWorldCell(request.world.feet);
	if (!player) return {};
	auto origin = settings.atAim && request.hit ? placementPosition(*request.hit).value_or(*player) : *player;
	const std::string_view coordinates[]{settings.x, settings.y, settings.z};
	for (unsigned i = 0; i < 3; ++i) {
		auto token = coordinates[i];
		const auto start = token.find_first_not_of(" \t");
		if (start == token.npos) continue;
		token = token.substr(start, token.find_last_not_of(" \t") - start + 1);
		const bool relative = token.front() == '~';
		if (relative) token.remove_prefix(1);
		int value = 0;
		if ((!relative || !token.empty()) && !parseInt(token, value)) return {};
		const auto resolved = static_cast<std::int64_t>(value) + (relative ? (*player)[i] : 0);
		if (resolved < -29999999 || resolved > 29999999) return {};
		origin[i] = static_cast<int>(resolved);
	}
	return validWorldCell(origin) ? std::optional{origin} : std::nullopt;
}

Plan convert(File file, BlockPosition origin, SchematicSettings settings) {
	struct TemporaryFile {
		const File& file;
		~TemporaryFile() { if (file.temporary) DeleteFileW(file.path.c_str()); }
	} cleanup{file};
	try {
		const auto schematic = readSchematicFile(file.path);
		ConvertOptions options;
		options.relative = false;
		options.originX = origin[0]; options.originY = origin[1]; options.originZ = origin[2];
		options.optimize = settings.optimize;
		options.includeAir = settings.includeAir;
		options.includeWater = settings.includeWater;
		options.dryWaterlogged = settings.dryWaterlogged;
		options.includeLava = settings.includeLava;
		options.includeStructureVoid = settings.includeVoid;
		const auto result = convertSchematic(schematic, options);
		std::vector<SchematicPlacement> placements;
		placements.reserve(result.commands);
		std::string_view text = result.text;
		while (!text.empty()) {
			auto line = text.substr(0, text.find('\n'));
			text.remove_prefix(std::min(text.size(), line.size() + 1));
			const auto verb = word(line);
			SchematicPlacement placement{};
			placement.single = verb == "/setblock";
			if (!placement.single && verb != "/fill") throw std::runtime_error("The converter returned an unknown command.");
			for (auto& coordinate : placement.first) if (!parseInt(word(line), coordinate)) throw std::runtime_error("Invalid schematic coordinates.");
			placement.last = placement.first;
			if (!placement.single)
				for (auto& coordinate : placement.last) if (!parseInt(word(line), coordinate)) throw std::runtime_error("Invalid schematic coordinates.");
			const auto first = line.find_first_not_of(' ');
			if (first == line.npos) throw std::runtime_error("Missing schematic block ID.");
			placement.block = line.substr(first);
			placements.push_back(std::move(placement));
		}
		Diagnostics::write("AutoBuilder: imported %d x %d x %d, commands=%d, unknown IDs=%d.",
		                   schematic.width, schematic.height, schematic.length, result.commands, result.skippedUnmapped);
		return {std::move(placements), result.skippedUnmapped ? " Unmapped blocks: " + std::to_string(result.skippedUnmapped) + '.' : std::string{}};
	} catch (const std::exception& error) {
		return {{}, error.what()};
	} catch (...) {
		return {{}, "The schematic could not be converted."};
	}
}

template <typename T>
bool ready(const std::future<T>& value) {
	return value.valid() && value.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void start(File file) {
	const auto temporary = file.temporary ? file.path : std::wstring{};
	try {
		job->plan = std::async(std::launch::async, &convert, std::move(file), job->origin, job->settings);
	} catch (...) {
		if (!temporary.empty()) DeleteFileW(temporary.c_str());
		job.reset();
		throw;
	}
}

}  // namespace

std::future<File> pickDesktopFile() {
	const auto window = GetForegroundWindow();
	return std::async(std::launch::async, &showDesktopPicker, window ? GetAncestor(window, GA_ROOT) : nullptr);
}

SchematicQueueResult tick(Construction& tools, const BuildContext& world, Picker picker) {
	const std::lock_guard lock(mutex);
	if (stopped) return {};
	auto request = std::exchange(tools.schematicRequest, std::nullopt);
	try {
		if (job && ready(job->picker)) {
			auto file = job->picker.get();
			if (!sameWorld(job->world, world)) {
				if (file.temporary) DeleteFileW(file.path.c_str());
				job.reset();
				return {"[AutoBuilder] The local world changed before import finished."};
			}
			if (file.path.empty()) {
				job.reset();
				return {file.error.empty() ? "[AutoBuilder] Schematic import cancelled." : "[AutoBuilder] " + file.error};
			}
			start(std::move(file));
		}
		if (job && ready(job->plan)) {
			auto plan = job->plan.get();
			const auto target = job->world;
			job.reset();
			if (!sameWorld(target, world)) return {"[AutoBuilder] The local world changed before import finished."};
			if (plan.placements.empty() && !plan.message.empty()) return {"[AutoBuilder] Import: " + plan.message};
			auto result = tools.queueSchematic(target, plan.placements);
			result.message = "[AutoBuilder] " + result.message + plan.message;
			return result;
		}
		if (!request) return {};
		if (job) return {"[AutoBuilder] A schematic import is already running."};
		if (!world.level || !world.player || !world.localServer || !sameWorld(world, request->world) || tools.builder.mode != BuilderMode::Schematic)
			return {"[AutoBuilder] Open Schematic mode in a local world."};
		if (tools.hasPendingBuild()) return {"[AutoBuilder] A build is already in progress."};
		const auto& settings = request->settings;
		const auto origin = originFor(*request);
		if (!origin) return {"[AutoBuilder] Invalid schematic origin. Use X/Y/Z or relative coordinates such as ~-2."};
		job = Job{world, *origin, settings, picker(), {}};
		return {"[AutoBuilder] Pick a .schematic in the system window."};
	} catch (...) {
		job.reset();
		return {"[AutoBuilder] Could not start the schematic import."};
	}
}

void stop() {
	const std::lock_guard lock(mutex);
	stopped = true;
	const std::lock_guard dialogLock(dialogMutex);
	dialogStopping = true;
	if (desktopDialog) PostMessageW(desktopDialog, WM_CLOSE, 0, 0);
}

bool idle() {
	const std::lock_guard lock(mutex);
	if (!job) return true;
	if ((job->picker.valid() && !ready(job->picker)) || (job->plan.valid() && !ready(job->plan))) return false;
	try {
		if (job->picker.valid()) {
			const auto file = job->picker.get();
			if (file.temporary) DeleteFileW(file.path.c_str());
		}
		if (job->plan.valid()) job->plan.get();
	} catch (...) {}
	job.reset();
	return true;
}

}  // namespace Horion::Win32::SchematicImport
