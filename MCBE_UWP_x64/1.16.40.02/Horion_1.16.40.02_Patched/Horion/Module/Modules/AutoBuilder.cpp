#include "AutoBuilder.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <stdio.h>
#include <string>
#include <utility>
#include <vector>

#include <Windows.h>
#include <commdlg.h>
#include <shobjidl.h>

// WinRT file picker. The game runs inside an AppContainer, so only the broker
// (the same mechanism the vanilla skin picker uses) can open files from
// arbitrary folders. The picked file is copied into the app's RoamingState and
// then read through the normal, app-owned path.
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.foundation.h>
#include <windows.storage.h>
#include <windows.storage.pickers.h>
#include <windows.ui.core.h>
#include <CoreWindow.h>
#include <asyncinfo.h>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "windowsapp.lib")

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

#include "../ModuleManager.h"
#include "ModManager.h"
#include "../../DrawUtils.h"
#include "../../../Utils/Logger.h"
#include "../../../Utils/Utils.h"

#include "../../Schematic/convert.hpp"
#include "../../Schematic/schematic.hpp"

static constexpr long long FILL_LIMIT = 32768;  // Bedrock /fill block limit
static constexpr int TICKING_CELL = 96;         // safe ticking area edge
static constexpr int MAX_TICKING_AREAS = 10;    // Bedrock area limit per dimension
static constexpr int PROBE_CHECK_TICKS = 15;    // far-end probe retry interval
static constexpr int PROBE_MAX_ATTEMPTS = 20;   // ~15 s, then build anyway
static constexpr int BUILD_SETTLE_TICKS = 10;   // let /fill finish before removing the area
// A build whose farthest block corner is inside this radius is already in the
// player's loaded area. Ticking area and far probe are pointless for it and
// only add latency, so both are skipped even when their settings are enabled.
static constexpr float NEAR_BUILD_RADIUS = 25.0f;
// Shape limits keep a typo from generating an unusable number of commands.
static constexpr int MAX_SHAPE_DIM = 256;      // cube length/width/height
static constexpr int MAX_SPHERE_RADIUS = 64;   // sphere radius

// Set to 1 only while debugging AutoBuilder. When 0 the high-frequency STEP and
// command traces are compiled out. Flip to 1 and rebuild to get the full trace
// back (also set AB_LOG_ENABLED below).
#ifndef AB_DEBUG_LOG
#define AB_DEBUG_LOG 0
#endif

// Master switch for the log file itself. Release builds keep this at 0: nothing
// is written and autobuilder_log.txt is not created. Set to 1 (together with
// AB_DEBUG_LOG) only for diagnosis.
#ifndef AB_LOG_ENABLED
#define AB_LOG_ENABLED 0
#endif

// ModManager applies the same byte patches that AutoModificator used to apply.
// When the /fill patch resolves on this build, the game accepts much larger
// volumes, so AutoBuilder does not need to split at 32768 and the artificial
// 1,000,000 command guard can be lifted. If the patch is unavailable (another
// build, failed signature), every helper falls back to the vanilla values.
static int abFillLimit() {
	return ModManager::isFillPatchActive() ? INT_MAX : (int)FILL_LIMIT;
}

static int abCommandLimit() {
	return ModManager::isFillPatchActive() ? INT_MAX : 1000000;
}

// ---------------------------------------------------------------- diagnostics
// Append-only log next to the game's roaming data. Every line is flushed and
// closed immediately, so the last line survives a hard crash. A vectored
// exception handler records the fault address and the last reached step, while
// SEH wrappers keep a fault inside the click path or the native command sender
// from killing the whole process.
static char g_abLogPath[MAX_PATH * 2] = {0};
static wchar_t g_abRoamPath[MAX_PATH * 2] = {0};
static DWORD g_abGameThreadId = 0;
static volatile LONG g_abLogLock = 0;
static char g_abLastStep[256] = "not started";
static volatile LONG g_abVehCount = 0;
static PVOID g_abVehHandle = nullptr;

static void abWriteLine(const char* text) {
#if AB_LOG_ENABLED
	FILE* f = nullptr;
	if (fopen_s(&f, g_abLogPath, "a") != 0 || f == nullptr)
		return;

	SYSTEMTIME st;
	GetLocalTime(&st);
	fprintf(f, "[%02u:%02u:%02u.%03u tid=%lu] %s\n", st.wHour, st.wMinute, st.wSecond,
	        st.wMilliseconds, (unsigned long)GetCurrentThreadId(), text);
	fflush(f);
	fclose(f);
#else
	(void)text;
#endif
}

static void abLogAlways(const char* fmt, ...) {
#if AB_LOG_ENABLED
	if (g_abLogPath[0] == 0 || fmt == nullptr)
		return;
	if (InterlockedCompareExchange(&g_abLogLock, 1, 0) != 0)
		return;

	char msg[1024];
	va_list args;
	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);

	abWriteLine(msg);
	InterlockedExchange(&g_abLogLock, 0);
#else
	(void)fmt;
#endif
}

static void abLog(const char* fmt, ...) {
#if AB_DEBUG_LOG && AB_LOG_ENABLED
	if (g_abLogPath[0] == 0 || fmt == nullptr)
		return;
	if (InterlockedCompareExchange(&g_abLogLock, 1, 0) != 0)
		return;

	char msg[1024];
	va_list args;
	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);

	abWriteLine(msg);
	InterlockedExchange(&g_abLogLock, 0);
#else
	(void)fmt;
#endif
}

static void abStep(const char* fmt, ...) {
	char msg[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);

	// Keep the last step up to date so the crash handler can report where a
	// fault happened, but only write the trace while debugging.
	strncpy_s(g_abLastStep, msg, _TRUNCATE);
#if AB_DEBUG_LOG && AB_LOG_ENABLED
	abLogAlways("STEP %s", msg);
#endif
}

static void abInitLogPath() {
	if (g_abLogPath[0] != 0)
		return;

	try {
		std::wstring roam = Logger::GetRoamingFolderPath();
		wcscpy_s(g_abRoamPath, roam.c_str());
		sprintf_s(g_abLogPath, "%S\\autobuilder_log.txt", roam.c_str());
	} catch (...) {
		char tmp[MAX_PATH] = {0};
		DWORD n = GetTempPathA(MAX_PATH, tmp);
		if (n == 0 || n >= MAX_PATH)
			return;
		sprintf_s(g_abLogPath, "%sautobuilder_log.txt", tmp);
	}
}

// ------------------------------------------------------------ schematic import
// The game runs inside a UWP AppContainer where the native Win32 dialogs are
// unusable. Files outside the package are fetched with the WinRT FileOpenPicker
// (see below); the in-game browser remains as a fallback for app-owned folders
// and for machines where the broker picker cannot start.

static std::vector<std::wstring> abSchematicFolders() {
	std::vector<std::wstring> folders;

	if (g_abRoamPath[0] == 0)
		abInitLogPath();
	if (g_abRoamPath[0] == 0)
		return folders;

	const std::wstring roam = g_abRoamPath;

	std::wstring local = roam;
	size_t slash = local.find_last_of(L"\\/");
	if (slash != std::wstring::npos)
		local = local.substr(0, slash);
	local += L"\\LocalState";

	const std::wstring roamSchematics = roam + L"\\schematics";
	const std::wstring localSchematics = local + L"\\schematics";
	CreateDirectoryW(roamSchematics.c_str(), nullptr);
	CreateDirectoryW(localSchematics.c_str(), nullptr);

	// Order matters: the dedicated folder wins over the roaming root, and the
	// roaming root wins over LocalState.
	folders.push_back(roamSchematics);
	folders.push_back(roam);
	folders.push_back(localSchematics);
	folders.push_back(local);
	return folders;
}


static std::wstring abUtf8ToWide(const std::string& text) {
	if (text.empty())
		return std::wstring();
	int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, nullptr, 0);
	UINT codePage = CP_UTF8;
	DWORD flags = MB_ERR_INVALID_CHARS;
	if (size <= 0) {
		codePage = CP_ACP;
		flags = 0;
		size = MultiByteToWideChar(codePage, flags, text.c_str(), -1, nullptr, 0);
	}
	if (size <= 0)
		return std::wstring();
	std::wstring wide(static_cast<size_t>(size - 1), L'\0');
	MultiByteToWideChar(codePage, flags, text.c_str(), -1, &wide[0], size);
	return wide;
}


static bool abCanOpenFile(const std::wstring& path) {
	if (path.empty())
		return false;
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
	                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	CloseHandle(file);
	return true;
}

// ------------------------------------------------------------- WinRT picker
// The game is an AppContainer app: CreateFileW on a path outside the package
// fails with ERROR_ACCESS_DENIED, and the legacy Win32 dialog never appears.
// The broker-based FileOpenPicker is the supported way to get such a file. The
// returned StorageFile cannot be opened by path either, so it is copied into
// RoamingState through IStorageFile::CopyOverload and the copy is imported.
namespace WSF = ABI::Windows::Foundation;
namespace WST = ABI::Windows::Storage;
namespace WSP = ABI::Windows::Storage::Pickers;
namespace WSC = ABI::Windows::Foundation::Collections;
namespace WSUI = ABI::Windows::UI::Core;

struct AbWinRtPickerState {
	bool active = false;
	bool copying = false;
	ComPtr<WSP::IFileOpenPicker> picker;
	ComPtr<WSF::IAsyncOperation<WST::StorageFile*>> pickOp;
	ComPtr<WSF::IAsyncOperation<WST::StorageFile*>> copyOp;
	std::wstring sourcePath;
};

static AbWinRtPickerState g_abPicker;
static std::mutex g_abPickerMutex;
static volatile LONG g_abPickerActive = 0;

static std::string abWideToUtf8(const std::wstring& text);

static std::string abTrimText(const std::string& text) {
	size_t start = 0;
	size_t end = text.size();
	while (start < end && static_cast<unsigned char>(text[start]) <= ' ')
		start++;
	while (end > start && static_cast<unsigned char>(text[end - 1]) <= ' ')
		end--;
	return text.substr(start, end - start);
}

// Last folder the user picked a schematic from. The FileOpenPicker API cannot
// be pointed at an arbitrary folder (SuggestedStartLocation is an enum), so the
// folder is remembered here in RAM for the session and, as a best effort,
// persisted next to the log. It also selects the closest PickerLocationId so
// the system dialog still opens near the last place after a restart.
static std::wstring g_abLastSchematicFolder;
static bool g_abLastSchematicFolderLoaded = false;

static std::wstring abLastFolderFilePath() {
	if (g_abRoamPath[0] == 0)
		abInitLogPath();
	if (g_abRoamPath[0] == 0)
		return std::wstring();
	return std::wstring(g_abRoamPath) + L"\\autobuilder_last_folder.txt";
}

static void abLoadLastSchematicFolder() {
	if (g_abLastSchematicFolderLoaded)
		return;
	g_abLastSchematicFolderLoaded = true;

	std::wstring file = abLastFolderFilePath();
	if (file.empty())
		return;
	HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
	                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return;

	char buffer[1024] = {};
	DWORD read = 0;
	ReadFile(handle, buffer, sizeof(buffer) - 1, &read, nullptr);
	CloseHandle(handle);
	if (read == 0)
		return;

	std::string utf8(buffer, read);
	g_abLastSchematicFolder = abUtf8ToWide(abTrimText(utf8));
	abLog("picker: remembered folder %S", g_abLastSchematicFolder.c_str());
}

static void abRememberSchematicFolder(const std::wstring& folder) {
	if (folder.empty())
		return;
	g_abLastSchematicFolder = folder;
	g_abLastSchematicFolderLoaded = true;
	abLog("picker: remembering folder %S", folder.c_str());

	std::wstring file = abLastFolderFilePath();
	if (file.empty())
		return;
	std::string utf8 = abWideToUtf8(folder);
	HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
	                            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return;
	DWORD written = 0;
	WriteFile(handle, utf8.c_str(), (DWORD)utf8.size(), &written, nullptr);
	CloseHandle(handle);
}

// Maps a folder to the nearest PickerLocationId. The system picker only accepts
// these enum values, so this is the best approximation of "open where I left".
static WSP::PickerLocationId abPickerLocationForFolder(const std::wstring& folder) {
	if (folder.empty())
		return WSP::PickerLocationId_Unspecified;

	wchar_t profile[512] = {};
	DWORD length = GetEnvironmentVariableW(L"USERPROFILE", profile, 512);
	if (length == 0 || length >= 512)
		return WSP::PickerLocationId_ComputerFolder;

	auto startsWithNoCase = [](const std::wstring& text, const std::wstring& prefix) {
		if (text.size() < prefix.size())
			return false;
		return _wcsnicmp(text.c_str(), prefix.c_str(), prefix.size()) == 0;
	};

	const std::wstring base = profile;
	if (startsWithNoCase(folder, base + L"\\Documents"))
		return WSP::PickerLocationId_DocumentsLibrary;
	if (startsWithNoCase(folder, base + L"\\Desktop"))
		return WSP::PickerLocationId_Desktop;
	if (startsWithNoCase(folder, base + L"\\Downloads"))
		return WSP::PickerLocationId_Downloads;
	if (startsWithNoCase(folder, base + L"\\Pictures"))
		return WSP::PickerLocationId_PicturesLibrary;
	if (startsWithNoCase(folder, base + L"\\Music"))
		return WSP::PickerLocationId_MusicLibrary;
	if (startsWithNoCase(folder, base + L"\\Videos"))
		return WSP::PickerLocationId_VideosLibrary;
	return WSP::PickerLocationId_ComputerFolder;
}

enum class AbPickerPoll {
	Pending,
	Completed,
	Cancelled,
	Failed
};

static void abPickerReset() {
	g_abPicker.active = false;
	g_abPicker.copying = false;
	g_abPicker.picker.Reset();
	g_abPicker.pickOp.Reset();
	g_abPicker.copyOp.Reset();
	g_abPicker.sourcePath.clear();
	InterlockedExchange(&g_abPickerActive, 0);
}

bool abWinRtPickerActive() {
	return InterlockedCompareExchange(&g_abPickerActive, 0, 0) != 0;
}

static bool abEnsureWinRT() {
	// RoInitialize is per thread. S_FALSE means this thread was already in the
	// MTA, RPC_E_CHANGED_MODE means it is already initialized in another mode;
	// both are fine because the picker itself is agile.
	HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
	if (hr == S_OK || hr == S_FALSE || hr == RPC_E_CHANGED_MODE) {
		abLog("picker: WinRT ready (RoInitialize hr=0x%08lX)", (unsigned long)hr);
		return true;
	}
	abLog("picker: RoInitialize failed hr=0x%08lX", (unsigned long)hr);
	return false;
}

static HWND abCoreWindowHandle() {
	ComPtr<WSUI::ICoreWindowStatic> statics;
	HRESULT hr = RoGetActivationFactory(
	    HStringReference(RuntimeClass_Windows_UI_Core_CoreWindow).Get(),
	    __uuidof(WSUI::ICoreWindowStatic), reinterpret_cast<void**>(statics.GetAddressOf()));
	if (FAILED(hr) || statics == nullptr)
		return nullptr;

	ComPtr<WSUI::ICoreWindow> window;
	hr = statics->GetForCurrentThread(window.GetAddressOf());
	if (FAILED(hr) || window == nullptr)
		return nullptr;

	ComPtr<ICoreWindowInterop> interop;
	if (FAILED(window.As(&interop)) || interop == nullptr)
		return nullptr;

	HWND hwnd = nullptr;
	interop->get_WindowHandle(&hwnd);
	return hwnd;
}

static BOOL CALLBACK abWindowEnumProc(HWND hwnd, LPARAM param) {
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (pid != GetCurrentProcessId())
		return TRUE;
	if (!IsWindowVisible(hwnd))
		return TRUE;

	RECT client = {};
	if (!GetClientRect(hwnd, &client))
		return TRUE;
	if (client.right - client.left < 320 || client.bottom - client.top < 240)
		return TRUE;

	*reinterpret_cast<HWND*>(param) = hwnd;
	return FALSE;
}

static HWND abFindGameWindow() {
	HWND hwnd = abCoreWindowHandle();
	if (hwnd != nullptr)
		return hwnd;

	hwnd = GetActiveWindow();
	if (hwnd != nullptr)
		return hwnd;

	hwnd = GetForegroundWindow();
	if (hwnd != nullptr) {
		DWORD pid = 0;
		GetWindowThreadProcessId(hwnd, &pid);
		if (pid == GetCurrentProcessId())
			return hwnd;
	}

	HWND found = nullptr;
	EnumWindows(abWindowEnumProc, reinterpret_cast<LPARAM>(&found));
	return found;
}

static bool abStartWinRtPicker() {
	std::lock_guard<std::mutex> lock(g_abPickerMutex);
	if (g_abPicker.active)
		return true;
	if (!abEnsureWinRT())
		return false;

	abPickerReset();

	ComPtr<IInspectable> inspected;
	HRESULT hr = RoActivateInstance(
	    HStringReference(RuntimeClass_Windows_Storage_Pickers_FileOpenPicker).Get(),
	    inspected.GetAddressOf());
	if (FAILED(hr) || inspected == nullptr) {
		abLog("picker: RoActivateInstance failed hr=0x%08lX", (unsigned long)hr);
		return false;
	}

	hr = inspected.As(&g_abPicker.picker);
	if (FAILED(hr) || g_abPicker.picker == nullptr) {
		abLog("picker: IFileOpenPicker QI failed hr=0x%08lX", (unsigned long)hr);
		abPickerReset();
		return false;
	}

	ComPtr<WSC::IVector<HSTRING>> filter;
	hr = g_abPicker.picker->get_FileTypeFilter(&filter);
	if (FAILED(hr) || filter == nullptr) {
		abLog("picker: FileTypeFilter failed hr=0x%08lX", (unsigned long)hr);
		abPickerReset();
		return false;
	}

	HStringReference extension(L".schematic");
	hr = filter->Append(extension.Get());
	if (FAILED(hr)) {
		abLog("picker: adding .schematic failed hr=0x%08lX", (unsigned long)hr);
		abPickerReset();
		return false;
	}

	// A stable settings identifier makes the picker remember the folder the
	// user navigated to last time, even across game restarts. Windows stores the
	// result under PersistedPickerData for this package.
	hr = g_abPicker.picker->put_SettingsIdentifier(
	    HStringReference(L"HorionAutoBuilderSchematicPicker").Get());
	abLog("picker: SettingsIdentifier hr=0x%08lX", (unsigned long)hr);
	g_abPicker.picker->put_ViewMode(WSP::PickerViewMode_List);

	// Do not set SuggestedStartLocation here. The persisted picker location is
	// the exact last folder; setting a PickerLocationId makes the dialog ignore
	// it and fall back to Documents/This PC on some Windows builds.
	abLoadLastSchematicFolder();
	if (!g_abLastSchematicFolder.empty())
		abLog("picker: last folder %S (restored by SettingsIdentifier)",
		      g_abLastSchematicFolder.c_str());

	// InitializeWithWindow only works with a window owned by the calling thread.
	// The CoreWindow lookup below succeeds only on the game's UI thread; passing
	// an arbitrary window found with EnumWindows returns E_ACCESSDENIED and can
	// break the SettingsIdentifier association. When it is not available, let
	// the broker associate the picker with the app's CoreWindow itself.
	HWND hwnd = abCoreWindowHandle();
	if (hwnd != nullptr) {
		ComPtr<IInitializeWithWindow> init;
		if (SUCCEEDED(g_abPicker.picker.As(&init)) && init != nullptr) {
			hr = init->Initialize(hwnd);
			abLog("picker: Initialize(core hwnd=%p) hr=0x%08lX", hwnd, (unsigned long)hr);
		}
	} else {
		abLog("picker: no CoreWindow on this thread, letting the broker associate it");
	}

	hr = g_abPicker.picker->PickSingleFileAsync(g_abPicker.pickOp.GetAddressOf());
	if (FAILED(hr) || g_abPicker.pickOp == nullptr) {
		abLog("picker: PickSingleFileAsync failed hr=0x%08lX", (unsigned long)hr);
		abPickerReset();
		return false;
	}

	g_abPicker.active = true;
	InterlockedExchange(&g_abPickerActive, 1);
	abLog("picker: started, waiting for the system window");
	return true;
}

