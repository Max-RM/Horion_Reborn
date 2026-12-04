#include "../Source/Win32/Diagnostics.h"

#include <Windows.h>
#include <iostream>
#include <string_view>

int wmain(int argc, wchar_t** argv) {
	if (argc != 2 || !SetEnvironmentVariableW(L"TMP", argv[1]) || !SetEnvironmentVariableW(L"TEMP", argv[1]))
		return 2;
	using namespace BuildHelper::Win32::Diagnostics;
	initialize();
	write("diagnostic smoke test: %d", 18);
	const std::wstring file = std::wstring(argv[1]) + L"\\BuildHelperWin32.log";
	const auto reader = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
	                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (reader == INVALID_HANDLE_VALUE) {
		std::cerr << "Could not read diagnostic file: " << GetLastError() << '\n';
		return 1;
	}
	char contents[1024]{};
	DWORD length = 0;
	const bool read = ReadFile(reader, contents, sizeof(contents), &length, nullptr) != FALSE;
	CloseHandle(reader);
	const auto text = std::string_view(contents, length);
	return read && !logPath().empty() && text.find("Win32 startup") != text.npos &&
	       text.find("diagnostic smoke test: 18") != text.npos ? 0 : 1;
}
