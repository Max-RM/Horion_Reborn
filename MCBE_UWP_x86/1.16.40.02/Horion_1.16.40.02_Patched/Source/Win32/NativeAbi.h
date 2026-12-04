#pragma once

#include "GameProfile.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace BuildHelper::Win32 {

// Retail MSVC x86 basic_string<char>. Any allocation belongs to the game.
struct GameString {
	union {
		char inlineText[16];
		const char* heapText;
	};
	std::uint32_t length;
	std::uint32_t capacity;
};
static_assert(sizeof(GameString) == 24 && offsetof(GameString, length) == 16 && offsetof(GameString, capacity) == 20);

template <typename T>
T field(const void* object, std::uint32_t offset) {
	T result;
	std::memcpy(&result, static_cast<const std::uint8_t*>(object) + offset, sizeof(result));
	return result;
}

inline bool hasNativeVtable(const std::uint8_t* base, const void* object, std::uint32_t table) noexcept {
	return base && object && field<const void*>(object, 0) == base + table;
}

// Call while the client still owns the verified ServerInstance. The returned
// Level identifies the integrated world, not a connection to a remote server.
inline const void* hostedLevel(const std::uint8_t* base, const void* server) noexcept {
	if (!hasNativeVtable(base, server, Profile::serverInstanceVtable))
		return nullptr;
	const auto* minecraft = field<const void*>(server, Profile::serverMinecraftOffset);
	if (!hasNativeVtable(base, minecraft, Profile::serverMinecraftVtable))
		return nullptr;
	const auto* handle = field<const void*>(minecraft, Profile::minecraftLevelHandleOffset);
	const auto* level = handle ? field<const void*>(handle, Profile::levelHandleLevelOffset) : nullptr;
	return hasNativeVtable(base, level, Profile::serverLevelVtable) ? level : nullptr;
}

}  // namespace BuildHelper::Win32