static AbPickerPoll abPollWinRtPicker(std::wstring& outPath, std::string& reason) {
	std::lock_guard<std::mutex> lock(g_abPickerMutex);
	outPath.clear();
	reason.clear();
	if (!g_abPicker.active)
		return AbPickerPoll::Pending;

	auto fail = [&](const char* what, HRESULT hr) {
		char buffer[160];
		sprintf_s(buffer, "%s (hr=0x%08lX)", what, (unsigned long)hr);
		reason = buffer;
		abLog("picker: %s", buffer);
		abPickerReset();
		return AbPickerPoll::Failed;
	};

	if (!g_abPicker.copying) {
		if (g_abPicker.pickOp == nullptr) {
			reason = "picker operation disappeared";
			abPickerReset();
			return AbPickerPoll::Failed;
		}

		ComPtr<WSF::IAsyncInfo> info;
		HRESULT hr = g_abPicker.pickOp.As(&info);
		if (FAILED(hr) || info == nullptr)
			return fail("picker: IAsyncInfo QI failed", hr);

		WSF::AsyncStatus status = WSF::AsyncStatus::Started;
		hr = info->get_Status(&status);
		if (FAILED(hr))
			return fail("picker: get_Status failed", hr);

		if (status == WSF::AsyncStatus::Started)
			return AbPickerPoll::Pending;
		if (status == WSF::AsyncStatus::Canceled) {
			abLog("picker: cancelled by user");
			abPickerReset();
			return AbPickerPoll::Cancelled;
		}
		if (status == WSF::AsyncStatus::Error) {
			HRESULT error = S_OK;
			info->get_ErrorCode(&error);
			return fail("picker: async operation failed", error);
		}
		if (status != WSF::AsyncStatus::Completed)
			return AbPickerPoll::Pending;

		ComPtr<WST::IStorageFile> file;
		hr = g_abPicker.pickOp->GetResults(file.GetAddressOf());
		if (FAILED(hr))
			return fail("picker: GetResults failed", hr);
		if (file == nullptr) {
			abLog("picker: no file selected");
			abPickerReset();
			return AbPickerPoll::Cancelled;
		}

		ComPtr<WST::IStorageItem> item;
		if (SUCCEEDED(file.As(&item)) && item != nullptr) {
			HSTRING path = nullptr;
			if (SUCCEEDED(item->get_Path(&path)) && path != nullptr) {
				UINT32 length = 0;
				PCWSTR raw = WindowsGetStringRawBuffer(path, &length);
				if (raw != nullptr)
					g_abPicker.sourcePath.assign(raw, length);
				WindowsDeleteString(path);
			}
		}
		abLog("picker: selected %S", g_abPicker.sourcePath.c_str());
		{
			size_t slash = g_abPicker.sourcePath.find_last_of(L"\\/");
			if (slash != std::wstring::npos && slash > 0)
				abRememberSchematicFolder(g_abPicker.sourcePath.substr(0, slash));
		}

		ComPtr<WST::IApplicationDataStatics> appDataStatics;
		hr = RoGetActivationFactory(
		    HStringReference(RuntimeClass_Windows_Storage_ApplicationData).Get(),
		    __uuidof(WST::IApplicationDataStatics),
		    reinterpret_cast<void**>(appDataStatics.GetAddressOf()));
		if (FAILED(hr) || appDataStatics == nullptr)
			return fail("picker: ApplicationData factory failed", hr);

		ComPtr<WST::IApplicationData> appData;
		hr = appDataStatics->get_Current(&appData);
		if (FAILED(hr) || appData == nullptr)
			return fail("picker: ApplicationData.Current failed", hr);

		ComPtr<WST::IStorageFolder> roaming;
		hr = appData->get_RoamingFolder(&roaming);
		if (FAILED(hr) || roaming == nullptr)
			return fail("picker: RoamingFolder failed", hr);

		HStringReference destination(L"autobuilder_import.schematic");
		hr = file->CopyOverload(roaming.Get(), destination.Get(),
		                        WST::NameCollisionOption_ReplaceExisting,
		                        g_abPicker.copyOp.GetAddressOf());
		if (FAILED(hr) || g_abPicker.copyOp == nullptr)
			return fail("picker: copy into RoamingState failed", hr);

		g_abPicker.copying = true;
		abLog("picker: copying into RoamingState");
		return AbPickerPoll::Pending;
	}

	if (g_abPicker.copyOp == nullptr) {
		reason = "picker copy operation disappeared";
		abPickerReset();
		return AbPickerPoll::Failed;
	}

	ComPtr<WSF::IAsyncInfo> info;
	HRESULT hr = g_abPicker.copyOp.As(&info);
	if (FAILED(hr) || info == nullptr)
		return fail("picker: copy IAsyncInfo QI failed", hr);

	WSF::AsyncStatus status = WSF::AsyncStatus::Started;
	hr = info->get_Status(&status);
	if (FAILED(hr))
		return fail("picker: copy get_Status failed", hr);

	if (status == WSF::AsyncStatus::Started)
		return AbPickerPoll::Pending;
	if (status == WSF::AsyncStatus::Canceled) {
		abLog("picker: copy cancelled");
		abPickerReset();
		return AbPickerPoll::Cancelled;
	}
	if (status == WSF::AsyncStatus::Error) {
		HRESULT error = S_OK;
		info->get_ErrorCode(&error);
		return fail("picker: copy operation failed", error);
	}

	ComPtr<WST::IStorageFile> copied;
	hr = g_abPicker.copyOp->GetResults(copied.GetAddressOf());
	if (FAILED(hr))
		return fail("picker: copy GetResults failed", hr);

	std::wstring destination = std::wstring(g_abRoamPath) + L"\\autobuilder_import.schematic";
	abLog("picker: copied to %S", destination.c_str());

	abPickerReset();
	outPath = destination;
	return AbPickerPoll::Completed;
}

