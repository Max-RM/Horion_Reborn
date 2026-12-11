#pragma once

#include "GameProfile.h"
#include "../Common/BuildCommands.h"
#include "../Common/NativeTypes.h"

namespace Horion::McChinaDev::Native {

bool matches(const std::uint8_t* base, const Profile::Signature& signature);
bool matchesVirtual(const std::uint8_t* base, std::uint32_t table, std::uint32_t slot, const Profile::Signature& signature);

struct ActorSpan { int count = 0; const void* const* data = nullptr; };
struct ActorQueryBox { Win32::Position lower, upper; bool empty = false; };
static_assert(sizeof(ActorSpan) == 8 && sizeof(ActorQueryBox) == 28);
using QueryActors = ActorSpan*(__thiscall*)(const void*, ActorSpan*, const void*, const ActorQueryBox*, bool);

template <typename Method>
Method actorMethod(const std::uint8_t* base, const void* actor, unsigned slot) {
	if (!actor) return nullptr;
	const auto image = reinterpret_cast<std::uintptr_t>(base);
	const auto table = Win32::field<std::uintptr_t>(actor, 0);
	const auto offset = table - image;
	if (offset < Profile::textRva + Profile::textSize || offset > Profile::visualVtableEnd - (slot + 1) * sizeof(void*)) return nullptr;
	const auto target = Win32::field<std::uintptr_t>(base + offset, slot * sizeof(void*));
	const auto rva = target - image;
	return rva >= Profile::textRva && rva - Profile::textRva < Profile::textRawSize ? reinterpret_cast<Method>(target) : nullptr;
}

struct GameStrings {
	Win32::GameString*(__thiscall* assign)(Win32::GameString*, const char*, std::uint32_t) = nullptr;
	void(__thiscall* destroy)(Win32::GameString*) = nullptr;
	explicit operator bool() const { return assign && destroy; }
};

std::string_view stringView(const Win32::GameString* value, std::size_t limit = 4096);

class GameText {
public:
	GameText(const GameStrings& strings, std::string_view text) : strings(strings) {
		strings.assign(&value, text.data(), static_cast<std::uint32_t>(text.size()));
	}
	~GameText() { strings.destroy(&value); }
	GameText(const GameText&) = delete;
	GameText& operator=(const GameText&) = delete;
	const Win32::GameString* get() const { return &value; }

private:
	const GameStrings& strings;
	Win32::GameString value{{}, 0, 15};
};

struct LocalWorld {
	const void* server = nullptr;
	const void* player = nullptr;
	explicit operator bool() const { return server && player; }
	bool operator==(const LocalWorld& other) const { return server == other.server && player == other.player; }
};

// Only use these from native client callbacks. No ownership is retained.
LocalWorld localWorld(const std::uint8_t* base, const void* client);
Win32::BuildContext buildWorld(const std::uint8_t* base, const void* client);
const void* hostedLevel(const std::uint8_t* base, const void* localServer);
void* localPlayerClient(const std::uint8_t* base, const void* player);
std::optional<Win32::Position> actorPosition(const void* player);
const void* clientLevel(const std::uint8_t* base, const void* client);
const void* minecraftLevel(const std::uint8_t* base, const void* minecraft);
bool isClientLevel(const std::uint8_t* base, const void* level);
const void* actorRegion(const std::uint8_t* base, const void* actor);
const void* regionDimension(const std::uint8_t* base, const void* region);
void showMessage(void* client, std::string_view text);

}  // namespace Horion::McChinaDev::Native
