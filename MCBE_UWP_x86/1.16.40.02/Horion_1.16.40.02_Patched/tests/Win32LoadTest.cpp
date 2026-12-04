#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <iostream>

int wmain(int argc, wchar_t** argv) {
	if (argc != 2)
		return 2;
	// BuildHelper must load and remain inactive in a process other than Minecraft.
	const HMODULE module = LoadLibraryW(argv[1]);
	if (!module || !FreeLibrary(module)) {
		std::cerr << "DLL load/unload failed: " << GetLastError() << '\n';
		return 1;
	}
	return 0;
}