static std::string abWideToUtf8(const std::wstring& text) {
	if (text.empty())
		return std::string();
	int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
	if (size <= 0)
		return std::string();
	std::string out(static_cast<size_t>(size - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, &out[0], size, nullptr, nullptr);
	return out;
}

static std::wstring abJoinPath(const std::wstring& base, const std::wstring& name) {
	if (base.empty())
		return name;
	wchar_t last = base.back();
	if (last == L'\\' || last == L'/')
		return base + name;
	return base + L"\\" + name;
}

static bool abIsSchematicName(const std::wstring& name) {
	static const wchar_t* ext = L".schematic";
	const size_t extLen = 10;
	if (name.size() <= extLen)
		return false;
	for (size_t i = 0; i < extLen; i++) {
		wchar_t a = name[name.size() - extLen + i];
		wchar_t b = ext[i];
		if (a >= L'A' && a <= L'Z') a = (wchar_t)(a - L'A' + L'a');
		if (a != b)
			return false;
	}
	return true;
}

static bool abWideLess(const std::wstring& a, const std::wstring& b) {
	size_t n = a.size() < b.size() ? a.size() : b.size();
	for (size_t i = 0; i < n; i++) {
		wchar_t ca = a[i], cb = b[i];
		if (ca >= L'A' && ca <= L'Z') ca = (wchar_t)(ca - L'A' + L'a');
		if (cb >= L'A' && cb <= L'Z') cb = (wchar_t)(cb - L'A' + L'a');
		if (ca != cb)
			return ca < cb;
	}
	return a.size() < b.size();
}

static std::wstring abEllipsize(const std::wstring& text, size_t maxChars) {
	if (text.size() <= maxChars || maxChars < 4)
		return text;
	return text.substr(0, maxChars - 3) + L"...";
}

// Shared geometry for the browser. Render and input both call this so a click
// always lands on the row that was drawn there.
struct AbBrowserLayout {
	vec4_t box;
	vec4_t title;
	vec4_t upBtn;
	vec4_t refreshBtn;
	vec4_t drivesBtn;
	vec4_t cancelBtn;
	float listTop = 0.f;
	float listBottom = 0.f;
	float rowH = 12.f;
	int visibleRows = 1;
};

static AbBrowserLayout abBrowserLayout() {
	AbBrowserLayout layout;
	C_GuiData* gui = g_Data.getGuiData();
	vec2_t ws(800.f, 600.f);
	if (gui != nullptr)
		ws = gui->windowSize;

	float width = 560.f;
	float height = 420.f;
	if (width > ws.x - 20.f) width = ws.x - 20.f;
	if (height > ws.y - 20.f) height = ws.y - 20.f;
	if (width < 220.f) width = ws.x;
	if (height < 160.f) height = ws.y;

	float left = (ws.x - width) * 0.5f;
	float top = (ws.y - height) * 0.5f;

	layout.box = vec4_t(left, top, left + width, top + height);
	layout.title = vec4_t(left, top, left + width, top + 18.f);
	layout.upBtn = vec4_t(left + 6.f, top + 22.f, left + 52.f, top + 36.f);
	layout.refreshBtn = vec4_t(left + 58.f, top + 22.f, left + 122.f, top + 36.f);
	layout.drivesBtn = vec4_t(left + 128.f, top + 22.f, left + 186.f, top + 36.f);
	layout.cancelBtn = vec4_t(left + width - 70.f, top + 22.f, left + width - 6.f, top + 36.f);
	layout.listTop = top + 40.f;
	layout.listBottom = top + height - 20.f;

	float rows = (layout.listBottom - layout.listTop) / layout.rowH;
	layout.visibleRows = (int)rows;
	if (layout.visibleRows < 1)
		layout.visibleRows = 1;
	return layout;
}

// ----------------------------------------------------------- browser internals
void AutoBuilder::openSchematicBrowserLocked() {
	browserOpen = true;
	browserUnreadable = false;
	browserScroll = 0;
	browserPickedPath.clear();
	browserPickedReady = false;
	browserPendingKey = -1;
	browserPendingDown = false;

	std::vector<std::wstring> folders = abSchematicFolders();
	// Start in the roaming root: it holds the dedicated "schematics" folder and
	// is where most users drop a file.
	if (folders.size() > 1)
		browserDir = folders[1];
	else
		browserDir = folders.empty() ? std::wstring() : folders.front();
	refreshBrowserLocked();
	if (browserUnreadable) {
		// The starting folder may be missing; fall back to the drive list
		// instead of showing an unusable modal.
		browserDir.clear();
		browserUnreadable = false;
		refreshBrowserLocked();
	}
	abLog("import: browser open dir=%S entries=%d", browserDir.c_str(), (int)browserEntries.size());
}

void AutoBuilder::refreshBrowserLocked() {
	browserEntries.clear();
	browserUnreadable = false;

	if (browserDir.empty()) {
		// Root view: every fixed / removable / network drive.
		DWORD mask = GetLogicalDrives();
		for (int i = 0; i < 26; i++) {
			if ((mask & (1u << i)) == 0)
				continue;
			std::wstring root;
			root.push_back((wchar_t)(L'A' + i));
			root += L":\\";
			UINT type = GetDriveTypeW(root.c_str());
			if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_REMOTE)
				continue;
			BrowserEntry entry;
			entry.name = root;
			entry.isDir = true;
			browserEntries.push_back(entry);
		}
		std::sort(browserEntries.begin(), browserEntries.end(),
		          [](const BrowserEntry& a, const BrowserEntry& b) { return abWideLess(a.name, b.name); });
		return;
	}

	std::wstring pattern = browserDir;
	if (pattern.empty() || (pattern.back() != L'\\' && pattern.back() != L'/'))
		pattern += L'\\';
	pattern += L'*';

	WIN32_FIND_DATAW data = {};
	HANDLE handle = FindFirstFileW(pattern.c_str(), &data);
	if (handle == INVALID_HANDLE_VALUE) {
		browserUnreadable = true;
		return;
	}

	std::vector<BrowserEntry> dirs;
	std::vector<BrowserEntry> files;
	do {
		std::wstring name = data.cFileName;
		if (name == L"." || name == L"..")
			continue;
		DWORD attrs = data.dwFileAttributes;
		if ((attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0)
			continue;
		if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
			BrowserEntry entry;
			entry.name = name;
			entry.isDir = true;
			dirs.push_back(entry);
		} else if (abIsSchematicName(name)) {
			BrowserEntry entry;
			entry.name = name;
			entry.size = (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
			files.push_back(entry);
		}
	} while (FindNextFileW(handle, &data));
	FindClose(handle);

	std::sort(dirs.begin(), dirs.end(),
	          [](const BrowserEntry& a, const BrowserEntry& b) { return abWideLess(a.name, b.name); });
	std::sort(files.begin(), files.end(),
	          [](const BrowserEntry& a, const BrowserEntry& b) { return abWideLess(a.name, b.name); });
	browserEntries = std::move(dirs);
	browserEntries.insert(browserEntries.end(), files.begin(), files.end());
}

void AutoBuilder::browserGoUpLocked() {
	if (browserDir.empty())
		return;

	std::wstring dir = browserDir;
	while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/'))
		dir.pop_back();

	if (dir.size() == 2 && dir[1] == L':') {
		browserDir.clear();  // back to the drive list
	} else {
		size_t slash = dir.find_last_of(L"\\/");
		if (slash == std::wstring::npos)
			browserDir.clear();
		else if (slash == 2 && dir.size() > 2 && dir[1] == L':')
			browserDir = dir.substr(0, 3);  // keep the "C:\" root intact
		else
			browserDir = dir.substr(0, slash);
	}

	browserScroll = 0;
	refreshBrowserLocked();
}

void AutoBuilder::browserActivateLocked(int index) {
	if (index < 0 || index >= (int)browserEntries.size())
		return;

	BrowserEntry entry = browserEntries[index];
	if (entry.isDir) {
		browserDir = browserDir.empty() ? entry.name : abJoinPath(browserDir, entry.name);
		browserScroll = 0;
		refreshBrowserLocked();
		return;
	}

	browserPickedPath = abJoinPath(browserDir, entry.name);
	browserPickedReady = true;
	browserOpen = false;
	abLog("import: browser selected %S", browserPickedPath.c_str());
}

bool AutoBuilder::browserTakePicked(std::wstring& outPath) {
	std::lock_guard<std::mutex> lock(browserMutex);
	if (!browserPickedReady)
		return false;
	outPath = browserPickedPath;
	browserPickedPath.clear();
	browserPickedReady = false;
	return !outPath.empty();
}

void AutoBuilder::processSchematicBrowser() {
	std::wstring picked;
	if (!browserTakePicked(picked))
		return;

	abInitLogPath();
	abLog("import: browser picked %S", picked.c_str());

	if (!abCanOpenFile(picked)) {
		abLog("import: picked file is not readable (error=%lu)", (unsigned long)GetLastError());
		chat("%s[AutoBuilder]%s Cannot read %S.", RED, GRAY, picked.c_str());
		return;
	}

	if (job.active) {
		abLog("import: rejected, a build is already running");
		chat("%s[AutoBuilder]%s A build is already in progress.", YELLOW, GRAY);
		return;
	}

	// The build is driven by onTick, so the module has to be on.
	if (!isEnabled()) {
		abLog("import: module disabled, enabling it for the build");
		toggle();
	}

	// A press captured before the modal opened must not build afterwards.
	clickCaptured = false;
	rightHeld = false;

	importSchematicFile(picked);
}

bool AutoBuilder::shouldSuppressPlacement() {
	// While a file is being picked the click belongs to the selection UI, not
	// to the world. No held block may be placed in that mode.
	if (abWinRtPickerActive() || isBrowserOpen())
		return true;

	// Only sticky corner selection by the clicked block needs the vanilla
	// placement suppressed; with the face offset the held block lands where the
	// player expects it. Shapes also suppress it: the shape's own /fill commands
	// place every block, and for a sphere the click position is the bounding-box
	// corner, which is outside the sphere and would otherwise leave a stray block.
	if (isEnabled() && isShapesMode())
		return true;
	return isEnabled() && isStickyMode() && noBlockPlace && !stickyFaceOffset;
}

bool AutoBuilder::isBrowserOpen() const {
	std::lock_guard<std::mutex> lock(browserMutex);
	return browserOpen;
}

void AutoBuilder::browserClick(int key, bool down) {
	if (!down || key != 0)  // left button press only
		return;

	// This runs on the loader thread, where getMousePos() can be one frame
	// stale (or zero). Only remember the press; renderSchematicBrowser applies
	// it with the same fresh coordinates the menu uses.
	std::lock_guard<std::mutex> lock(browserMutex);
	if (!browserOpen)
		return;
	browserPendingKey = key;
	browserPendingDown = down;
	abLog("browser: click queued key=%d down=%d", key, down ? 1 : 0);
}

void AutoBuilder::browserHandleClickLocked(int key, bool down, const vec2_t& mouse) {
	(void)key;
	(void)down;

	AbBrowserLayout layout = abBrowserLayout();
	vec2_t point = mouse;
	abLog("browser: click at %.1f,%.1f box=%.1f,%.1f..%.1f,%.1f", mouse.x, mouse.y,
	      layout.box.x, layout.box.y, layout.box.z, layout.box.w);
	if (!layout.box.contains(&point)) {
		abLog("browser: click outside, closing");
		browserOpen = false;
		browserPickedReady = false;
		browserPendingKey = -1;
		return;
	}
	if (layout.upBtn.contains(&point)) {
		browserGoUpLocked();
		return;
	}
	if (layout.refreshBtn.contains(&point)) {
		refreshBrowserLocked();
		return;
	}
	if (layout.drivesBtn.contains(&point)) {
		browserDir.clear();
		browserScroll = 0;
		refreshBrowserLocked();
		return;
	}
	if (layout.cancelBtn.contains(&point)) {
		browserOpen = false;
		browserPickedReady = false;
		return;
	}
	if (mouse.y >= layout.listTop && mouse.y < layout.listBottom) {
		int row = (int)((mouse.y - layout.listTop) / layout.rowH);
		browserActivateLocked(browserScroll + row);
	}
}

void AutoBuilder::browserWheel(bool up) {
	std::lock_guard<std::mutex> lock(browserMutex);
	if (!browserOpen)
		return;

	int count = (int)browserEntries.size();
	int maxScroll = count - browserVisibleRows;
	if (maxScroll < 0) maxScroll = 0;

	browserScroll += up ? -3 : 3;
	if (browserScroll < 0) browserScroll = 0;
	if (browserScroll > maxScroll) browserScroll = maxScroll;
}

void AutoBuilder::closeSchematicBrowser() {
	std::lock_guard<std::mutex> lock(browserMutex);
	browserOpen = false;
	browserPickedReady = false;
	browserPickedPath.clear();
	browserPendingKey = -1;
	browserPendingDown = false;
}

void AutoBuilder::renderSchematicBrowser() {
	std::lock_guard<std::mutex> lock(browserMutex);
	if (!browserOpen)
		return;

	C_GuiData* gui = g_Data.getGuiData();
	if (gui == nullptr)
		return;

	AbBrowserLayout layout = abBrowserLayout();

	vec2_t mouse(0.f, 0.f);
	vec2_t* raw = g_Data.getClientInstance()->getMousePos();
	if (raw != nullptr) {
		mouse = *raw;
		mouse.div(gui->windowSizeReal);
		mouse.mul(gui->windowSize);
	}

	// Apply a press queued on the loader thread with this frame's real mouse
	// position. This is the same coordinate space the ClickGui itself uses.
	if (browserPendingKey >= 0) {
		int key = browserPendingKey;
		bool down = browserPendingDown;
		browserPendingKey = -1;
		browserPendingDown = false;
		browserHandleClickLocked(key, down, mouse);
		if (!browserOpen)
			return;
		layout = abBrowserLayout();
	}

	int count = (int)browserEntries.size();
	int maxScroll = count - layout.visibleRows;
	if (maxScroll < 0) maxScroll = 0;
	if (browserScroll < 0) browserScroll = 0;
	if (browserScroll > maxScroll) browserScroll = maxScroll;
	browserVisibleRows = layout.visibleRows;

	// Dim the menu behind the modal, then draw the frame.
	DrawUtils::fillRectangle(vec4_t(0.f, 0.f, gui->widthGame, gui->heightGame), MC_Color(0, 0, 0), 0.4f);
	DrawUtils::fillRectangle(layout.box, MC_Color(13, 20, 32), 0.97f);
	DrawUtils::drawRectangle(layout.box, MC_Color(120, 160, 220), 0.9f, 1.f);
	DrawUtils::fillRectangle(layout.title, MC_Color(26, 42, 66), 0.98f);

	std::string title = "Import .schematic";
	DrawUtils::drawText(vec2_t(layout.box.x + 8.f, layout.box.y + 4.f), &title, MC_Color(255, 255, 255), 1.f);
	std::string hint = "Esc = cancel";
	DrawUtils::drawText(vec2_t(layout.box.z - 92.f, layout.box.y + 4.f), &hint, MC_Color(180, 190, 210), 0.9f);

	auto drawButton = [&](vec4_t& rect, const char* label) {
		bool hover = rect.contains(&mouse);
		DrawUtils::fillRectangle(rect, hover ? MC_Color(58, 92, 140) : MC_Color(36, 54, 82), 0.95f);
		DrawUtils::drawRectangle(rect, MC_Color(120, 160, 220), 0.8f, 0.5f);
		std::string text = label;
		DrawUtils::drawText(vec2_t(rect.x + 5.f, rect.y + 2.f), &text, MC_Color(255, 255, 255), 0.9f);
	};
	drawButton(layout.upBtn, "Up");
	drawButton(layout.refreshBtn, "Refresh");
	drawButton(layout.drivesBtn, "Drives");
	drawButton(layout.cancelBtn, "Cancel");

	DrawUtils::setClipRect(layout.listTop, layout.listBottom);
	if (browserEntries.empty()) {
		std::string empty = browserUnreadable ? "This folder cannot be read."
		                                      : "No folders or .schematic files here.";
		DrawUtils::drawText(vec2_t(layout.box.x + 10.f, layout.listTop + 6.f), &empty,
		                    MC_Color(220, 120, 120), 1.f);
	} else {
		for (int i = 0; i < layout.visibleRows; i++) {
			int idx = browserScroll + i;
			if (idx >= count)
				break;
			BrowserEntry& entry = browserEntries[idx];
			float rowY = layout.listTop + i * layout.rowH;
			bool hover = mouse.y >= rowY && mouse.y < rowY + layout.rowH &&
			             mouse.x > layout.box.x && mouse.x < layout.box.z;
			if (hover)
				DrawUtils::fillRectangle(vec4_t(layout.box.x + 2.f, rowY, layout.box.z - 2.f, rowY + layout.rowH),
				                         MC_Color(40, 66, 104), 0.85f);

			std::wstring wide = entry.isDir ? (L"[DIR] " + entry.name) : entry.name;
			std::string text = abWideToUtf8(abEllipsize(wide, 90));
			MC_Color color = entry.isDir ? MC_Color(150, 200, 255) : MC_Color(235, 235, 235);
			DrawUtils::drawText(vec2_t(layout.box.x + 8.f, rowY + 1.f), &text, color, 1.f);
		}
	}
	DrawUtils::clearClipRect();

	if (count > layout.visibleRows) {
		float trackTop = layout.listTop;
		float trackBottom = layout.listBottom;
		float trackH = trackBottom - trackTop;
		float thumbH = trackH * (float)layout.visibleRows / (float)count;
		if (thumbH < 10.f) thumbH = 10.f;
		float t = (float)browserScroll / (float)(count - layout.visibleRows);
		float thumbY = trackTop + (trackH - thumbH) * t;
		DrawUtils::fillRectangle(vec4_t(layout.box.z - 7.f, thumbY, layout.box.z - 3.f, thumbY + thumbH),
		                         MC_Color(120, 160, 220), 0.9f);
	}

	std::string footer = browserDir.empty() ? "Drives" : abWideToUtf8(abEllipsize(browserDir, 70));
	DrawUtils::drawText(vec2_t(layout.box.x + 8.f, layout.box.w - 16.f), &footer,
	                    MC_Color(160, 180, 205), 0.9f);
	std::string counter = std::to_string(count) + " item(s)";
	DrawUtils::drawText(vec2_t(layout.box.z - 70.f, layout.box.w - 16.f), &counter,
	                    MC_Color(160, 180, 205), 0.9f);
}

// ------------------------------------------------- browser access from hooks
void abRenderSchematicBrowser() {
	if (moduleMgr == nullptr)
		return;
	static AutoBuilder* autoBuilder = nullptr;
	if (autoBuilder == nullptr)
		autoBuilder = moduleMgr->getModule<AutoBuilder>();
	if (autoBuilder != nullptr)
		autoBuilder->renderSchematicBrowser();
}

void abCloseSchematicBrowser() {
	if (moduleMgr == nullptr)
		return;
	static AutoBuilder* autoBuilder = nullptr;
	if (autoBuilder == nullptr)
		autoBuilder = moduleMgr->getModule<AutoBuilder>();
	if (autoBuilder != nullptr)
		autoBuilder->closeSchematicBrowser();
}

void abBrowserWheel(bool up) {
	if (moduleMgr == nullptr)
		return;
	static AutoBuilder* autoBuilder = nullptr;
	if (autoBuilder == nullptr)
		autoBuilder = moduleMgr->getModule<AutoBuilder>();
	if (autoBuilder != nullptr)
		autoBuilder->browserWheel(up);
}

bool abSchematicBrowserOpen() {
	if (moduleMgr == nullptr)
		return false;
	static AutoBuilder* autoBuilder = nullptr;
	if (autoBuilder == nullptr)
		autoBuilder = moduleMgr->getModule<AutoBuilder>();
	return autoBuilder != nullptr && autoBuilder->isBrowserOpen();
}

void abBrowserClick(int key, bool down) {
	if (moduleMgr == nullptr)
		return;
	static AutoBuilder* autoBuilder = nullptr;
	if (autoBuilder == nullptr)
		autoBuilder = moduleMgr->getModule<AutoBuilder>();
	if (autoBuilder != nullptr)
		autoBuilder->browserClick(key, down);
}

static void abSplitSpaces(const std::string& text, std::vector<std::string>& out) {
	out.clear();
	size_t i = 0;
	while (i < text.size()) {
		while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r'))
			i++;
		size_t begin = i;
		while (i < text.size() && text[i] != ' ' && text[i] != '\t' && text[i] != '\r')
			i++;
		if (i > begin)
			out.push_back(text.substr(begin, i - begin));
	}
}

static bool abParseIntToken(const std::string& token, int& value) {
	if (token.empty())
		return false;
	char* end = nullptr;
	long parsed = strtol(token.c_str(), &end, 10);
	if (end == token.c_str() || *end != '\0')
		return false;
	value = static_cast<int>(parsed);
	return true;
}

__declspec(noinline) static int abSehFilter(void* exceptionInfo, const char* where) {
	PEXCEPTION_POINTERS info = reinterpret_cast<PEXCEPTION_POINTERS>(exceptionInfo);
	DWORD code = 0;
	void* address = nullptr;
	if (info != nullptr && info->ExceptionRecord != nullptr) {
		code = info->ExceptionRecord->ExceptionCode;
		address = info->ExceptionRecord->ExceptionAddress;
	}

	uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Minecraft.Windows.exe"));
	unsigned long long offset = reinterpret_cast<uintptr_t>(address) >= moduleBase
	                                ? (unsigned long long)(reinterpret_cast<uintptr_t>(address) - moduleBase)
	                                : 0ull;

	char msg[512];
	sprintf_s(msg, "SEH caught in %s: code=0x%08X addr=%p exeOffset=0x%llX lastStep=%s", where,
	          code, address, offset, g_abLastStep);
	abLog("%s", msg);
	return EXCEPTION_EXECUTE_HANDLER;
}

typedef bool(__fastcall* AbSenderFn)(void*, void*);

__declspec(noinline) static bool abCallSenderRaw(AbSenderFn fn, void* self, void* command, int* faulted) {
	*faulted = 0;
	__try {
		return fn(self, command);
	} __except (abSehFilter(GetExceptionInformation(), "native command sender")) {
		*faulted = 1;
		return false;
	}
}

static LONG NTAPI abVehHandler(PEXCEPTION_POINTERS info) {
	if (info == nullptr || info->ExceptionRecord == nullptr)
		return EXCEPTION_CONTINUE_SEARCH;

	DWORD code = info->ExceptionRecord->ExceptionCode;
	// Benign control-flow exceptions: C++ EH, debug prints, thread naming, breakpoints.
	if (code == 0xE06D7363 || code == 0x40010006 || code == 0x406D1388 || code == 0x80000003)
		return EXCEPTION_CONTINUE_SEARCH;

	if (InterlockedIncrement(&g_abVehCount) > 256)
		return EXCEPTION_CONTINUE_SEARCH;

	void* address = info->ExceptionRecord->ExceptionAddress;
	uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Minecraft.Windows.exe"));
	unsigned long long offset = reinterpret_cast<uintptr_t>(address) >= moduleBase
	                                ? (unsigned long long)(reinterpret_cast<uintptr_t>(address) - moduleBase)
	                                : 0ull;

	// RVA inside Horion.dll itself. This is what identifies the faulting
	// function; pair it with Horion.map from the same build.
	uintptr_t horionBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Horion.dll"));
	unsigned long long horionRva = (horionBase != 0 && reinterpret_cast<uintptr_t>(address) >= horionBase)
	                                   ? (unsigned long long)(reinterpret_cast<uintptr_t>(address) - horionBase)
	                                   : 0ull;

	char moduleName[MAX_PATH] = "unknown";
	HMODULE owner = nullptr;
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                       reinterpret_cast<LPCSTR>(address), &owner) && owner != nullptr) {
		char full[MAX_PATH] = {0};
		if (GetModuleFileNameA(owner, full, MAX_PATH) > 0) {
			const char* slash = strrchr(full, '\\');
			strncpy_s(moduleName, slash != nullptr ? slash + 1 : full, _TRUNCATE);
		}
	}

	abLogAlways("VEH code=0x%08X addr=%p module=%s exeOffset=0x%llX horionBase=%p horionRva=0x%llX lastStep=%s", code, address,
	      moduleName, offset, (void*)horionBase, horionRva, g_abLastStep);
	return EXCEPTION_CONTINUE_SEARCH;
}


AutoBuilder::AutoBuilder()
	: IModule(0, Category::WORLD, "Builds lines, cuboids and shapes with /fill and /setblock") {
	// Mode switch at the very top. It replaces the old "Sticky mode" checkbox:
	// Line builds lines/plates, Sticky selects two corners, Schematic handles
	// imported builds, Shapes builds cubes and spheres. Only the settings of the
	// active mode are drawn.
	static const char* buildModeLabels[] = {"Line", "Sticky", "Schematic", "Shapes"};
	registerModeSetting("Mode", &buildMode, buildModeLabels, 4, buildMode);
	registerSeparatorSetting("");

	auto lineMode = [this]() { return buildMode == 0; };
	auto stickyMode = [this]() { return buildMode == 1; };
	auto schematicMode = [this]() { return buildMode == 2; };
	auto shapesMode = [this]() { return buildMode == 3; };
	auto cubeShape = [this]() { return buildMode == 3 && shapeType == 0; };
	auto sphereShape = [this]() { return buildMode == 3 && shapeType == 1; };
	auto buildsBlocks = [this]() { return buildMode != 2; };

	// Common options stay above the mode-specific block, so their position does
	// not jump when another mode's settings are shown or hidden.
	registerBoolSetting("Chat messages", &chatMessages, chatMessages);
	registerBoolSetting("Ticking area", &useTickingArea, useTickingArea);
	registerBoolSetting("Probe far end", &probeFarEnd, probeFarEnd);
	registerSeparatorSetting("");
	registerIntSetting("Commands/tick", &commandsPerTick, commandsPerTick, 1, 100);

	// ------------------------------------------------------------------- Line
	registerTextSetting("Block length", &blockLengthText, blockLengthText)->visibleWhen = lineMode;
	registerIntSetting("Repeat", &repeat, repeat, 1, 1000)->visibleWhen = lineMode;
	registerTextSetting("Repeat text", &repeatText, repeatText)->visibleWhen = lineMode;
	registerIntSetting("Gap", &gap, gap, 0, 64)->visibleWhen = lineMode;
	registerBoolSetting("Lock direction", &lockDirection, lockDirection)->visibleWhen = lineMode;
	registerBoolSetting("Vertical direction", &verticalDirection, verticalDirection)->visibleWhen = lineMode;

	// ----------------------------------------------------------------- Sticky
	static const char* stickyTypeLabels[] = {"Solid", "Hollow", "Frame"};
	registerModeSetting("Sticky type", &stickyType, stickyTypeLabels, 3, stickyType)->visibleWhen = stickyMode;
	registerBoolSetting("Corner on face side", &stickyFaceOffset, stickyFaceOffset)->visibleWhen = stickyMode;
	registerBoolSetting("No block place", &noBlockPlace, noBlockPlace)->visibleWhen = stickyMode;

	// -------------------------------------------------------------- Schematic
	registerButtonSetting("Import schematic", &importSchematicButton)->visibleWhen = schematicMode;
	registerBoolSetting("Schematic optimize", &schematicOptimize, schematicOptimize)->visibleWhen = schematicMode;
	registerBoolSetting("Paste air", &schematicAir, schematicAir)->visibleWhen = schematicMode;
	registerBoolSetting("Paste water", &schematicWater, schematicWater)->visibleWhen = schematicMode;
	registerBoolSetting("Dry waterlogged", &schematicDryWaterlogged, schematicDryWaterlogged)->visibleWhen = schematicMode;
	registerBoolSetting("Paste lava", &schematicLava, schematicLava)->visibleWhen = schematicMode;
	registerBoolSetting("Paste void", &schematicVoid, schematicVoid)->visibleWhen = schematicMode;
	registerBoolSetting("Schematic at aim", &schematicAtCrosshair, schematicAtCrosshair)->visibleWhen = schematicMode;

	// Optional per-axis placement. Absolute ("120"), player-relative ("~") or
	// relative with an offset ("~-3"); each axis is independent.
	SettingEntry* coordX = registerTextSetting("X", &coordXText, coordXText);
	coordX->inlineLabel = true;
	coordX->visibleWhen = schematicMode;
	SettingEntry* coordY = registerTextSetting("Y", &coordYText, coordYText);
	coordY->inlineLabel = true;
	coordY->visibleWhen = schematicMode;
	SettingEntry* coordZ = registerTextSetting("Z", &coordZText, coordZText);
	coordZ->inlineLabel = true;
	coordZ->visibleWhen = schematicMode;

	registerTextSetting("Schematic path", &schematicPath, schematicPath)->visibleWhen = schematicMode;

	// ----------------------------------------------------------------- Shapes
	// Cube: length = +X, width = +Z, height = +Y. Hollow builds the six walls
	// only (interior untouched); Frame builds the twelve edges only. Sphere:
	// radius is a text field, Solid fills the volume, Hollow builds the shell.
	static const char* shapeLabels[] = {"Cube", "Sphere"};
	static const char* cubeTypeLabels[] = {"Solid", "Hollow", "Frame"};
	static const char* sphereTypeLabels[] = {"Solid", "Hollow"};
	registerModeSetting("Shape", &shapeType, shapeLabels, 2, shapeType)->visibleWhen = shapesMode;
	registerModeSetting("Cube type", &cubeType, cubeTypeLabels, 3, cubeType)->visibleWhen = cubeShape;
	registerTextSetting("Cube length", &cubeLengthText, cubeLengthText)->visibleWhen = cubeShape;
	registerTextSetting("Cube width", &cubeWidthText, cubeWidthText)->visibleWhen = cubeShape;
	registerTextSetting("Cube height", &cubeHeightText, cubeHeightText)->visibleWhen = cubeShape;
	registerTextSetting("Sphere radius", &sphereRadiusText, sphereRadiusText)->visibleWhen = sphereShape;
	registerModeSetting("Sphere type", &sphereType, sphereTypeLabels, 2, sphereType)->visibleWhen = sphereShape;
	static const char* squashAxisLabels[] = {"X", "Y", "Z"};
	static const char* squashAxis2Labels[] = {"None", "X", "Y", "Z"};
	registerIntSetting("Sphere squash %", &sphereSquash, sphereSquash, 0, 100)->visibleWhen = sphereShape;
	registerModeSetting("Squash axis", &sphereSquashAxis, squashAxisLabels, 3, sphereSquashAxis)->visibleWhen = sphereShape;
	registerModeSetting("Squash axis 2", &sphereSquashAxis2, squashAxis2Labels, 4, sphereSquashAxis2)->visibleWhen = sphereShape;

	// ----------------------------------------------------------- Block selection
	// Line, sticky and shapes place blocks; schematic takes ids from the file.
	registerTextSetting("Block id", &blockText, blockText)->visibleWhen = buildsBlocks;
	registerTextSetting("Block data / direction", &blockDataText, blockDataText)->visibleWhen = buildsBlocks;
	registerBoolSetting("Air when no block", &airWhenNoBlock, airWhenNoBlock)->visibleWhen = buildsBlocks;

	// ------------------------------------------------------------- Buffer / undo
	registerButtonSetting("Undo", &undoButton);
	registerButtonSetting("Redo", &redoButton);
	registerButtonSetting("Reset buffer", &resetBuffer);
	registerBoolSetting("Undo hotkeys", &undoHotkeys, undoHotkeys);

	// -------------------------------------------------------------------- Render
	registerBoolSetting("Render selection", &renderSelection, renderSelection);
	registerFloatSetting("Render alpha", &renderAlpha, renderAlpha, 0.05f, 1.0f);
}

