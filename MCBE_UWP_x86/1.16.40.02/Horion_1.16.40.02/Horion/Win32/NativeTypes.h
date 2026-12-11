#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <intrin.h>

namespace Horion::Win32 {

// MSVC x86 basic_string<char>. Use the game's allocator for owned strings.
struct GameString {
	union {
		char inlineText[16];
		const char* heapText;
	};
	std::uint32_t length;
	std::uint32_t capacity;
};
static_assert(sizeof(GameString) == 24 && offsetof(GameString, length) == 16 && offsetof(GameString, capacity) == 20);

inline bool matchesSignatureByte(std::uint8_t value, char high, char low) noexcept {
	const auto matches = [](unsigned nibble, char digit) {
		const char hex[] = "0123456789ABCDEF";
		return digit == '?' || digit == hex[nibble];
	};
	return matches(value >> 4, high) && matches(value & 15u, low);
}

template <typename T>
T field(const void* object, std::uint32_t offset) {
	T result;
	std::memcpy(&result, static_cast<const std::uint8_t*>(object) + offset, sizeof(result));
	return result;
}

inline bool hasNativeVtable(const std::uint8_t* base, const void* object, std::uint32_t table) noexcept {
	return base && object && field<const void*>(object, 0) == base + table;
}

struct GameSharedReference {
	const void* object = nullptr;
	void* control = nullptr;
};
static_assert(sizeof(GameSharedReference) == 8);

// The game's MSVC x86 shared_ptr owns counts at control +4/+8 and uses its
// native dispose/deallocate slots. A returned reference already owns a count.
inline void releaseGameSharedControl(void* control) noexcept {
	if (!control) return;
	auto* counts = static_cast<std::uint8_t*>(control);
	if (_InterlockedDecrement(reinterpret_cast<volatile long*>(counts + 4)) != 0) return;
	using Release = void(__thiscall*)(void*);
	const auto* table = field<const void*>(control, 0);
	field<Release>(table, 0)(control);
	if (_InterlockedDecrement(reinterpret_cast<volatile long*>(counts + 8)) == 0)
		field<Release>(table, 4)(control);
}

}  // namespace Horion::Win32
