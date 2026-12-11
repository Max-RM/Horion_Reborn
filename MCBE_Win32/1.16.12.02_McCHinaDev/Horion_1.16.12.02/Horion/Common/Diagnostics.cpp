#include "Diagnostics.h"

#include <Windows.h>
#ifndef HORION_MCCHINADEV
#include <roapi.h>
#include <windows.storage.h>
#include <wrl.h>
#endif

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace Horion::Win32::Diagnostics {
namespace {

#ifdef HORION_MCCHINADEV
constexpr wchar_t fileName[] = L"HorionMcChinaDev.log";
constexpr char label[] = "Horion McChinaDev";
#else
constexpr wchar_t fileName[] = L"HorionWin32.log";
constexpr char label[] = "Horion Win32";
#endif
SRWLOCK fileLock = SRWLOCK_INIT;
HANDLE file = INVALID_HANDLE_VALUE;
std::wstring openedPath;
std::wstring packageFolder;

std::wstring localFolderPath() {
#ifdef HORION_MCCHINADEV
	return {};
#else
	using namespace ABI::Windows::Storage;
	using Microsoft::WRL::ComPtr;
	using Microsoft::WRL::Wrappers::HString;
	using Microsoft::WRL::Wrappers::HStringReference;

	const HRESULT init = RoInitialize(RO_INIT_MULTITHREADED);
	if (FAILED(init) && init != RPC_E_CHANGED_MODE)
		return {};
	struct Apartment {
		HRESULT result;
		~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
	} apartment{init};

	ComPtr<IApplicationDataStatics> statics;
	const HStringReference className(L"Windows.Storage.ApplicationData");
	if (FAILED(RoGetActivationFactory(className.Get(), IID_PPV_ARGS(&statics))))
		return {};
	ComPtr<IApplicationData> data;
	ComPtr<IStorageFolder> folder;
	ComPtr<IStorageItem> item;
	HString path;
	if (FAILED(statics->get_Current(&data)) || FAILED(data->get_LocalFolder(&folder)) ||
	    FAILED(folder.As(&item)) || FAILED(item->get_Path(path.GetAddressOf())))
		return {};
	unsigned int length = 0;
	const auto* text = path.GetRawBuffer(&length);
	return std::wstring(text, length);
#endif
}

bool openLog(std::wstring folder) {
	if (folder.empty())
		return false;
	if (folder.back() != L'\\')
		folder += L'\\';
	folder += fileName;
	const auto handle = CreateFileW(folder.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return false;
	openedPath.swap(folder);
	file = handle;
	return true;
}

}  // namespace

void initialize() noexcept {
	try {
		packageFolder = localFolderPath();
		if (!openLog(packageFolder)) {
			wchar_t temp[MAX_PATH]{};
			const DWORD length = GetTempPathW(MAX_PATH, temp);
			if (!length || length >= MAX_PATH || !openLog(std::wstring(temp, length)))
				OutputDebugStringA("[Horion Win32] Diagnostic file unavailable; using debug output only.\n");
		}
	} catch (...) {
		OutputDebugStringA("[Horion Win32] Could not initialize diagnostic file.\n");
	}
	write("Win32 startup; pid=%lu", GetCurrentProcessId());
}

void shutdown() noexcept {
	// The unload worker calls this only after hooks and clipboard are idle.
	if (file != INVALID_HANDLE_VALUE) {
		CloseHandle(file);
		file = INVALID_HANDLE_VALUE;
	}
}

const std::wstring& localDataFolder() noexcept { return packageFolder; }

std::string logPath() {
	if (openedPath.empty())
		return {};
	const auto length = static_cast<int>(openedPath.size());
	const int bytes = WideCharToMultiByte(CP_UTF8, 0, openedPath.data(), length, nullptr, 0, nullptr, nullptr);
	if (bytes <= 0)
		return {};
	std::string result(bytes, '\0');
	if (WideCharToMultiByte(CP_UTF8, 0, openedPath.data(), length, result.data(), bytes, nullptr, nullptr) != bytes)
		return {};
	return result;
}

void write(const char* format, ...) noexcept {
	char message[456]{};
	va_list args;
	va_start(args, format);
	_vsnprintf_s(message, sizeof(message), _TRUNCATE, format, args);
	va_end(args);
	SYSTEMTIME now{};
	GetLocalTime(&now);
	char line[544]{};
	std::snprintf(line, sizeof(line), "%02u:%02u:%02u.%03u [%s] %s\r\n",
	              static_cast<unsigned>(now.wHour), static_cast<unsigned>(now.wMinute),
	              static_cast<unsigned>(now.wSecond), static_cast<unsigned>(now.wMilliseconds), label, message);
	OutputDebugStringA(line);
	if (file != INVALID_HANDLE_VALUE) {
		AcquireSRWLockExclusive(&fileLock);
		DWORD written = 0;
		WriteFile(file, line, static_cast<DWORD>(std::strlen(line)), &written, nullptr);
		ReleaseSRWLockExclusive(&fileLock);
	}
}

}  // namespace Horion::Win32::Diagnostics