AutoBuilder::~AutoBuilder() {
	if (g_abVehHandle != nullptr) {
		RemoveVectoredExceptionHandler(g_abVehHandle);
		g_abVehHandle = nullptr;
	}
}

const char* AutoBuilder::getModuleName() {
	return "AutoBuilder";
}

void AutoBuilder::chat(const char* fmt, ...) {
	if (fmt == nullptr)
		return;

	char buffer[1024];
	va_list args;
	va_start(args, fmt);
	vsprintf_s(buffer, sizeof(buffer), fmt, args);
	va_end(args);

	// Chat output is opt-in. Everything still goes to the log file so a build
	// can be diagnosed without spamming the in-game chat.
	abLog("CHAT %s", buffer);

	if (!chatMessages)
		return;

	C_GuiData* gui = g_Data.getGuiData();
	if (gui == nullptr)
		return;

	gui->displayClientMessageF("%s", buffer);
}

std::string AutoBuilder::trim(const std::string& text) const {
	size_t begin = text.find_first_not_of(" \t\r\n");
	if (begin == std::string::npos)
		return "";
	size_t end = text.find_last_not_of(" \t\r\n");
	return text.substr(begin, end - begin + 1);
}

std::string AutoBuilder::normalizeBlockId(std::string name) const {
	name = trim(name);
	if (name.empty())
		return "";

	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	// Block items expose their block as "item.wool", blocks as "tile.stone"
	// and some builds as "minecraft:stone". 1.16.40 command arguments take the
	// bare block id ("golden_rail", "sandstone"), so strip every wrapper.
	if (name.rfind("item.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("tile.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("minecraft:", 0) == 0)
		name = name.substr(10);

	if (name.empty())
		return "";

	// Multi-token input ("wool 1") is passed through as raw arguments.
	return name;
}

std::string AutoBuilder::posToString(const vec3_ti& pos) const {
	return std::to_string(pos.x) + " " + std::to_string(pos.y) + " " + std::to_string(pos.z);
}

// Parses a positive integer typed by the user. There is no gameplay limit:
// the only guard is a technical one so a typo cannot allocate gigabytes.
static int abParsePositive(const std::string& text, int fallback) {
	try {
		long long value = std::stoll(text);
		if (value < 1) value = 1;
		const long long cap = abCommandLimit();
		if (value > cap) value = cap;
		return static_cast<int>(value);
	} catch (...) {
		return fallback < 1 ? 1 : fallback;
	}
}

int AutoBuilder::effectiveRepeat() const {
	std::string text = trim(repeatText);
	int fallback = repeat;
	if (fallback < 1) fallback = 1;
	if (!text.empty())
		return abParsePositive(text, fallback);
	return fallback;
}

int AutoBuilder::effectiveBlockLength() const {
	std::string text = trim(blockLengthText);
	int fallback = blockLength;
	if (fallback < 1) fallback = 1;
	if (!text.empty())
		return abParsePositive(text, fallback);
	return fallback;
}

int AutoBuilder::lineLength() const {
	long long r = effectiveRepeat();
	long long bl = effectiveBlockLength();
	long long g = std::max(0, std::min(64, gap));
	long long total = r * bl + (r - 1) * g;
	if (total < 0) total = 0;
	const long long cap = abCommandLimit();
	if (total > cap) total = cap;
	return static_cast<int>(total);
}

std::string AutoBuilder::effectiveBlock() const {
	std::string custom = trim(blockText);
	if (!custom.empty()) {
		abStep("effectiveBlock custom='%s'", custom.c_str());
		return normalizeBlockId(custom);
	}

	auto lp = g_Data.getLocalPlayer();
	abStep("effectiveBlock lp=%p", (void*)lp);
	if (lp == nullptr)
		return "";

	auto stack = lp->getSelectedItem();
	abStep("effectiveBlock stack=%p", (void*)stack);
	if (stack == nullptr || !stack->isValid())
		return "";

	C_Item* item = stack->getItem();
	abStep("effectiveBlock item=%p", (void*)item);
	if (item == nullptr)
		return "";

	// Only real blocks have a placeable id. A tool, food or any other item is
	// not a block, so no id can be taken from it.
	if (!item->isBlock()) {
		abStep("effectiveBlock: held item is not a block");
		return "";
	}

	std::string name = item->tileName.getText();
	abStep("effectiveBlock tileName='%s'", name.c_str());
	if (name.empty()) {
		name = item->name.getText();
		abStep("effectiveBlock name='%s'", name.c_str());
		for (char& c : name) {
			if (c == ' ')
				c = '_';
		}
	}

	return normalizeBlockId(name);
}

// ItemStackBase::getAuxValue() in 1.16.40. The stack stores its own short aux
// value at 0x20; when an item instance is attached at 0x18 (and the stack aux
// is not the 0x7FFF sentinel) the effective value is the short at instance+0x8.
// This is what distinguishes planks, slabs, logs and wool variants: their
// tileName is generic ("planks"), so without the aux value every variant would
// be placed as data 0 (oak).
static int abItemStackAuxValue(C_ItemStack* stack) {
	if (stack == nullptr)
		return 0;

	const char* base = reinterpret_cast<const char*>(stack);
	uintptr_t instance = 0;
	uint16_t aux = 0;
	std::memcpy(&instance, base + 0x18, sizeof(instance));
	std::memcpy(&aux, base + 0x20, sizeof(aux));

	if (instance != 0 && aux != 0x7FFF) {
		uint16_t instanceAux = 0;
		std::memcpy(&instanceAux, reinterpret_cast<const char*>(instance) + 0x8, sizeof(instanceAux));
		return instanceAux;
	}
	return aux;
}

std::string AutoBuilder::blockWithData() const {
	std::string block = effectiveBlock();
	if (block.empty()) {
		if (!airWhenNoBlock)
			return "";
		// Same behaviour as ToolBox: nothing placeable in hand means the
		// operation removes blocks instead of placing them.
		abStep("blockWithData: no block id, using air");
		return "air";
	}

	// Air has no meaningful data value; never append one to it.
	if (block == "air")
		return block;

	// Optional data/direction. A numeric value ("1") matches the Bedrock data
	// value used by the schematic converter; a raw state list such as
	// ["facing_direction"=1] is passed through unchanged. If the block id
	// already contains a space, the user typed the data inline.
	std::string extra = trim(blockDataText);

	// With no explicit block id the held item decides the variant. Its data
	// value (planks/slabs/logs/wool/...) is not part of tileName, so it has to
	// be appended here or every variant would fall back to data 0 (oak).
	if ((extra.empty() || extra == "0") && trim(blockText).empty()) {
		auto lp = g_Data.getLocalPlayer();
		int heldAux = lp != nullptr ? abItemStackAuxValue(lp->getSelectedItem()) : 0;
		abStep("blockWithData heldAux=%d", heldAux);
		if (heldAux > 0 && heldAux < 0x7FFF)
			extra = std::to_string(heldAux);
	}

	if (!extra.empty() && block.find(' ') == std::string::npos)
		block += " " + extra;

	return block;
}

static vec3_ti abPlacementFromPointer(const PointingStruct* ptr) {
	vec3_ti pos = ptr->block;
	switch (ptr->blockSide) {
	case 0: pos.y -= 1; break;  // down
	case 1: pos.y += 1; break;  // up
	case 2: pos.z -= 1; break;  // north (-Z)
	case 3: pos.z += 1; break;  // south (+Z)
	case 4: pos.x -= 1; break;  // west (-X)
	case 5: pos.x += 1; break;  // east (+X)
	default: pos.y += 1; break;
	}
	return pos;
}

vec3_ti AutoBuilder::placementPosition() const {
	auto client = g_Data.getClientInstance();
	if (client == nullptr)
		return vec3_ti(0, 0, 0);

	PointingStruct* ptr = client->getPointerStruct();
	if (ptr == nullptr)
		return vec3_ti(0, 0, 0);

	return abPlacementFromPointer(ptr);
}

void AutoBuilder::captureRightClick() {
	// Called for every mouse press, before the vanilla game handles it. The
	// position is only used when a right-button press is confirmed in onTick,
	// so a left-click (block breaking) can never start a build.
	if (!GameData::canUseMoveKeys())
		return;
	if (abWinRtPickerActive() || isBrowserOpen())
		return;

	auto client = g_Data.getClientInstance();
	if (client == nullptr)
		return;

	PointingStruct* ptr = client->getPointerStruct();
	if (ptr == nullptr || ptr->block == vec3_ti(0, 0, 0))
		return;

	capturedStart = abPlacementFromPointer(ptr);
	capturedBlock = ptr->block;
	clickCaptured = true;
	abStep("captureRightClick block=%d,%d,%d start=%d,%d,%d", capturedBlock.x, capturedBlock.y,
	       capturedBlock.z, capturedStart.x, capturedStart.y, capturedStart.z);
}

vec3_ti AutoBuilder::axisFromView() const {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr)
		return vec3_ti(1, 0, 0);

	float pitch = lp->viewAngles.x * RAD_DEG;
	float yaw = lp->viewAngles.y * RAD_DEG;

	float dx = -sinf(yaw) * cosf(pitch);
	float dz = cosf(yaw) * cosf(pitch);

	// Vertical building is opt-in and only when the view is within 10 degrees of
	// straight up/down. Everything else snaps to a horizontal axis, so a normal
	// click never produces a tower or a shaft by accident.
	if (verticalDirection && fabsf(lp->viewAngles.x) >= 80.0f)
		return vec3_ti(0, lp->viewAngles.x > 0.f ? -1 : 1, 0);

	float ax = fabsf(dx);
	float az = fabsf(dz);

	if (ax >= az)
		return vec3_ti(dx >= 0.f ? 1 : -1, 0, 0);
	return vec3_ti(0, 0, dz >= 0.f ? 1 : -1);
}

vec3_ti AutoBuilder::currentDirection() const {
	if (lockDirection && lockCaptured)
		return lockedAxis;
	return axisFromView();
}

bool AutoBuilder::blockMatches(const vec3_ti& pos, const std::string& tile) const {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr || lp->region == nullptr) {
		abLog("probe miss %d,%d,%d: no local region", pos.x, pos.y, pos.z);
		return false;
	}

	C_Block* block = lp->region->getBlock(pos);
	if (block == nullptr || block->blockLegacy == nullptr) {
		abLog("probe miss %d,%d,%d: block unavailable", pos.x, pos.y, pos.z);
		return false;
	}

	C_BlockLegacy* legacy = *block->blockLegacy;
	if (legacy == nullptr) {
		abLog("probe miss %d,%d,%d: no legacy block", pos.x, pos.y, pos.z);
		return false;
	}

	std::string name = legacy->tileName.getText();
	std::string needle = tile;
	if (needle.empty())
		return false;

	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	if (name.rfind("tile.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("minecraft:", 0) == 0)
		name = name.substr(10);
	if (needle.rfind("minecraft:", 0) == 0)
		needle = needle.substr(10);

	const bool match = name == needle || name.find(needle) != std::string::npos;
	if (!match)
		abLog("probe miss %d,%d,%d: actual='%s' expected='%s'", pos.x, pos.y, pos.z,
		      name.c_str(), needle.c_str());
	return match;
}

// Exact air test. blockMatches() uses a substring match, so asking it for
// "air" would also accept "stairs". The temporary confirmation barrier must
// only ever be placed in a real air block, never on top of a player's build.
bool AutoBuilder::blockIsAir(const vec3_ti& pos) const {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr || lp->region == nullptr)
		return false;

	C_Block* block = lp->region->getBlock(pos);
	if (block == nullptr || block->blockLegacy == nullptr)
		return false;

	C_BlockLegacy* legacy = *block->blockLegacy;
	if (legacy == nullptr)
		return false;

	std::string name = legacy->tileName.getText();
	std::transform(name.begin(), name.end(), name.begin(),
	               [](unsigned char c) { return (char)std::tolower(c); });
	if (name.rfind("tile.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("minecraft:", 0) == 0)
		name = name.substr(10);
	return name == "air";
}

// The build volume is [minPos, maxPos] in block coordinates, so every block
// spans [pos, pos + 1]. Distance is separable per axis: the farthest point of
// the box is built from the axis endpoint that is farthest from the player.
bool AutoBuilder::isBuildNearPlayer(const vec3_ti& minPos, const vec3_ti& maxPos, bool sphereShape) const {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr || lp->getPos() == nullptr)
		return false;

	const vec3_t* p = lp->getPos();

	// A sphere's bounding-box corner lies outside the shape, so the AABB test
	// would wrongly treat a nearby sphere as distant. Its real farthest point is
	// center + the largest semi-axis; the voxel shape is contained in that ball.
	// A flattened sphere has different extents per axis, so take the largest of
	// the three half-extents instead of assuming the X one.
	if (sphereShape) {
		const float cx = (minPos.x + maxPos.x) * 0.5f;
		const float cy = (minPos.y + maxPos.y) * 0.5f;
		const float cz = (minPos.z + maxPos.z) * 0.5f;
		const float rx = (maxPos.x - minPos.x) * 0.5f;
		const float ry = (maxPos.y - minPos.y) * 0.5f;
		const float rz = (maxPos.z - minPos.z) * 0.5f;
		const float radius = std::max(rx, std::max(ry, rz));
		const float dx = p->x - cx;
		const float dy = p->y - cy;
		const float dz = p->z - cz;
		return std::sqrt(dx * dx + dy * dy + dz * dz) + radius <= NEAR_BUILD_RADIUS;
	}

	// The build volume is [minPos, maxPos] in block coordinates, so every block
	// spans [pos, pos + 1]. Distance is separable per axis: the farthest point of
	// the box is built from the axis endpoint that is farthest from the player.
	const float dx = std::max(std::fabs(p->x - (float)minPos.x),
	                          std::fabs(p->x - (float)(maxPos.x + 1)));
	const float dy = std::max(std::fabs(p->y - (float)minPos.y),
	                          std::fabs(p->y - (float)(maxPos.y + 1)));
	const float dz = std::max(std::fabs(p->z - (float)minPos.z),
	                          std::fabs(p->z - (float)(maxPos.z + 1)));

	return dx * dx + dy * dy + dz * dz <= NEAR_BUILD_RADIUS * NEAR_BUILD_RADIUS;
}

void AutoBuilder::enqueue(const std::string& command) {
	if (!command.empty())
		pendingCommands.push_back(command);
}

// ------------------------------------------------------- sender object lookup
// The native command entry point is ClientInstanceScreenModel::sendChatMessage:
//     bool ClientInstanceScreenModel::sendChatMessage(std::string* command)
// It is resolved by signature, never by a hardcoded RVA. The function only ever
// reads two fields of the object it is called on:
//     +0x18 -> network system (source of the command origin / request id)
//     +0x20 -> ClientInstance  (source of the command registry)
// Everything else it needs is reachable from those two objects, so a private
// buffer holding exactly those two pointers is a valid sender for it. That is
// also all the real model is: a thin holder for the pair.
//
// Both pointers are taken from the engine's own ScreenContext, the structure
// every screen receives in its render call and the one the engine feeds into
// make_shared<ClientInstanceScreenModel> (0x14074A690 -> 0x14069DF10):
//     ctx-0x08 -> screen vtable (ScreenContext is embedded at Screen+0x08)
//     ctx+0x08 -> ClientInstance
//     ctx+0x10 -> network system
// ScreenContext lives inside the play screen for the whole session, so the
// sender is available without opening chat and without scanning memory.
//
// Sources, in order of preference:
//   1. the exact model ChatScreenController uses, captured by the vanilla chat
//      hook (only after the first chat message);
//   2. the live ScreenContext handed to the render hook on every frame.
static void* g_abCommandSender = nullptr;  // real object, for logging only

alignas(16) static unsigned char g_abSenderBlock[0x80] = {0};  // private copy
static bool g_abSenderReady = false;
static void* g_abSenderNet = nullptr;
static void* g_abSenderClient = nullptr;
static void* g_abScreenContext = nullptr;  // last context seen by the render hook
static void* g_abContextTried = nullptr;   // context we already tried to adopt
static int g_abContextTries = 0;
static int g_abContextLogs = 0;
static int g_abRefusedCommands = 0;        // commands the dispatcher returned false for
static int g_abJobWaitTicks = 0;           // ticks spent without a usable sender

static bool abCanRead(const void* p) {
	if (p == nullptr)
		return false;

	MEMORY_BASIC_INFORMATION mbi;
	if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi))
		return false;
	if (mbi.State != MEM_COMMIT)
		return false;

	DWORD prot = mbi.Protect & 0xFF;
	if (prot == PAGE_NOACCESS || prot == PAGE_GUARD || prot == PAGE_EXECUTE)
		return false;
	return true;
}

static bool abCanReadRange(const void* p, size_t size) {
	if (size == 0)
		return abCanRead(p);
	if (!abCanRead(p))
		return false;
	return abCanRead(reinterpret_cast<const char*>(p) + size - 1);
}

static void abImageRange(uintptr_t* lo, uintptr_t* hi) {
	*lo = 0;
	*hi = 0;

	HMODULE module = GetModuleHandleA("Minecraft.Windows.exe");
	if (module == nullptr)
		return;

	auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE)
		return;

	auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(module) + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE)
		return;

	*lo = reinterpret_cast<uintptr_t>(module);
	*hi = *lo + nt->OptionalHeader.SizeOfImage;
}

static bool abInImage(const void* p) {
	static uintptr_t lo = 0;
	static uintptr_t hi = 0;
	if (lo == 0)
		abImageRange(&lo, &hi);

	uintptr_t value = reinterpret_cast<uintptr_t>(p);
	return lo != 0 && value >= lo && value < hi;
}

// A C++ object: readable and its first qword is a vtable inside the image.
static bool abHasVtable(const void* p) {
	if (!abCanReadRange(p, 8))
		return false;
	return abInImage(*reinterpret_cast<void* const*>(p));
}

// Store the two pointers as the active sender.
static void abUseSender(void* net, void* client, void* realObject, const char* source) {
	memset(g_abSenderBlock, 0, sizeof(g_abSenderBlock));
	*reinterpret_cast<void**>(g_abSenderBlock + 0x18) = net;
	*reinterpret_cast<void**>(g_abSenderBlock + 0x20) = client;
	g_abSenderNet = net;
	g_abSenderClient = client;
	g_abCommandSender = realObject;
	g_abSenderReady = true;
	abLog("sender ready from %s: object=%p net=%p client=%p", source, realObject, net, client);
}

