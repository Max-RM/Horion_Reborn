#include "../Source/Win32/HookLifetime.h"

#include <iostream>

namespace {

using Entry = int(__cdecl*)(int);
Entry original = nullptr;
HANDLE entered = nullptr, release = nullptr;
volatile LONG calls = 0;

__declspec(noinline) int native(int value) {
	InterlockedIncrement(&calls);
	return value + 1;
}

Entry volatile entry = &native;

int __cdecl detour(int value) {
	SetEvent(entered);
	if (WaitForSingleObject(release, 5000) != WAIT_OBJECT_0)
		return 0;
	return original(value) + 10;
}

DWORD WINAPI callFromGameThread(void*) { return entry(5); }

}  // namespace

int main() {
	namespace Lifetime = BuildHelper::Win32::HookLifetime;
	entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	void* trampoline = nullptr;
	auto* target = reinterpret_cast<void*>(&native);
	if (!entered || !release || MH_Initialize() != MH_OK ||
	    Lifetime::create(target, reinterpret_cast<void*>(&detour), &trampoline) != MH_OK)
		return 1;
	original = reinterpret_cast<Entry>(trampoline);
	if (MH_EnableHook(target) != MH_OK)
		return 1;
	const auto self = GetModuleHandleW(nullptr);
	const auto game = CreateThread(nullptr, 0, &callFromGameThread, nullptr, 0, nullptr);
	if (!game || WaitForSingleObject(entered, 2000) != WAIT_OBJECT_0 || MH_DisableHook(target) != MH_OK)
		return 1;
	const bool correctlyDeferred = !Lifetime::quiescent(self);
	const bool forwardedToVanilla = entry(5) == 6;
	SetEvent(release);
	DWORD result = 0;
	const bool completed = WaitForSingleObject(game, 2000) == WAIT_OBJECT_0 && GetExitCodeThread(game, &result) && result == 16;
	CloseHandle(game);
	CloseHandle(release);
	CloseHandle(entered);
	if (!correctlyDeferred || !forwardedToVanilla || !completed || calls != 2 || !Lifetime::quiescent(self) || MH_Uninitialize() != MH_OK) {
		std::cerr << "Unload must defer while a detached callback is inside an OS call and preserve its trampoline until return.\n";
		return 1;
	}
}
