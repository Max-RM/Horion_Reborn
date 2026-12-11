#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int wmain(int argc, wchar_t** argv) {
	if (argc != 3 || !SetEnvironmentVariableW(L"TEMP", argv[2]) || !SetEnvironmentVariableW(L"TMP", argv[2]))
		return 2;
	// The loader may release its reference before the worker has checked this host.
	const HMODULE module = LoadLibraryW(argv[1]);
	if (!module || !FreeLibrary(module)) {
		std::cerr << "DLL load/unload failed: " << GetLastError() << '\n';
		return 1;
	}
	const auto name = std::filesystem::path(argv[1]).filename();
	const auto deadline = GetTickCount64() + 3000;
	while (GetModuleHandleW(name.c_str())) {
		if (GetTickCount64() >= deadline) {
			std::cerr << "The startup worker kept its DLL reference after rejecting the host.\n";
			return 1;
		}
		Sleep(10);
	}
	std::ifstream log(std::filesystem::path(argv[2]) / L"HorionWin32.log", std::ios::binary);
	const std::string contents((std::istreambuf_iterator<char>(log)), {});
	if (contents.find("Win32 startup; pid=" + std::to_string(GetCurrentProcessId())) == std::string::npos ||
	    contents.find("Unsupported Minecraft image; no hook installed.") == std::string::npos) {
		std::cerr << "The startup worker did not log that this host was rejected.\n";
		return 1;
	}
	return 0;
}