// Diagnostic: where does the network object live inside ClientInstance? This
// proves the context really carried the engine's network object and not some
// look-alike. It only reads memory, it never calls into the game.
static void abLogNetHome(void* net, void* client) {
	for (size_t off = 0; off + 8 <= 0x1000; off += 8) {
		if (!abCanReadRange(reinterpret_cast<char*>(client) + off, 8))
			break;
		if (*reinterpret_cast<void**>(reinterpret_cast<char*>(client) + off) == net) {
			abLog("sender net == [ClientInstance+0x%X]", (unsigned)off);
			return;
		}
	}
	abLog("sender net is not a direct member of ClientInstance");
}

// Adopt a genuine ClientInstanceScreenModel (or any object carrying the same
// two fields).
static bool abAdoptModel(void* model) {
	void* client = reinterpret_cast<void*>(g_Data.getClientInstance());
	if (model == nullptr || client == nullptr || !abCanReadRange(model, 0x28))
		return false;

	void* modelClient = *reinterpret_cast<void**>(reinterpret_cast<char*>(model) + 0x20);
	void* modelNet = *reinterpret_cast<void**>(reinterpret_cast<char*>(model) + 0x18);
	if (modelClient != client || !abHasVtable(modelNet))
		return false;

	abUseSender(modelNet, client, model, "chat model");
	abLogNetHome(modelNet, client);
	return true;
}

// The network object the real chat model used lives directly in ClientInstance.
// The last run logged "sender net == [ClientInstance+0x98]" twice, so this is
// the engine's own network system and not a look-alike. Validate it before use:
// it must be a C++ object whose vtable actually has the method sendChatMessage
// calls (slot 0x188).
static void* abNetFromClient() {
	void* client = reinterpret_cast<void*>(g_Data.getClientInstance());
	if (client == nullptr || !abCanReadRange(reinterpret_cast<char*>(client) + 0x98, 8))
		return nullptr;

	void* net = *reinterpret_cast<void**>(reinterpret_cast<char*>(client) + 0x98);
	if (net == nullptr || !abHasVtable(net))
		return nullptr;

	void* vt = *reinterpret_cast<void**>(net);
	void* slot188 = reinterpret_cast<char*>(vt) + 0x188;
	if (!abCanReadRange(slot188, 8))
		return nullptr;
	if (!abInImage(*reinterpret_cast<void**>(slot188)))
		return nullptr;

	return net;
}

// Build the sender from a live ScreenContext.
//
// The engine stores the ClientInstance inside ScreenContext, and the network
// object right next to it. Rather than trusting one hardcoded field order we
// look for the exact ClientInstance pointer inside the structure and take the
// adjacent vtable-bearing pointer as the network object. An exact pointer match
// is unique, so this cannot pick a look-alike object, and it only reads memory.
static bool abAdoptContext(void* ctx) {
	void* client = reinterpret_cast<void*>(g_Data.getClientInstance());
	if (ctx == nullptr || client == nullptr || !abCanReadRange(ctx, 0x60))
		return false;

	// Preferred layout, confirmed against the ClientInstanceScreenModel factory:
	//   ctx+0x08 = ClientInstance, ctx+0x10 = network system.
	{
		void* ctxClient = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 0x08);
		void* ctxNet = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 0x10);
		if (ctxClient == client && abHasVtable(ctxNet)) {
			abUseSender(ctxNet, client, nullptr, "ScreenContext(+0x10)");
			abLogNetHome(ctxNet, client);
			return true;
		}
	}

	// Fallback: locate the ClientInstance inside the context and use the pointer
	// that follows it.
	for (size_t off = 0; off + 0x10 <= 0x60; off += 8) {
		if (*reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + off) != client)
			continue;
		void* net = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + off + 8);
		if (!abHasVtable(net))
			continue;
		abLog("context %p: client at +0x%X, net at +0x%X", ctx, (unsigned)off, (unsigned)(off + 8));
		abUseSender(net, client, nullptr, "ScreenContext(scan)");
		abLogNetHome(net, client);
		return true;
	}

	if (g_abContextLogs < 4) {
		g_abContextLogs++;
		abLog("context %p: no ClientInstance inside it (client=%p, [ctx]=%p [ctx+8]=%p [ctx+0x10]=%p)",
		      ctx, client,
		      abCanReadRange(ctx, 8) ? *reinterpret_cast<void**>(ctx) : nullptr,
		      abCanReadRange(reinterpret_cast<char*>(ctx) + 8, 8)
		          ? *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 8)
		          : nullptr,
		      abCanReadRange(reinterpret_cast<char*>(ctx) + 0x10, 8)
		          ? *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 0x10)
		          : nullptr);
	}
	return false;
}

// Called by Hooks::ChatScreenController_sendChatMessage with the exact object
// the game uses for '/'-prefixed input.
void abNotifyRealSender(void* sender) {
	if (sender == nullptr)
		return;
	if (g_abSenderReady && g_abCommandSender == sender)
		return;
	abAdoptModel(sender);
}

// Called by the render hooks with the live ScreenContext on every frame. It
// does real work only while the sender is still unknown, and at most a few
// times per distinct context, so it costs nothing during normal play.
void abNotifyScreenContext(void* ctx) {
	if (ctx == nullptr)
		return;

	g_abScreenContext = ctx;
	if (g_abSenderReady)
		return;

	if (g_abContextTried != ctx) {
		g_abContextTried = ctx;
		g_abContextTries = 0;
	}
	if (g_abContextTries >= 4)
		return;

	g_abContextTries++;
	abAdoptContext(ctx);
}

// Called once per tick while enabled. Keeps the cached sender tied to the
// current ClientInstance and re-adopts it after a world change.
static void abAdvanceSenderDiscovery(void* client) {
	if (client == nullptr)
		return;

	if (g_abSenderReady && g_abSenderClient != client) {
		abLog("ClientInstance changed, dropping cached sender");
		g_abSenderReady = false;
		g_abCommandSender = nullptr;
		g_abSenderNet = nullptr;
		g_abSenderClient = nullptr;
		g_abContextTried = nullptr;
		g_abContextTries = 0;
	}

	// Primary path, proven live on 1.16.40.02: the engine's own chat model
	// keeps [ClientInstance+0x98] in its network slot, and sendChatMessage
	// calls slot 0x188 on exactly that object. It is the game's MinecraftGame
	// instance, so no chat, screen or render context is needed.
	void* net = abNetFromClient();
	if (net != nullptr) {
		if (!g_abSenderReady || g_abSenderNet != net)
			abUseSender(net, client, nullptr, "[ClientInstance+0x98]");
		return;
	}

	if (g_abSenderReady)
		return;

	// Fallbacks, in case a build does not expose that member: a real chat model
	// or a ScreenContext, if either one shows up.
	if (g_abScreenContext == nullptr)
		return;

	if (g_abContextTried != g_abScreenContext) {
		g_abContextTried = g_abScreenContext;
		g_abContextTries = 0;
	}
	if (g_abContextTries >= 4)
		return;

	g_abContextTries++;
	abAdoptContext(g_abScreenContext);
}

bool AutoBuilder::sendCommand(const std::string& command) {
	if (command.empty())
		return true;

	if (senderDisabled)
		return false;

	auto client = g_Data.getClientInstance();
	if (client == nullptr)
		return false;

	// Vanilla Bedrock only executes text that arrives as a CommandRequestPacket.
	// A C_TextPacket containing "/fill ..." is treated as chat and never runs, so
	// call the game's own command request function instead. It is the same
	// function ChatScreenController::sendChatMessage uses for '/'-prefixed input.
	//   bool __fastcall(void* sender, std::string* command)
	typedef bool(__fastcall* SendCommandRequestFn)(void*, std::string*);
	static SendCommandRequestFn sendCommandRequest = nullptr;

	if (sendCommandRequest == nullptr) {
		uintptr_t addr = FindSignature("40 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E0 48 81 EC 20 01 00 00 48 C7 45 98 FE FF FF FF 48 89 9C 24 70 01 00 00");
		if (addr == 0) {
			abLog("sender signature not found");
			return false;
		}
		sendCommandRequest = reinterpret_cast<SendCommandRequestFn>(addr);
		uintptr_t exeBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Minecraft.Windows.exe"));
		abLog("command function resolved at %p (exeOffset=0x%llX)", (void*)addr,
		      (unsigned long long)(addr >= exeBase ? addr - exeBase : 0));
	}

	// The sender is discovered from onTick. Until it is known the command stays
	// queued: nothing is lost and no unvalidated pointer is ever called.
	if (!g_abSenderReady) {
		static int missing = 0;
		if (++missing % 200 == 1)
			abLog("sendCommand: sender not resolved yet, keeping commands queued");
		return false;
	}

	// Keep the log readable on very large builds.
	static int loggedCommands = 0;
	if (loggedCommands < 200) {
		abLog("CMD %s", command.c_str());
		loggedCommands++;
	} else if (loggedCommands == 200) {
		abLog("CMD ... (further commands omitted)");
		loggedCommands++;
	}

	// The game function takes a non-const string, so hand it a local copy.
	std::string text = command;
	AbSenderFn rawSender = reinterpret_cast<AbSenderFn>(sendCommandRequest);

	int faulted = 0;
	bool accepted = abCallSenderRaw(rawSender, g_abSenderBlock, &text, &faulted);
	if (faulted) {
		abLog("sender call faulted, invalidating cached sender");
		g_abSenderReady = false;
		g_abCommandSender = nullptr;
		g_abSenderNet = nullptr;
		g_abSenderClient = nullptr;
		g_abContextTried = nullptr;
		g_abContextTries = 0;
		return false;
	}

	// `false` here means either "refused" or "handed to the server as a
	// CommandRequestPacket"; the native function does not distinguish the two.
	// Remember it so the job can tell the player when nothing can be placed.
	if (!accepted) {
		g_abRefusedCommands++;
		if (g_abRefusedCommands <= 5)
			abLog("sender returned false for: %s", command.c_str());
	}

	return true;
}

void AutoBuilder::drainQueue() {
	if (senderDisabled) {
		if (!pendingCommands.empty()) {
			abLog("drainQueue: sender disabled, dropping %d command(s)", (int)pendingCommands.size());
			pendingCommands.clear();
		}
		return;
	}

	int limit = std::max(1, std::min(100, commandsPerTick));
	int sent = 0;
	while (!pendingCommands.empty() && sent < limit) {
		// Keep the command queued when the game is not ready yet (loading screen,
		// menu) so nothing is silently dropped.
		if (!sendCommand(pendingCommands.front())) {
			static int failedTicks = 0;
			if (++failedTicks % 100 == 1)
				abLog("drainQueue: send failed, keeping %d command(s)", (int)pendingCommands.size());
			break;
		}
		pendingCommands.pop_front();
		sent++;
	}
}

void AutoBuilder::addSetblock(const vec3_ti& pos, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward) {
	std::string coords = posToString(pos);
	forward->push_back("/setblock " + coords + " " + block);
	backward->push_back("/setblock " + coords + " air");
}

void AutoBuilder::addFill(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward) {
	vec3_ti lo(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
	vec3_ti hi(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));

	long long dx = (long long)hi.x - lo.x + 1;
	long long dy = (long long)hi.y - lo.y + 1;
	long long dz = (long long)hi.z - lo.z + 1;
	long long volume = dx * dy * dz;

	const long long fillLimit = abFillLimit();
	if (volume <= fillLimit) {
		std::string coords = posToString(lo) + " " + posToString(hi);
		forward->push_back("/fill " + coords + " " + block);
		backward->push_back("/fill " + coords + " air");
		return;
	}

	// The vanilla client rejects /fill above 32768 blocks. ModManager lifts that
	// check, so split only when the patch is not available on this build.
	if (dx >= dy && dx >= dz && dx > 1) {
		int mid = lo.x + (int)((dx - 1) / 2);
		addFill(vec3_ti(lo.x, lo.y, lo.z), vec3_ti(mid, hi.y, hi.z), block, forward, backward);
		addFill(vec3_ti(mid + 1, lo.y, lo.z), hi, block, forward, backward);
	} else if (dy >= dx && dy >= dz && dy > 1) {
		int mid = lo.y + (int)((dy - 1) / 2);
		addFill(vec3_ti(lo.x, lo.y, lo.z), vec3_ti(hi.x, mid, hi.z), block, forward, backward);
		addFill(vec3_ti(lo.x, mid + 1, lo.z), hi, block, forward, backward);
	} else if (dz > 1) {
		int mid = lo.z + (int)((dz - 1) / 2);
		addFill(vec3_ti(lo.x, lo.y, lo.z), vec3_ti(hi.x, hi.y, mid), block, forward, backward);
		addFill(vec3_ti(lo.x, lo.y, mid + 1), hi, block, forward, backward);
	} else {
		std::string coords = posToString(lo) + " " + posToString(hi);
		forward->push_back("/fill " + coords + " " + block);
		backward->push_back("/fill " + coords + " air");
	}
}

void AutoBuilder::addFillBox(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward) {
	addFill(a, b, block, forward, backward);
}

std::vector<std::string> AutoBuilder::makeTickingAreaCommands() {
	std::vector<std::string> commands;
	job.tickingAreaNames.clear();

	if (!useTickingArea || job.nearBuild)
		return commands;

	abStep("makeTickingAreaCommands min=%d,%d,%d max=%d,%d,%d", job.minPos.x, job.minPos.y,
	       job.minPos.z, job.maxPos.x, job.maxPos.y, job.maxPos.z);

	vec3_ti lo = job.minPos.sub(4, 4, 4);
	vec3_ti hi = job.maxPos.add(4, 4, 4);
	if (lo.y < 0) lo.y = 0;
	if (hi.y > 255) hi.y = 255;

	// With the /tickingarea patch active the game no longer enforces the
	// per-area size and area-count limits, so one area can cover the whole
	// build. Splitting it into 96-block cells would needlessly create dozens
	// of small areas and still leave the far end uncovered on long builds.
	if (ModManager::isTickingPatchActive()) {
		std::string name = "ab" + std::to_string(tickingAreaCounter++) + "_0";
		job.tickingAreaNames.push_back(name);
		// Ticking areas persist in the world across sessions, and the counter
		// starts at 0 every launch. Removing the name first prevents "name
		// already in use" from a stale area left behind by a cancelled build.
		commands.push_back("/tickingarea remove " + name);
		commands.push_back("/tickingarea add " + posToString(lo) + " " + posToString(hi) + " " + name);
		abStep("makeTickingAreaCommands patched single area commands=1");
		return commands;
	}

	long long dx = (long long)hi.x - lo.x + 1;
	long long dy = (long long)hi.y - lo.y + 1;
	long long dz = (long long)hi.z - lo.z + 1;

	// Split the longest axis into safe cells. The other axes are clamped around
	// the build centre, because Bedrock only allows a limited area size.
	int axis = 0;
	long long span = dx;
	if (dy > span) { axis = 1; span = dy; }
	if (dz > span) { axis = 2; span = dz; }

	auto clampAxis = [](int& a, int& b) {
		if (b - a + 1 > TICKING_CELL) {
			int center = (a + b) / 2;
			a = center - TICKING_CELL / 2;
			b = a + TICKING_CELL - 1;
		}
	};

	if (axis != 0) clampAxis(lo.x, hi.x);
	if (axis != 1) clampAxis(lo.y, hi.y);
	if (axis != 2) clampAxis(lo.z, hi.z);

	int cells = (int)((span + TICKING_CELL - 1) / TICKING_CELL);
	if (cells < 1) cells = 1;
	if (cells > MAX_TICKING_AREAS) cells = MAX_TICKING_AREAS;

	for (int i = 0; i < cells; i++) {
		vec3_ti a = lo;
		vec3_ti b = hi;

		if (axis == 0) {
			a.x = lo.x + i * TICKING_CELL;
			b.x = std::min(hi.x, a.x + TICKING_CELL - 1);
		} else if (axis == 1) {
			a.y = lo.y + i * TICKING_CELL;
			b.y = std::min(hi.y, a.y + TICKING_CELL - 1);
		} else {
			a.z = lo.z + i * TICKING_CELL;
			b.z = std::min(hi.z, a.z + TICKING_CELL - 1);
		}

		if (a.y < 0) a.y = 0;
		if (b.y > 255) b.y = 255;

		std::string name = "ab" + std::to_string(tickingAreaCounter++) + "_" + std::to_string(i);
		job.tickingAreaNames.push_back(name);
		// See the patched branch: free the name from a stale area first.
		commands.push_back("/tickingarea remove " + name);
		commands.push_back("/tickingarea add " + posToString(a) + " " + posToString(b) + " " + name);
	}

	abStep("makeTickingAreaCommands cells=%d commands=%d", cells, (int)commands.size());
	return commands;
}

void AutoBuilder::handleClick(C_GameMode* gm, const vec3_ti& start, const vec3_ti& block) {
	(void)gm;
	abStep("handleClick enter jobActive=%d sticky=%d anchor=%d start=%d,%d,%d block=%d,%d,%d", job.active ? 1 : 0,
	       isStickyMode() ? 1 : 0, hasAnchor ? 1 : 0, start.x, start.y, start.z, block.x, block.y, block.z);

	if (job.active) {
		chat("%s[AutoBuilder]%s A build is already in progress.", YELLOW, GRAY);
		return;
	}

	// Without a Block override the held item has to be a placeable block.
	// When "Air when no block" is on, a non-block item simply means air.
	if (trim(blockText).empty() && !airWhenNoBlock) {
		auto lp = g_Data.getLocalPlayer();
		abStep("handleClick lp=%p", (void*)lp);
		auto stack = lp != nullptr ? lp->getSelectedItem() : nullptr;
		abStep("handleClick stack=%p", (void*)stack);
		if (stack == nullptr || !stack->isValid()) {
			chat("%s[AutoBuilder]%s Hold a block or type a block id in the Block field.", RED, GRAY);
			return;
		}

		C_Item* item = stack->getItem();
		abStep("handleClick item=%p", (void*)item);
		if (item == nullptr) {
			chat("%s[AutoBuilder]%s Hold a block or type a block id in the Block field.", RED, GRAY);
			return;
		}

		bool isBlock = item->isBlock();
		abStep("handleClick isBlock=%d itemId=%u", isBlock ? 1 : 0, (unsigned)item->itemId);
		if (!isBlock) {
			chat("%s[AutoBuilder]%s Hold a block or type a block id in the Block field.", RED, GRAY);
			return;
		}
	}

	if (isShapesMode()) {
		beginShape(start);
	} else if (isStickyMode()) {
		// Default (off): corners are the clicked blocks themselves, like ToolBox.
		// With "Corner on face side" on, the face offset is used instead.
		vec3_ti corner = stickyFaceOffset ? start : block;
		if (!hasAnchor) {
			anchor = corner;
			hasAnchor = true;
			chat("%s[AutoBuilder]%s First corner set at %d %d %d. Right-click the opposite corner.", GREEN, GRAY, anchor.x, anchor.y, anchor.z);
			return;
		}

		vec3_ti a = anchor;
		hasAnchor = false;
		beginCuboid(a, corner);
	} else {
		beginLine(start);
	}
}

