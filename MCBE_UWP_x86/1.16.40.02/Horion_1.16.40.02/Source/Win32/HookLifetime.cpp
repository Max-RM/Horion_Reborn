#include "HookLifetime.h"

#include <TlHelp32.h>

#include <algorithm>
#include <array>
#include <cstdint>

namespace BuildHelper::Win32::HookLifetime {
namespace {

struct AddressRange {
	std::uintptr_t first = 0, last = 0;
	bool contains(std::uintptr_t p) const { return first <= p && p < last; }
};

std::array<AddressRange, 32> trampolines{};
std::size_t trampolineCount = 0;
bool tracked = true;

struct Handle {
	HANDLE value;
	~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

bool executableAddress(HMODULE self, std::uintptr_t p) noexcept {
	const auto base = reinterpret_cast<std::uintptr_t>(self);
	const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(self);
	const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
	if (p >= base && p - base < nt->OptionalHeader.SizeOfImage) {
		const auto* section = IMAGE_FIRST_SECTION(nt);
		for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
			const auto first = base + section[i].VirtualAddress;
			if ((section[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) && p >= first &&
			    p - first < section[i].Misc.VirtualSize)
				return true;
		}
	}
	for (std::size_t i = 0; i < trampolineCount; ++i)
		if (trampolines[i].contains(p))
			return true;
	return false;
}

bool stackIsClear(HMODULE self, const CONTEXT& context) noexcept {
	if (executableAddress(self, context.Eip))
		return false;
	// An already-detached callback may still be in a game/OS call, with a
	// return address into this DLL. Scan the committed stack above ESP as
	// well as EIP. Any ambiguous address or unreadable stack defers unloading.
	std::array<std::uintptr_t, 1024> words;
	const auto start = static_cast<std::uintptr_t>(context.Esp);
	auto pos = start;
	MEMORY_BASIC_INFORMATION stack{};
	if (pos % sizeof(words[0]) != 0 || !VirtualQuery(reinterpret_cast<void*>(pos), &stack, sizeof(stack)))
		return false;
	constexpr std::uintptr_t maxScan = 16 * 1024 * 1024;
	for (auto region = stack;;) {
		if (region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
			return false;
		const auto end = reinterpret_cast<std::uintptr_t>(region.BaseAddress) + region.RegionSize;
		if (end <= pos || end - start > maxScan)
			return false;
		while (pos < end) {
			const auto size = std::min<std::size_t>(end - pos, sizeof(words));
			SIZE_T read = 0;
			if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(pos), words.data(), size, &read) || read != size)
				return false;
			for (std::size_t i = 0; i < read / sizeof(words[0]); ++i)
				if (executableAddress(self, words[i]))
					return false;
			pos += size;
		}
		if (!VirtualQuery(reinterpret_cast<void*>(pos), &region, sizeof(region)))
			return false;
		if (region.AllocationBase != stack.AllocationBase)
			return true;
	}
}

}  // namespace

MH_STATUS create(void* target, void* detour, void** original) noexcept {
	const auto status = MH_CreateHook(target, detour, original);
	if (status != MH_OK)
		return status;
	MEMORY_BASIC_INFORMATION region{};
	if (!original || !VirtualQuery(*original, &region, sizeof(region))) {
		tracked = false;
		return status;
	}
	const auto first = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
	for (std::size_t i = 0; i < trampolineCount; ++i)
		if (trampolines[i].first == first)
			return status;
	if (trampolineCount == trampolines.size())
		tracked = false;
	else
		trampolines[trampolineCount++] = {first, first + region.RegionSize};
	return status;
}

bool quiescent(HMODULE self) noexcept {
	if (!tracked)
		return false;
	const Handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)};
	THREADENTRY32 entry{};
	entry.dwSize = sizeof(entry);
	if (snapshot.value == INVALID_HANDLE_VALUE || !Thread32First(snapshot.value, &entry))
		return false;
	const auto process = GetCurrentProcessId();
	const auto worker = GetCurrentThreadId();
	do {
		if (entry.th32OwnerProcessID != process || entry.th32ThreadID == worker)
			continue;
		const Handle thread{OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID)};
		if (!thread.value || SuspendThread(thread.value) == DWORD(-1))
			return false;
		// No game calls, allocations or waits while a thread is suspended.
		CONTEXT context{};
		context.ContextFlags = CONTEXT_CONTROL;
		const bool clear = GetThreadContext(thread.value, &context) && stackIsClear(self, context);
		if (ResumeThread(thread.value) == DWORD(-1) || !clear)
			return false;
		entry.dwSize = sizeof(entry);
	} while (Thread32Next(snapshot.value, &entry));
	return GetLastError() == ERROR_NO_MORE_FILES;
}

}  // namespace BuildHelper::Win32::HookLifetime