__declspec(noinline) void AutoBuilder::handleClickSafe(C_GameMode* gm, const vec3_ti& start, const vec3_ti& block) {
	__try {
		handleClick(gm, start, block);
	} __except (abSehFilter(GetExceptionInformation(), "AutoBuilder::handleClick")) {
		resetAfterCrash();
	}
}

__declspec(noinline) void AutoBuilder::resetAfterCrash() {
	abLogAlways("resetAfterCrash: hasAnchor=%d jobActive=%d pending=%d", hasAnchor ? 1 : 0,
	      job.active ? 1 : 0, (int)pendingCommands.size());
	hasAnchor = false;
	pendingCommands.clear();
	job = BuildJob();
	syncBuilderPatches();
	chat("%s[AutoBuilder]%s Click handler faulted; state reset. See autobuilder_log.txt", RED, GRAY);
}

void AutoBuilder::beginLine(const vec3_ti& start) {
	abStep("beginLine start=%d,%d,%d", start.x, start.y, start.z);
	std::string block = blockWithData();
	abStep("beginLine block='%s'", block.c_str());
	if (block.empty()) {
		chat("%s[AutoBuilder]%s No block selected.", RED, GRAY);
		return;
	}

	// Apply the /fill patch before addFill() decides between one big command
	// and the 32768-block split. If the patch did not really apply, the split
	// path is used instead of sending a command the game will reject.
	ModManager::setAutoBuilderFill(true);

	int r = effectiveRepeat();
	int bl = effectiveBlockLength();
	int g = std::max(0, std::min(64, gap));
	int total = lineLength();
	abStep("beginLine repeat=%d length=%d gap=%d total=%d", r, bl, g, total);
	if (total <= 0)
		return;

	vec3_ti axis = currentDirection();
	abStep("beginLine axis=%d,%d,%d", axis.x, axis.y, axis.z);

	std::vector<bool> occupied(total, false);
	for (int i = 0; i < r; i++) {
		long long base = (long long)i * (bl + g);
		if (base >= total)
			break;
		for (int j = 0; j < bl; j++) {
			long long index = base + j;
			if (index >= total)
				break;
			occupied[(size_t)index] = true;
		}
	}

	std::vector<std::string> forward;
	std::vector<std::string> backward;

	int index = 0;
	while (index < total) {
		if (!occupied[index]) {
			index++;
			continue;
		}

		int end = index;
		while (end + 1 < total && occupied[end + 1])
			end++;

		vec3_ti p1 = start.add(axis.x * index, axis.y * index, axis.z * index);
		vec3_ti p2 = start.add(axis.x * end, axis.y * end, axis.z * end);

		if (index == end)
			addSetblock(p1, block, &forward, &backward);
		else
			addFill(p1, p2, block, &forward, &backward);

		index = end + 1;
	}

	vec3_ti last = start.add(axis.x * (total - 1), axis.y * (total - 1), axis.z * (total - 1));
	vec3_ti minPos(std::min(start.x, last.x), std::min(start.y, last.y), std::min(start.z, last.z));
	vec3_ti maxPos(std::max(start.x, last.x), std::max(start.y, last.y), std::max(start.z, last.z));

	vec3_ti probePos = maxPos.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = maxPos.add(1, 0, 0);

	abStep("beginLine commands forward=%d backward=%d", (int)forward.size(), (int)backward.size());
	beginJob(std::move(forward), std::move(backward), minPos, maxPos, probePos, "structure_void", block != "air");
}

void AutoBuilder::beginCuboid(const vec3_ti& a, const vec3_ti& b) {
	abStep("beginCuboid a=%d,%d,%d b=%d,%d,%d", a.x, a.y, a.z, b.x, b.y, b.z);
	std::string block = blockWithData();
	abStep("beginCuboid block='%s'", block.c_str());
	if (block.empty()) {
		chat("%s[AutoBuilder]%s No block selected.", RED, GRAY);
		return;
	}

	// See beginLine(): apply the patch before the fill limit is queried.
	ModManager::setAutoBuilderFill(true);

	vec3_ti lo(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
	vec3_ti hi(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));

	std::vector<std::string> forward;
	std::vector<std::string> backward;
	addBoxShape(lo, hi, stickyType, block, &forward, &backward);
	abStep("beginCuboid lo=%d,%d,%d hi=%d,%d,%d forward=%d", lo.x, lo.y, lo.z, hi.x, hi.y,
	       hi.z, (int)forward.size());

	vec3_ti probePos = hi.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = hi.add(1, 0, 0);

	beginJob(std::move(forward), std::move(backward), lo, hi, probePos, "structure_void", block != "air");
}

int AutoBuilder::shapeSphereRadius() const {
	std::string text = trim(sphereRadiusText);
	int radius = 8;
	if (!text.empty()) {
		try {
			long long value = std::stoll(text);
			if (value < 1)
				value = 1;
			if (value > MAX_SPHERE_RADIUS)
				value = MAX_SPHERE_RADIUS;
			radius = static_cast<int>(value);
		} catch (...) {
			radius = 8;
		}
	}
	return radius;
}

// Cube dimensions are typed as text. Invalid or empty input falls back to 8 so a
// typo never produces a zero-size or absurd build; valid input is clamped.
void AutoBuilder::shapeCubeDims(int& length, int& width, int& height) const {
	auto parse = [this](const std::string& text) {
		const std::string t = trim(text);
		int value = 8;
		if (!t.empty()) {
			try {
				long long v = std::stoll(t);
				if (v < 1)
					v = 1;
				if (v > MAX_SHAPE_DIM)
					v = MAX_SHAPE_DIM;
				value = static_cast<int>(v);
			} catch (...) {
				value = 8;
			}
		}
		return value;
	};

	length = parse(cubeLengthText);
	width = parse(cubeWidthText);
	height = parse(cubeHeightText);
}

// Integer semi-axes of the (possibly flattened) sphere. The flattened axis is
// shortened by sphereSquash percent; the other two stay at the radius. A squash
// of 100 makes that axis zero, so the shape collapses into a flat disc.
void AutoBuilder::sphereSemiAxes(int& sx, int& sy, int& sz) const {
	const int radius = shapeSphereRadius();
	sx = sy = sz = radius;

	int squash = sphereSquash;
	if (squash < 0)
		squash = 0;
	if (squash > 100)
		squash = 100;

	if (squash > 0) {
		const double scale = 1.0 - (double)squash / 100.0;
		const int scaled = (int)std::lround((double)radius * scale);

		// At most two axes are flattened. The second selector uses 0 = none and
		// 1..3 = X/Y/Z; picking the same axis twice is treated as a single axis.
		bool flatten[3] = {false, false, false};
		const int primary = (sphereSquashAxis >= 0 && sphereSquashAxis <= 2) ? sphereSquashAxis : 1;
		flatten[primary] = true;
		if (sphereSquashAxis2 > 0) {
			const int secondary = sphereSquashAxis2 - 1;
			if (secondary >= 0 && secondary <= 2 && secondary != primary)
				flatten[secondary] = true;
		}

		if (flatten[0]) sx = scaled;
		if (flatten[1]) sy = scaled;
		if (flatten[2]) sz = scaled;
	}

	if (sx < 0) sx = 0;
	if (sy < 0) sy = 0;
	if (sz < 0) sz = 0;
}

// Bounding box of the shape that beginShape() would build. Used by the preview
// and to give the job its min/max (near-build check, ticking area, undo).
bool AutoBuilder::shapeBounds(const vec3_ti& origin, vec3_ti& lo, vec3_ti& hi) const {
	lo = origin;
	if (shapeType == 1) {
		int sx, sy, sz;
		sphereSemiAxes(sx, sy, sz);
		hi = origin.add(2 * sx, 2 * sy, 2 * sz);
	} else {
		int length, width, height;
		shapeCubeDims(length, width, height);
		hi = origin.add(length - 1, height - 1, width - 1);
	}
	return true;
}

void AutoBuilder::addBoxShape(const vec3_ti& lo, const vec3_ti& hi, int type, const std::string& block,
                              std::vector<std::string>* forward,
                              std::vector<std::string>* backward) {
	const int x0 = lo.x;
	const int y0 = lo.y;
	const int z0 = lo.z;
	const int x1 = hi.x;
	const int y1 = hi.y;
	const int z1 = hi.z;

	const int dx = x1 - x0 + 1;
	const int dy = y1 - y0 + 1;
	const int dz = z1 - z0 + 1;

	// A hollow box needs at least one empty cell inside on every axis, which
	// requires each side to be at least three blocks. Otherwise the walls would
	// fill the whole box anyway, so fall back to a solid fill.
	if (type == 1 && (dx < 3 || dy < 3 || dz < 3))
		type = 0;

	if (type == 0) {
		addFill(lo, hi, block, forward, backward);
		return;
	}

	if (type == 1) {
		// Hollow: six one-block-thick walls. The interior is never touched, so
		// an existing build inside the box survives.
		addFill(vec3_ti(x0, y0, z0), vec3_ti(x1, y0, z1), block, forward, backward); // bottom
		addFill(vec3_ti(x0, y1, z0), vec3_ti(x1, y1, z1), block, forward, backward); // top
		addFill(vec3_ti(x0, y0, z0), vec3_ti(x0, y1, z1), block, forward, backward); // west
		addFill(vec3_ti(x1, y0, z0), vec3_ti(x1, y1, z1), block, forward, backward); // east
		addFill(vec3_ti(x0, y0, z0), vec3_ti(x1, y1, z0), block, forward, backward); // north
		addFill(vec3_ti(x0, y0, z1), vec3_ti(x1, y1, z1), block, forward, backward); // south
		return;
	}

	// Frame: the twelve edges of the box.
	addFill(vec3_ti(x0, y0, z0), vec3_ti(x1, y0, z0), block, forward, backward);
	addFill(vec3_ti(x0, y0, z1), vec3_ti(x1, y0, z1), block, forward, backward);
	addFill(vec3_ti(x0, y1, z0), vec3_ti(x1, y1, z0), block, forward, backward);
	addFill(vec3_ti(x0, y1, z1), vec3_ti(x1, y1, z1), block, forward, backward);
	addFill(vec3_ti(x0, y0, z0), vec3_ti(x0, y0, z1), block, forward, backward);
	addFill(vec3_ti(x1, y0, z0), vec3_ti(x1, y0, z1), block, forward, backward);
	addFill(vec3_ti(x0, y1, z0), vec3_ti(x0, y1, z1), block, forward, backward);
	addFill(vec3_ti(x1, y1, z0), vec3_ti(x1, y1, z1), block, forward, backward);
	addFill(vec3_ti(x0, y0, z0), vec3_ti(x0, y1, z0), block, forward, backward);
	addFill(vec3_ti(x1, y0, z0), vec3_ti(x1, y1, z0), block, forward, backward);
	addFill(vec3_ti(x0, y0, z1), vec3_ti(x0, y1, z1), block, forward, backward);
	addFill(vec3_ti(x1, y0, z1), vec3_ti(x1, y1, z1), block, forward, backward);
}

void AutoBuilder::addCubeShape(const vec3_ti& origin, const std::string& block,
                               std::vector<std::string>* forward,
                               std::vector<std::string>* backward) {
	int length, width, height;
	shapeCubeDims(length, width, height);

	const vec3_ti lo(origin.x, origin.y, origin.z);
	const vec3_ti hi(origin.x + length - 1, origin.y + height - 1, origin.z + width - 1);
	addBoxShape(lo, hi, cubeType, block, forward, backward);
}

void AutoBuilder::addSphereShape(const vec3_ti& origin, const std::string& block,
                                 std::vector<std::string>* forward,
                                 std::vector<std::string>* backward) {
	int sx, sy, sz;
	sphereSemiAxes(sx, sy, sz);

	// The shape is anchored at the click: its lowest block along every axis is
	// at origin, so a 100% flatten along Y becomes a circle on the clicked level
	// instead of a disc floating above it.
	const int cx = origin.x + sx;
	const int cy = origin.y + sy;
	const int cz = origin.z + sz;

	// Inner semi-axes describe a one-block inset, used for the hollow shell.
	const int ix = sx > 1 ? sx - 1 : 0;
	const int iy = sy > 1 ? sy - 1 : 0;
	const int iz = sz > 1 ? sz - 1 : 0;

	const bool hollow = (sphereType == 1);

	// Normalised distance along an axis. A zero semi-axis admits only offset 0;
	// any other offset returns 2, which forces the ellipsoid test to fail.
	auto normTerm = [](int d, int s) -> double {
		if (s == 0)
			return d == 0 ? 0.0 : 2.0;
		return (double)d / (double)s;
	};

	// One /fill per row along X. Solid fills the whole row; hollow fills the two
	// shell segments and leaves the inner void untouched, so an existing build
	// inside the shape survives. At squash 100 the flattened axis has zero
	// extent and the rows form a flat disc (a ring when hollow).
	for (int dy = -sy; dy <= sy; dy++) {
		const double ny = normTerm(dy, sy);
		for (int dz = -sz; dz <= sz; dz++) {
			const double nz = normTerm(dz, sz);
			double remOuter = 1.0 - ny * ny - nz * nz;
			if (remOuter < -1e-9)
				continue;
			if (remOuter < 0.0)
				remOuter = 0.0;

			const int xo = (int)std::floor((double)sx * std::sqrt(remOuter));
			const int y = cy + dy;
			const int z = cz + dz;

			if (!hollow) {
				addFill(vec3_ti(cx - xo, y, z), vec3_ti(cx + xo, y, z), block, forward, backward);
				continue;
			}

			const double iny = normTerm(dy, iy);
			const double inz = normTerm(dz, iz);
			double remInner = 1.0 - iny * iny - inz * inz;
			if (remInner < -1e-9) {
				// This row lies outside the inner void, so the shell is solid.
				addFill(vec3_ti(cx - xo, y, z), vec3_ti(cx + xo, y, z), block, forward, backward);
				continue;
			}
			if (remInner < 0.0)
				remInner = 0.0;

			const int xi = (int)std::floor((double)ix * std::sqrt(remInner));
			if (xi >= xo)
				continue;

			const int leftEnd = cx - xi - 1;
			const int rightStart = cx + xi + 1;
			if (leftEnd >= cx - xo)
				addFill(vec3_ti(cx - xo, y, z), vec3_ti(leftEnd, y, z), block, forward, backward);
			if (rightStart <= cx + xo)
				addFill(vec3_ti(rightStart, y, z), vec3_ti(cx + xo, y, z), block, forward, backward);
		}
	}
}

void AutoBuilder::beginShape(const vec3_ti& origin) {
	abStep("beginShape origin=%d,%d,%d shape=%d cubeType=%d sphereType=%d", origin.x, origin.y,
	       origin.z, shapeType, cubeType, sphereType);

	std::string block = blockWithData();
	if (block.empty()) {
		chat("%s[AutoBuilder]%s No block selected.", RED, GRAY);
		return;
	}

	// See beginLine(): apply the patch before addFill() decides between one big
	// command and the 32768-block split.
	ModManager::setAutoBuilderFill(true);

	std::vector<std::string> forward;
	std::vector<std::string> backward;
	if (shapeType == 1)
		addSphereShape(origin, block, &forward, &backward);
	else
		addCubeShape(origin, block, &forward, &backward);

	vec3_ti lo = origin;
	vec3_ti hi = origin;
	shapeBounds(origin, lo, hi);

	if (forward.empty()) {
		chat("%s[AutoBuilder]%s Shape produced no commands.", YELLOW, GRAY);
		return;
	}

	const int commandLimit = abCommandLimit();
	if ((int)forward.size() > commandLimit) {
		chat("%s[AutoBuilder]%s Shape needs %d commands (limit %d).", RED, GRAY,
		     (int)forward.size(), commandLimit);
		return;
	}

	vec3_ti probePos = hi.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = hi.add(1, 0, 0);

	abStep("beginShape commands forward=%d backward=%d lo=%d,%d,%d hi=%d,%d,%d",
	       (int)forward.size(), (int)backward.size(), lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
	beginJob(std::move(forward), std::move(backward), lo, hi, probePos, "structure_void",
	         block != "air", true, false, false, shapeType == 1);
}

// Parses one optional per-axis placement override. "120" is absolute, "~"
// follows the base value and "~N" is an offset from it (N may be negative).
// Empty or invalid text keeps the base value untouched.
static bool abParseAxisOverride(const std::string& text, int base, int& out) {
	size_t begin = text.find_first_not_of(" \t\r\n");
	if (begin == std::string::npos)
		return false;
	size_t end = text.find_last_not_of(" \t\r\n");
	const std::string token = text.substr(begin, end - begin + 1);

	bool relative = false;
	std::string number = token;
	if (!number.empty() && (number[0] == '~' || number[0] == '^')) {
		relative = true;
		number.erase(0, 1);
	}
	if (number.empty()) {
		if (!relative)
			return false;
		out = base;
		return true;
	}

	char* parseEnd = nullptr;
	long parsed = strtol(number.c_str(), &parseEnd, 10);
	if (parseEnd == number.c_str() || *parseEnd != '\0')
		return false;

	out = relative ? base + (int)parsed : (int)parsed;
	return true;
}

vec3_ti AutoBuilder::schematicOrigin() const {
	vec3_ti base(0, 0, 0);
	bool haveBase = false;

	if (schematicAtCrosshair) {
		vec3_ti aimed = placementPosition();
		if (!(aimed == vec3_ti(0, 0, 0))) {
			base = aimed;
			haveBase = true;
		}
	}

	if (!haveBase) {
		auto lp = g_Data.getLocalPlayer();
		if (lp != nullptr) {
			vec3_t* pos = lp->getPos();
			if (pos != nullptr) {
				// The schematic's local layer 0 is the bottom of the build. The
				// game reports the player's feet, which is already one block above
				// the block the player stands on; drop one block so the bottom
				// layer starts where the player actually stands.
				base = vec3_ti((int)floorf(pos->x), (int)floorf(pos->y) - 1, (int)floorf(pos->z));
				haveBase = true;
			}
		}
	}

	// Each axis is independent: X and Z can be absolute while Y follows the
	// player (or any other mix the user types).
	int x = base.x, y = base.y, z = base.z;
	abParseAxisOverride(coordXText, base.x, x);
	abParseAxisOverride(coordYText, base.y, y);
	abParseAxisOverride(coordZText, base.z, z);
	return vec3_ti(x, y, z);
}

// Read one .schematic, convert it with the bundled SchematicToCommands library
// and queue the resulting command list. Coordinates are absolute so the build
// does not shift if the player moves while it is being sent.
bool AutoBuilder::importSchematicFile(const std::wstring& path) {
	abInitLogPath();

	// Apply the patch before convertSchematic() emits /fill commands.
	ModManager::setAutoBuilderFill(true);

	vec3_ti origin = schematicOrigin();
	std::vector<std::string> forward;
	std::vector<std::string> backward;
	vec3_ti minPos(0, 0, 0);
	vec3_ti maxPos(0, 0, 0);
	bool haveBounds = false;
	int dimX = 0;
	int dimY = 0;
	int dimZ = 0;
	int unmapped = 0;
	int skipped = 0;

	try {
		Schematic schematic = readSchematicFile(path);
		dimX = schematic.width;
		dimY = schematic.height;
		dimZ = schematic.length;

		ConvertOptions options;
		options.relative = false;
		options.originX = origin.x;
		options.originY = origin.y;
		options.originZ = origin.z;
		options.optimize = schematicOptimize;
		options.includeAir = schematicAir;
		options.includeWater = schematicWater;
		options.dryWaterlogged = schematicDryWaterlogged;
		options.includeLava = schematicLava;
		options.includeStructureVoid = schematicVoid;
		options.leadingSlash = true;

		ConvertResult result = convertSchematic(schematic, options);
		unmapped = result.skippedUnmapped;
		abLog("import: %S dims=%dx%dx%d placed=%d commands=%d unmapped=%d", path.c_str(), dimX,
		      dimY, dimZ, result.placed, result.commands, unmapped);

		auto include = [&](const vec3_ti& point) {
			if (!haveBounds) {
				minPos = point;
				maxPos = point;
				haveBounds = true;
				return;
			}
			minPos.x = std::min(minPos.x, point.x);
			minPos.y = std::min(minPos.y, point.y);
			minPos.z = std::min(minPos.z, point.z);
			maxPos.x = std::max(maxPos.x, point.x);
			maxPos.y = std::max(maxPos.y, point.y);
			maxPos.z = std::max(maxPos.z, point.z);
		};

		std::vector<std::string> tokens;
		size_t offset = 0;
		while (offset < result.text.size()) {
			size_t end = result.text.find('\n', offset);
			std::string line = result.text.substr(
			    offset, end == std::string::npos ? std::string::npos : end - offset);
			offset = end == std::string::npos ? result.text.size() : end + 1;

			abSplitSpaces(line, tokens);
			if (tokens.empty())
				continue;

			std::string command = tokens[0];
			if (!command.empty() && command[0] == '/')
				command.erase(0, 1);

			bool isFill = command == "fill";
			bool isSetblock = command == "setblock";
			if (!isFill && !isSetblock) {
				skipped++;
				continue;
			}

			size_t coords = isFill ? 6 : 3;
			if (tokens.size() < coords + 2) {
				skipped++;
				continue;
			}

			vec3_ti a;
			vec3_ti b;
			if (!abParseIntToken(tokens[1], a.x) || !abParseIntToken(tokens[2], a.y) ||
			    !abParseIntToken(tokens[3], a.z)) {
				skipped++;
				continue;
			}
			b = a;
			if (isFill && (!abParseIntToken(tokens[4], b.x) || !abParseIntToken(tokens[5], b.y) ||
			               !abParseIntToken(tokens[6], b.z))) {
				skipped++;
				continue;
			}

			std::string block = tokens[coords + 1];
			for (size_t i = coords + 2; i < tokens.size(); i++) {
				block += ' ';
				block += tokens[i];
			}
			if (block.empty()) {
				skipped++;
				continue;
			}

			include(a);
			include(b);
			if (isFill)
				addFill(a, b, block, &forward, &backward);
			else
				addSetblock(a, block, &forward, &backward);
		}
	} catch (const std::exception& e) {
		abLog("import failed: %s", e.what());
		chat("%s[AutoBuilder]%s Import failed: %s", RED, GRAY, e.what());
		return false;
	} catch (...) {
		abLog("import failed: unknown error");
		chat("%s[AutoBuilder]%s Import failed (unknown error). See autobuilder_log.txt", RED, GRAY);
		return false;
	}

	if (forward.empty()) {
		chat("%s[AutoBuilder]%s Schematic produced no commands.", YELLOW, GRAY);
		return false;
	}

	const int commandLimit = abCommandLimit();
	if (forward.size() > (size_t)commandLimit) {
		chat("%s[AutoBuilder]%s Schematic needs %d commands (limit %d).", RED, GRAY,
		     (int)forward.size(), commandLimit);
		return false;
	}

	abLog("import: queued %d commands, skipped=%d, origin=%d,%d,%d, bounds=%d,%d,%d..%d,%d,%d",
	      (int)forward.size(), skipped, origin.x, origin.y, origin.z, minPos.x, minPos.y, minPos.z,
	      maxPos.x, maxPos.y, maxPos.z);

	chat("%s[AutoBuilder]%s Imported %dx%dx%d: %d command(s) from %S", GREEN, GRAY, dimX, dimY,
	     dimZ, (int)forward.size(), path.c_str());
	chat("%s[AutoBuilder]%s Origin: %d %d %d. Unknown block IDs skipped: %d.", GRAY, WHITE,
	     origin.x, origin.y, origin.z, unmapped);

	vec3_ti probePos = maxPos.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = maxPos.add(1, 0, 0);

	beginJob(std::move(forward), std::move(backward), minPos, maxPos, probePos, "structure_void",
	         true);

	return true;
}

// Pick a .schematic (system file dialog, then the local fallback folder) and
// queue the build. The game can run inside an AppContainer, so a picked path
// is probed before the file is actually opened.
void AutoBuilder::importSchematic() {
	abInitLogPath();
	abLog("import: press (build %s %s)", __DATE__, __TIME__);

	// The import gesture is not a build gesture.
	clickCaptured = false;
	rightHeld = false;

	if (job.active) {
		abLog("import: rejected, a build is already running");
		chat("%s[AutoBuilder]%s A build is already in progress.", YELLOW, GRAY);
		return;
	}

	if (abWinRtPickerActive()) {
		chat("%s[AutoBuilder]%s The file picker is already open.", YELLOW, GRAY);
		return;
	}

	// 1) Explicit path from the "Schematic path" text setting. Only paths the
	//    AppContainer can actually read work here; if it cannot, continue with
	//    the broker picker instead of failing outright.
	std::string typed = trim(schematicPath);
	if (!typed.empty()) {
		std::wstring path = abUtf8ToWide(typed);
		abLog("import: explicit path %S", path.c_str());
		if (abCanOpenFile(path)) {
			size_t slash = path.find_last_of(L"\\/");
			if (slash != std::wstring::npos && slash > 0)
				abRememberSchematicFolder(path.substr(0, slash));
			if (!isEnabled()) {
				abLog("import: module disabled, enabling it for the build");
				toggle();
			}
			importSchematicFile(path);
			return;
		}
		abLog("import: explicit path is not readable (error=%lu), using the picker",
		      (unsigned long)GetLastError());
	}

	// 2) WinRT FileOpenPicker. This is the same broker the vanilla skin picker
	//    uses, so it can reach folders outside the UWP package. It is the only
	//    import UI; the SettingsIdentifier set above makes it reopen in the last
	//    folder the user picked from.
	abLog("import: starting the system file picker");
	if (abStartWinRtPicker()) {
		chat("%s[AutoBuilder]%s Pick a .schematic in the system window.", GRAY, WHITE);
		return;
	}

	// The in-game browser below is kept as a development fallback only. It is
	// intentionally not exposed in the UI and not opened automatically.
	abLog("import: system picker could not start");
	chat("%s[AutoBuilder]%s Could not open the system file picker.", RED, GRAY);
	return;

	/*
	{
		std::lock_guard<std::mutex> lock(browserMutex);
		abLog("import: opening the file browser");
		openSchematicBrowserLocked();
	}
	chat("%s[AutoBuilder]%s Select a .schematic in the file browser.", GRAY, WHITE);
	*/
}

// One-shot button handler. Called from the tick and render hooks so pressing
// Import works even while the module is disabled or the ClickGui is open.
void AutoBuilder::processImportRequest() {
	// File reads and job setup must run on the same thread as onTick. When the
	// render hook is on a different thread, leave the request for the next tick.
	if (g_abGameThreadId != 0 && GetCurrentThreadId() != g_abGameThreadId)
		return;

	if (importSchematicButton) {
		importSchematicButton = false;
		importSchematicSafe();
	}

	// Poll the system picker on every tick. It runs asynchronously and survives
	// the ClickGui being closed.
	if (abWinRtPickerActive()) {
		std::wstring picked;
		std::string reason;
		AbPickerPoll result = abPollWinRtPicker(picked, reason);

		if (result == AbPickerPoll::Completed) {
			abLog("import: picker completed %S", picked.c_str());
			if (job.active) {
				abLog("import: rejected, a build is already running");
				chat("%s[AutoBuilder]%s A build is already in progress.", YELLOW, GRAY);
			} else {
				if (!isEnabled()) {
					abLog("import: module disabled, enabling it for the build");
					toggle();
				}
				clickCaptured = false;
				rightHeld = false;
				importSchematicFile(picked);
			}
		} else if (result == AbPickerPoll::Cancelled) {
			abLog("import: picker cancelled");
			chat("%s[AutoBuilder]%s Schematic import cancelled.", GRAY, WHITE);
		} else if (result == AbPickerPoll::Failed) {
			abLog("import: picker failed: %s", reason.c_str());
			chat("%s[AutoBuilder]%s File picker failed (%s).", RED, GRAY, reason.c_str());

			// Development fallback: the in-game browser is kept compiled but is
			// no longer opened automatically or exposed in the UI.
			// std::lock_guard<std::mutex> lock(browserMutex);
			// openSchematicBrowserLocked();
		}
	}

	// A file selected in the browser is imported on a later call, when the
	// browser has already closed. This runs every tick, not only on press.
	processSchematicBrowser();
}

void abMarkGameThread() {
	g_abGameThreadId = GetCurrentThreadId();
}

void abProcessPendingImport() {
	if (moduleMgr == nullptr)
		return;

	// The import button is a one-shot and is reset in onLoadConfig, so it is
	// safe to service it even while the ClickGui is open (which is exactly when
	// the user presses it).
	static AutoBuilder* autoBuilder = nullptr;
	if (autoBuilder == nullptr)
		autoBuilder = moduleMgr->getModule<AutoBuilder>();
	if (autoBuilder == nullptr)
		return;

	autoBuilder->processImportRequest();
}

// One-shot settings (Undo, Redo, Reset buffer, Import schematic) must never be
// restored from a previous session: the config stores them as plain booleans.
void AutoBuilder::onLoadConfig(void* conf) {
	IModule::onLoadConfig(conf);
	importSchematicButton = false;
	undoButton = false;
	redoButton = false;
	resetBuffer = false;
}

__declspec(noinline) void AutoBuilder::importSchematicSafe() {
	__try {
		importSchematic();
	} __except (abSehFilter(GetExceptionInformation(), "AutoBuilder::importSchematic")) {
		chat("%s[AutoBuilder]%s Import faulted. See autobuilder_log.txt", RED, GRAY);
	}
}

void AutoBuilder::beginJob(std::vector<std::string> forward, std::vector<std::string> backward, const vec3_ti& minPos, const vec3_ti& maxPos, const vec3_ti& probePos, const std::string& probeTile, bool undoable, bool recordUndo, bool replay, bool replayRedo, bool sphereShape) {
	abStep("beginJob forward=%d backward=%d min=%d,%d,%d max=%d,%d,%d probe=%d,%d,%d tile='%s'",
	       (int)forward.size(), (int)backward.size(), minPos.x, minPos.y, minPos.z, maxPos.x,
	       maxPos.y, maxPos.z, probePos.x, probePos.y, probePos.z, probeTile.c_str());
	if (forward.empty()) {
		chat("%s[AutoBuilder]%s Nothing to build.", YELLOW, GRAY);
		return;
	}

	hasAnchor = false;

	int commandCount = (int)forward.size();

	g_abRefusedCommands = 0;
	g_abJobWaitTicks = 0;

	job = BuildJob();
	job.active = true;
	job.undoable = undoable;
	job.recordUndo = recordUndo;
	job.replay = replay;
	job.replayRedo = replayRedo;
	job.forward = std::move(forward);
	job.backward = std::move(backward);
	job.minPos = minPos;
	job.maxPos = maxPos;
	job.probePos = probePos;
	job.probeTile = probeTile;
	job.sphereShape = sphereShape;
	job.nearBuild = isBuildNearPlayer(minPos, maxPos, sphereShape);
	abLog("beginJob near=%d radius=%.0f min=%d,%d,%d max=%d,%d,%d replay=%d", job.nearBuild ? 1 : 0,
	      NEAR_BUILD_RADIUS, minPos.x, minPos.y, minPos.z, maxPos.x, maxPos.y, maxPos.z,
	      replay ? 1 : 0);

	// Apply the command-limit patches before the ticking-area commands are built
	// and the queue starts draining. This works even when ModManager is disabled.
	syncBuilderPatches();

	if (useTickingArea && !job.nearBuild) {
		std::vector<std::string> commands = makeTickingAreaCommands();
		abStep("beginJob ticking commands=%d", (int)commands.size());
		for (const std::string& command : commands)
			enqueue(command);
		job.stage = 1;
	} else {
		// A build that is entirely inside the player's loaded area needs neither
		// a ticking area nor the far-end probe. Without a ticking area the far
		// chunk is not loaded, so the probe would wait forever, therefore go
		// straight to the build stage.
		abStep("beginJob near=%d, skipping ticking area/probe", job.nearBuild ? 1 : 0);
		job.stage = 3;
	}

	abStep("beginJob queued stage=%d pending=%d", job.stage, (int)pendingCommands.size());
	if (replay)
		chat("%s[AutoBuilder]%s %s queued (%d command(s)).", GREEN, GRAY,
		     replayRedo ? "Redo" : "Undo", commandCount);
	else
		chat("%s[AutoBuilder]%s Build queued: %d command(s).", GREEN, GRAY, commandCount);
}

void AutoBuilder::syncBuilderPatches() {
	const bool wantFill = job.active || !pendingCommands.empty();
	if (wantFill != builderPatchesHeld) {
		builderPatchesHeld = wantFill;
		ModManager::setAutoBuilderFill(wantFill);
	}

	// Only a build that actually creates a ticking area needs the ticking-area
	// patch. A near build must not touch the ticking system at all, even when
	// the "Ticking area" setting is enabled.
	const bool wantTicking = wantFill && job.active && !job.nearBuild && useTickingArea;
	if (wantTicking != builderTickingHeld) {
		builderTickingHeld = wantTicking;
		ModManager::setAutoBuilderTicking(wantTicking);
	}
}

void AutoBuilder::updateJob() {
	syncBuilderPatches();

	if (!job.active)
		return;

	if (senderDisabled) {
		abLog("updateJob: sender disabled, cancelling build");
		cancelJob();
		return;
	}

	job.ticks++;

	// Never leave the player staring at "Build queued": if the command sender is
	// not usable after a couple of seconds, drop the job and say why.
	if (!g_abSenderReady) {
		if (++g_abJobWaitTicks > 100) {
			abLog("updateJob: no command sender after %d ticks, cancelling", g_abJobWaitTicks);
			chat("%s[AutoBuilder]%s No command sender available yet.", RED, GRAY);
			cancelJob();
			return;
		}
	} else {
		g_abJobWaitTicks = 0;
	}

	static int lastLoggedStage = -1;
	if (lastLoggedStage != job.stage) {
		lastLoggedStage = job.stage;
		abStep("updateJob stage=%d pending=%d ticks=%d", job.stage, (int)pendingCommands.size(),
		       job.ticks);
	}

	switch (job.stage) {
	case 1:
		// Let the server create the ticking area before probing.
		if (pendingCommands.empty() && job.ticks >= 10) {
			job.ticks = 0;
			// Undo/redo also need the far chunks loaded before replaying
			// /fill ... air, so they always probe when the patch is active.
			const bool canProbe = (probeFarEnd || job.replay) && ModManager::isTickingPatchActive();
			job.stage = canProbe ? 2 : 3;
		}
		break;
	case 2: {
		auto lp = g_Data.getLocalPlayer();
		if (lp == nullptr || lp->getPos() == nullptr)
			break;

		// The far chunk is not loaded on the client, so checking probePos
		// directly can never succeed. Instead the server runs /execute ...
		// detect at the far position and places a barrier next to the player.
		// That barrier is in a loaded chunk and can be verified locally.
		// Find a loaded air block above the player to hold the confirmation
		// barrier. Writing to a solid position would delete a real block, so
		// only positions that currently contain air are considered. If none is
		// found (deep underground), the probe simply times out and the build
		// continues without the server-side confirmation.
		vec3_t* playerPos = lp->getPos();
		const int px = (int)std::floor(playerPos->x);
		const int py = (int)std::floor(playerPos->y);
		const int pz = (int)std::floor(playerPos->z);
		vec3_ti nearPos{};
		bool haveNear = false;
		static const int kNearOffsets[] = {3, 4, 5, 6, 8, 10, 14, 2};
		for (int dy : kNearOffsets) {
			vec3_ti cand(px, py + dy, pz);
			if (cand.y < 0 || cand.y > 255)
				continue;
			if (blockIsAir(cand)) {
				nearPos = cand;
				haveNear = true;
				break;
			}
		}

		if (!job.probeSent) {
			abStep("updateJob probe send pos=%d,%d,%d tile='%s'", job.probePos.x, job.probePos.y,
			       job.probePos.z, job.probeTile.c_str());
			if (sendCommand("/setblock " + posToString(job.probePos) + " " + job.probeTile)) {
				job.probeSent = true;
				job.ticks = 0;
			}
			break;
		}

		if (job.ticks < PROBE_CHECK_TICKS)
			break;

		job.ticks = 0;

		if (job.nearProbeSet && blockMatches(job.nearProbePos, "barrier")) {
			abStep("updateJob probe done pos=%d,%d,%d near=%d,%d,%d", job.probePos.x,
			       job.probePos.y, job.probePos.z, job.nearProbePos.x, job.nearProbePos.y,
			       job.nearProbePos.z);
			enqueue("/setblock " + posToString(job.nearProbePos) + " air");
			enqueue("/setblock " + posToString(job.probePos) + " air");
			job.stage = 3;
			break;
		}

		// The player may have moved while waiting; do not leave old barrier
		// blocks behind.
		if (job.nearProbeSet && (!haveNear || job.nearProbePos.x != nearPos.x ||
		                         job.nearProbePos.y != nearPos.y ||
		                         job.nearProbePos.z != nearPos.z)) {
			enqueue("/setblock " + posToString(job.nearProbePos) + " air");
			job.nearProbeSet = false;
		}

		// Give up after a bounded number of attempts instead of looping forever.
		// The ticking area is still in place, so the build can proceed; the
		// far chunks may simply not load on this client.
		if (++job.probeAttempts > PROBE_MAX_ATTEMPTS) {
			abStep("updateJob probe gave up after %d attempts pos=%d,%d,%d", job.probeAttempts,
			       job.probePos.x, job.probePos.y, job.probePos.z);
			chat("%s[AutoBuilder]%s Far chunk did not load; building anyway.", YELLOW, GRAY);
			if (job.nearProbeSet)
				enqueue("/setblock " + posToString(job.nearProbePos) + " air");
			enqueue("/setblock " + posToString(job.probePos) + " air");
			job.stage = 3;
			break;
		}

		// Alternate the far probe block so a retry is never a noChange, then
		// let the server confirm it and place the local barrier in one command.
		job.probeTile = (job.probeTile == "structure_void") ? "barrier" : "structure_void";
		abStep("updateJob probe retry pos=%d,%d,%d near=%d,%d,%d tile='%s' attempt=%d haveNear=%d",
		       job.probePos.x, job.probePos.y, job.probePos.z, nearPos.x, nearPos.y, nearPos.z,
		       job.probeTile.c_str(), job.probeAttempts, haveNear ? 1 : 0);
		sendCommand("/setblock " + posToString(job.probePos) + " " + job.probeTile);
		if (haveNear) {
			job.nearProbePos = nearPos;
			job.nearProbeSet = true;
			// Clear the local confirmation slot first so a stale barrier can
			// never produce a false success when the far block is missing.
			sendCommand("/setblock " + posToString(job.nearProbePos) + " air");
			sendCommand("/execute @p ~ ~ ~ detect " + posToString(job.probePos) + " " +
			            job.probeTile + " 0 setblock " + posToString(job.nearProbePos) + " barrier");
		}
		break;
	}
	case 3:
		if (!job.queued) {
			abStep("updateJob queue build commands=%d", (int)job.forward.size());
			for (const std::string& command : job.forward)
				enqueue(command);
			job.queued = true;
			job.ticks = 0;
		} else if (pendingCommands.empty()) {
			// Let the server finish the last /fill before the ticking area is
			// removed. Removing it on the same tick can cut a large fill short.
			// A near build has no ticking area, so there is nothing to wait for.
			const int settleTicks = job.tickingAreaNames.empty() ? 0 : BUILD_SETTLE_TICKS;
			if (job.ticks >= settleTicks) {
				job.ticks = 0;
				job.stage = 4;
			}
		}
		break;
	case 4:
		if (!job.removeQueued) {
			abStep("updateJob finish, removing %d ticking area(s)", (int)job.tickingAreaNames.size());
			for (const std::string& name : job.tickingAreaNames)
				enqueue("/tickingarea remove " + name);
			job.removeQueued = true;
			job.ticks = 0;
		} else if (pendingCommands.empty()) {
			const bool undoable = job.undoable;
			const bool replay = job.replay;
			const bool replayRedo = job.replayRedo;
			if (undoable && job.recordUndo) {
				BuildOp op;
				op.forward = job.forward;
				op.backward = job.backward;
				op.minPos = job.minPos;
				op.maxPos = job.maxPos;
				op.sphereShape = job.sphereShape;
				undoStack.push_back(std::move(op));
				redoStack.clear();
			}

			int commandCount = (int)job.forward.size();
			job = BuildJob();
			abStep("updateJob complete commands=%d falseReturns=%d undoable=%d replay=%d", commandCount,
			       g_abRefusedCommands, undoable ? 1 : 0, replay ? 1 : 0);
			// The native entry point returns false both on refusal and when it
			// successfully hands the command to the server, so it is not a
			// verdict. Live test on 1.16.40.02 placed blocks while returning
			// false, therefore the build always reports success here.
			if (replay)
				chat("%s[AutoBuilder]%s %s complete (%d command(s)).", GREEN, GRAY,
				     replayRedo ? "Redo" : "Undo", commandCount);
			else if (undoable)
				chat("%s[AutoBuilder]%s Build complete (%d command(s)). Undo is available.", GREEN, GRAY, commandCount);
			else
				chat("%s[AutoBuilder]%s Air build complete (%d command(s)). Not added to undo.", GREEN, GRAY, commandCount);
		}
		break;
	default:
		job = BuildJob();
		break;
	}

	// Release the forced patches on the same tick the last command drains.
	syncBuilderPatches();
}

void AutoBuilder::cancelJob() {
	bool hadJob = job.active;
	bool hadPending = !pendingCommands.empty();

	if (!hadJob && !hadPending)
		return;

	if (hadJob) {
		for (const std::string& name : job.tickingAreaNames)
			sendCommand("/tickingarea remove " + name);
		if (job.probeSent)
			sendCommand("/setblock " + posToString(job.probePos) + " air");
		if (job.nearProbeSet)
			sendCommand("/setblock " + posToString(job.nearProbePos) + " air");
		if (g_Data.getGuiData() != nullptr)
			chat("%s[AutoBuilder]%s Build cancelled.", YELLOW, GRAY);
	}

	pendingCommands.clear();
	job = BuildJob();
	pendingUndo = false;
	pendingRedo = false;
	syncBuilderPatches();
}

void AutoBuilder::doUndo() {
	if (job.active || !pendingCommands.empty()) {
		// Remember the press instead of dropping it. The current job may be in
		// its final settle/removal stage, and a second key press should not be
		// required just because the queue drained a few ticks later. A build
		// that is still running will only become undoable when it finishes, so
		// that case is queued as well.
		if (!undoStack.empty() || (job.active && job.undoable && job.recordUndo)) {
			pendingUndo = true;
			pendingRedo = false;
			chat("%s[AutoBuilder]%s Undo queued; it will run when the current build finishes.", YELLOW, GRAY);
		} else {
			chat("%s[AutoBuilder]%s Nothing to undo.", YELLOW, GRAY);
		}
		return;
	}

	if (undoStack.empty()) {
		chat("%s[AutoBuilder]%s Nothing to undo.", YELLOW, GRAY);
		return;
	}

	pendingUndo = false;
	pendingRedo = false;

	BuildOp op = std::move(undoStack.back());
	undoStack.pop_back();
	redoStack.push_back(std::move(op));

	// Replay through beginJob instead of dumping the commands straight into the
	// queue: this creates the same ticking area the original build used and
	// waits for the far chunks to load, otherwise /fill ... air silently does
	// nothing outside the player's load range.
	const BuildOp& replay = redoStack.back();
	vec3_ti probePos = replay.maxPos.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = replay.maxPos.add(1, 0, 0);
	beginJob(replay.backward, replay.forward, replay.minPos, replay.maxPos, probePos,
	         "structure_void", false, false, true, false, replay.sphereShape);
}

void AutoBuilder::doRedo() {
	if (job.active || !pendingCommands.empty()) {
		if (!redoStack.empty()) {
			pendingRedo = true;
			pendingUndo = false;
			chat("%s[AutoBuilder]%s Redo queued; it will run when the current build finishes.", YELLOW, GRAY);
		} else {
			chat("%s[AutoBuilder]%s Nothing to redo.", YELLOW, GRAY);
		}
		return;
	}

	if (redoStack.empty()) {
		chat("%s[AutoBuilder]%s Nothing to redo.", YELLOW, GRAY);
		return;
	}

	pendingUndo = false;
	pendingRedo = false;

	BuildOp op = std::move(redoStack.back());
	redoStack.pop_back();
	undoStack.push_back(std::move(op));

	// Same as undo: redo re-applies the forward commands through a job so a
	// distant build is covered by a ticking area again.
	const BuildOp& replay = undoStack.back();
	vec3_ti probePos = replay.maxPos.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = replay.maxPos.add(1, 0, 0);
	beginJob(replay.forward, replay.backward, replay.minPos, replay.maxPos, probePos,
	         "structure_void", false, false, true, true, replay.sphereShape);
}

void AutoBuilder::onEnable() {
	abInitLogPath();
	std::vector<std::wstring> schematicFolders = abSchematicFolders();
	for (const std::wstring& folder : schematicFolders)
		abLog("schematic folder: %S", folder.c_str());
	g_abVehCount = 0;
	if (g_abVehHandle == nullptr)
		g_abVehHandle = AddVectoredExceptionHandler(1, abVehHandler);

	abLog("================ AutoBuilder enabled ================");
	abLog("AutoBuilder build: %s %s", __DATE__, __TIME__);
	abStep("onEnable");

	hasAnchor = false;
	clickCaptured = false;
	rightHeld = false;
	undoButton = false;
	redoButton = false;
	importSchematicButton = false;
	prevLockDirection = false;
	prevUndoButton = false;
	prevRedoButton = false;
	prevZ = false;
	prevY = false;
	pendingUndo = false;
	pendingRedo = false;
	senderDisabled = false;

	// Restart sender discovery for this session. The render hook feeds the live
	// ScreenContext, and onTick retries it, so nothing has to be scanned here.
	g_abContextTried = nullptr;
	g_abContextTries = 0;
	g_abContextLogs = 0;
	g_abRefusedCommands = 0;

	// A cached sender is only valid for the ClientInstance it was built for.
	// After a world change (or a game restart that reuses this DLL) it must be
	// rediscovered instead of being silently reused.
	{
		auto client = g_Data.getClientInstance();
		if (client != nullptr && g_abSenderReady &&
		    g_abSenderClient != reinterpret_cast<void*>(client)) {
			g_abSenderReady = false;
			g_abCommandSender = nullptr;
			g_abSenderNet = nullptr;
			g_abSenderClient = nullptr;
		}
	}

	if (g_abSenderReady)
		abLog("onEnable: sender already known (real=%p net=%p)", g_abCommandSender, g_abSenderNet);
	else
		abLog("onEnable: sender not resolved yet, will adopt [ClientInstance+0x98] on the next tick");

	if (g_Data.getGuiData() != nullptr) {
		chat("%s[AutoBuilder]%s Commands work only if you have OP (operator) rights or cheats are enabled.", YELLOW, GRAY);
		chat("%s[AutoBuilder]%s Right-click to build. Repeat=%d, length=%d, gap=%d.", GRAY, WHITE, effectiveRepeat(), effectiveBlockLength(), std::max(0, gap));
		if (isStickyMode())
			chat("%s[AutoBuilder]%s Sticky mode: right-click two opposite corners to fill a cuboid.", GRAY, WHITE);
		if (senderDisabled)
			chat("%s[AutoBuilder]%s Command sender was disabled after a crash. Restart the game to retry.", RED, GRAY);
		if (!g_abSenderReady)
			chat("%s[AutoBuilder]%s Locating command sender... the first build may start with a short delay.", YELLOW, GRAY);

		// Logging is compiled out in release builds, so the log path is not shown.
#if AB_LOG_ENABLED
		static bool toldLogPath = false;
		if (!toldLogPath && g_abLogPath[0] != 0) {
			toldLogPath = true;
			chat("%s[AutoBuilder]%s Log file: %s", GRAY, WHITE, g_abLogPath);
		}
#endif
	}

	// A job may have been queued before this module was disabled and the game
	// restarted the DLL; re-apply the command-limit patches for it.
	syncBuilderPatches();
}

void AutoBuilder::onDisable() {
	abStep("onDisable");
	// The command buffer and any running job survive a disable/enable cycle:
	// onTick only runs while the module is enabled, so the build simply pauses
	// and resumes. "Reset buffer" in the module clears it explicitly.
	if (job.active || !pendingCommands.empty())
		chat("%s[AutoBuilder]%s Paused, buffer kept. Use \"Reset buffer\" to clear it.", YELLOW, GRAY);

	hasAnchor = false;
	clickCaptured = false;
	rightHeld = false;

	if (g_abVehHandle != nullptr) {
		RemoveVectoredExceptionHandler(g_abVehHandle);
		g_abVehHandle = nullptr;
	}

	// The build is paused while the module is off, so nothing needs the lifted
	// command limits. Releasing them keeps the game in its normal state until
	// the module is enabled again (which re-applies them via syncBuilderPatches).
	if (builderPatchesHeld) {
		builderPatchesHeld = false;
		ModManager::setAutoBuilderFill(false);
	}
	if (builderTickingHeld) {
		builderTickingHeld = false;
		ModManager::setAutoBuilderTicking(false);
	}

	abLog("AutoBuilder disabled");
}

void AutoBuilder::onTick(C_GameMode* gm) {
	// A different BlockSource means the player is in another world. Drop any
	// queued commands and undo history so nothing leaks into the new session.
	{
		auto lp = g_Data.getLocalPlayer();
		void* region = lp != nullptr ? reinterpret_cast<void*>(lp->region) : nullptr;
		if (region != lastRegion) {
			if (lastRegion != nullptr) {
				bool hadWork = job.active || !pendingCommands.empty() ||
				               !undoStack.empty() || !redoStack.empty();
				if (hadWork)
					abLog("world changed, clearing buffer/undo (region=%p)", region);
			}
			lastRegion = region;
			// Discard without sending anything: the old world is gone.
			pendingCommands.clear();
			job = BuildJob();
			undoStack.clear();
			redoStack.clear();
			pendingUndo = false;
			pendingRedo = false;
			hasAnchor = false;
			clickCaptured = false;
			rightHeld = false;
			syncBuilderPatches();
		}
	}

	// Release the one-capture-per-press latch as soon as the button is up, even
	// if the rest of the tick bails out (menu, chat, unavailable sender).
	if (!GameData::isRightClickDown()) {
		rightHeld = false;
	}

	// Direction lock is captured at the moment the checkbox is turned on.
	if (lockDirection && !prevLockDirection) {
		lockedAxis = axisFromView();
		lockCaptured = true;
		chat("%s[AutoBuilder]%s Direction locked: %d %d %d.", GREEN, GRAY, lockedAxis.x, lockedAxis.y, lockedAxis.z);
	}
	if (!lockDirection)
		lockCaptured = false;
	prevLockDirection = lockDirection;

	// Leaving sticky mode discards a half-finished first corner.
	if (!isStickyMode())
		hasAnchor = false;

	// Undo / Redo checkboxes act as one-shot buttons.
	if (undoButton) {
		undoButton = false;
		doUndo();
	}
	if (redoButton) {
		redoButton = false;
		doRedo();
	}

	// One-shot buffer reset. Clears queued commands and aborts a running job.
	if (resetBuffer) {
		resetBuffer = false;
		pendingUndo = false;
		pendingRedo = false;
		bool hadWork = job.active || !pendingCommands.empty();
		cancelJob();
		pendingCommands.clear();
		job = BuildJob();
		chat("%s[AutoBuilder]%s %s", GREEN, GRAY, hadWork ? "Buffer reset." : "Buffer is already empty.");
	}

	// Execute a remembered Undo/Redo press as soon as the previous job has
	// fully finished. This is what makes one press enough even when the user
	// hits the key while the build is in its final removal stage.
	if (!job.active && pendingCommands.empty()) {
		if (pendingUndo) {
			pendingUndo = false;
			doUndo();
		} else if (pendingRedo) {
			pendingRedo = false;
			doRedo();
		}
	}

	// "Import schematic" acts as a one-shot button, like Undo / Redo.
	processImportRequest();

	// Ctrl+Z / Ctrl+Y only while the hotkeys checkbox is enabled and the player
	// is actually controlling the world (not typing in chat or the ClickGui).
	if (undoHotkeys && GameData::canUseMoveKeys()) {
		bool ctrl = GameData::isKeyDown(VK_CONTROL);
		bool z = ctrl && GameData::isKeyDown('Z');
		bool y = ctrl && GameData::isKeyDown('Y');

		if (z && !prevZ)
			doUndo();
		if (y && !prevY)
			doRedo();

		prevZ = z;
		prevY = y;
	} else {
		prevZ = false;
		prevY = false;
	}

	// Resolve the native command sender. It is the engine's own network object
	// at [ClientInstance+0x98], so this succeeds on the first tick without any
	// chat input or screen context.
	{
		auto client = g_Data.getClientInstance();
		if (client != nullptr)
			abAdvanceSenderDiscovery(reinterpret_cast<void*>(client));
	}

	updateJob();
	drainQueue();

	if (senderDisabled) {
		// A click captured while the sender was unavailable must not fire later.
		clickCaptured = false;
		return;
	}

	if (!GameData::canUseMoveKeys()) {
		// The player is typing, in a menu or opening a chest: drop the pending
		// click instead of building as soon as the screen closes.
		clickCaptured = false;
		return;
	}

	if (abWinRtPickerActive() || isBrowserOpen()) {
		// File selection owns the mouse; a click must never build behind it.
		clickCaptured = false;
		return;
	}

	// Schematic mode is for placing imported schematics, not for hand-building.
	// Drop captured clicks so the player cannot start a line by accident.
	if (isSchematicMode()) {
		clickCaptured = false;
		return;
	}

	// Builds are driven by a press captured in the mouse hook, and only while
	// the right button is actually held. The latch makes one physical press
	// produce at most one build, so a held button never repeats.
	if (GameData::isRightClickDown()) {
		if (clickCaptured && !rightHeld) {
			clickCaptured = false;
			rightHeld = true;
			abStep("right click captured");
			handleClickSafe(gm, capturedStart, capturedBlock);
		}
	} else {
		clickCaptured = false;
	}
}

void AutoBuilder::onLevelRender() {
	if (!renderSelection)
		return;

	auto client = g_Data.getClientInstance();
	if (client == nullptr || g_Data.getLocalPlayer() == nullptr)
		return;

	auto clickGui = moduleMgr->getModule<ClickGuiMod>();
	if (clickGui != nullptr && clickGui->isEnabled())
		return;

	auto drawBox = [this](const vec3_ti& lo, const vec3_ti& hi, float r, float g, float b) {
		vec3_t lower = lo.toFloatVector();
		vec3_t upper = hi.add(1, 1, 1).toFloatVector();
		DrawUtils::setColor(r, g, b, renderAlpha);
		DrawUtils::drawBox3d(lower, upper);
	};

	if (hasAnchor)
		drawBox(anchor, anchor, 0.2f, 0.8f, 1.0f);

	if (job.active) {
		drawBox(job.minPos, job.maxPos, 0.2f, 1.0f, 0.2f);
		return;
	}

	PointingStruct* ptr = client->getPointerStruct();
	if (ptr == nullptr || ptr->block == vec3_ti(0, 0, 0))
		return;

	if (isStickyMode() && hasAnchor) {
		// Match the corner rule used by the build: clicked block by default,
		// face offset when "Corner on face side" is on.
		vec3_ti current = stickyFaceOffset ? placementPosition() : ptr->block;
		vec3_ti lo(std::min(anchor.x, current.x), std::min(anchor.y, current.y), std::min(anchor.z, current.z));
		vec3_ti hi(std::max(anchor.x, current.x), std::max(anchor.y, current.y), std::max(anchor.z, current.z));
		drawBox(lo, hi, 1.0f, 0.6f, 0.2f);
	} else if (isShapesMode()) {
		// The shape grows in +X/+Y/+Z from the clicked placement position, so
		// the bounding box is also the exact cube preview (and the sphere's
		// bounding cube).
		vec3_ti lo, hi;
		shapeBounds(placementPosition(), lo, hi);
		drawBox(lo, hi, 0.8f, 0.4f, 1.0f);
	} else if (!isStickyMode() && !isSchematicMode()) {
		vec3_ti start = placementPosition();
		vec3_ti axis = currentDirection();
		int total = lineLength();
		if (total > 0) {
			vec3_ti last = start.add(axis.x * (total - 1), axis.y * (total - 1), axis.z * (total - 1));
			vec3_ti lo(std::min(start.x, last.x), std::min(start.y, last.y), std::min(start.z, last.z));
			vec3_ti hi(std::max(start.x, last.x), std::max(start.y, last.y), std::max(start.z, last.z));
			drawBox(lo, hi, 1.0f, 0.6f, 0.2f);
		}
	}
}
