#include "NativePlayerTools.h"

#include "NativeCombat.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <atomic>
#include <mutex>

namespace Horion::McChinaDev::NativePlayerTools {
namespace {

using namespace Win32;

struct PlayerApi {
	const std::uint8_t* base = nullptr;
	PlayingWorld playingWorld = nullptr;
	const GameString*(__thiscall* name)(const void*) = nullptr;
	bool(__thiscall* originalAttack)(void*, const void*) = nullptr;
} api;

struct RosterWorld {
	const void* level = nullptr;
	const void* server = nullptr;
	const void* hostLevel = nullptr;
	explicit operator bool() const { return hostLevel != nullptr; }
	bool operator==(const RosterWorld& other) const { return level == other.level && server == other.server && hostLevel == other.hostLevel; }
};

std::atomic<std::uint32_t> bindings{0}, selected{0};
std::atomic<bool> stopping{false};
std::mutex rosterMutex;
RosterWorld rosterWorld;
FriendRoster roster;

bool enabled(PlayerModule module) {
	return !stopping.load(std::memory_order_acquire) && (selected.load(std::memory_order_acquire) & playerBit(module));
}

RosterWorld rosterKey(const BuildContext& world) {
	const auto* host = world.level && world.player ? Native::hostedLevel(api.base, world.localServer) : nullptr;
	return host && host != world.level ? RosterWorld{world.level, world.localServer, host} : RosterWorld{};
}

// Called with rosterMutex held. Native pointers are used only as session keys.
void changeRosterWorld(RosterWorld key) {
	if (rosterWorld == key) return;
	rosterWorld = key;
	roster.clear();
}

std::string_view playerName(const BuildContext& world, const void* actor) {
	if (!world.level || !hasNativeVtable(api.base, actor, Profile::remotePlayerVtable) ||
	    field<const void*>(actor, Profile::actorLevelOffset) != world.level) return {};
	return Native::stringView(api.name(actor), 128);
}

bool __fastcall onAttack(void* mode, void*, const void* target) {
	const bool filterFriends = enabled(PlayerModule::NoFriends);
	const bool filterCombat = NativeCombat::interceptsAttack();
	if ((filterFriends || filterCombat) && (hasNativeVtable(api.base, mode, Profile::gameModeVtable) ||
	    hasNativeVtable(api.base, mode, Profile::survivalModeVtable))) {
		try {
			const auto* player = field<const void*>(mode, Profile::gameModePlayerOffset);
			if (hasNativeVtable(api.base, player, Profile::localPlayerVtable) && field<const void*>(player, Profile::playerGameModeOffset) == mode) {
				const auto world = api.playingWorld(player);
				if (const auto key = filterFriends ? rosterKey(world) : RosterWorld{}; key) {
					const auto name = playerName(world, target);
					const std::lock_guard lock(rosterMutex);
					if (!name.empty() && rosterWorld == key && enabled(PlayerModule::NoFriends) && roster.contains(name)) return false;
				}
				if (filterCombat && NativeCombat::deferOrDeny(world, target)) return false;
			}
		} catch (...) { Diagnostics::write("Attack filters: could not check the local target."); }
	}
	return api.originalAttack(mode, target);
}

}  // namespace

Features install(const std::uint8_t* base, PlayingWorld playingWorld, bool picking) {
	using namespace Profile;
	api.base = base;
	api.playingWorld = playingWorld;
	const bool names = Native::matches(base, getMinecraftLevel) && Native::matches(base, serverLevelOwner) &&
	                   Native::matchesVirtual(base, remotePlayerVtable, actorNameSlot, visualActorName);
	Features result;
	if (names) {
		api.name = reinterpret_cast<decltype(api.name)>(base + visualActorName.rva);
		if (picking && Native::matches(base, makeEntityHit) && Native::matches(base, getSolidHit)) result.player |= playerBit(PlayerModule::MidClick);
	}
	if (playingWorld && Native::matches(base, gameModeOwner) && Native::matches(base, playerGameModeStore) &&
	    Native::matchesVirtual(base, gameModeVtable, gameModeAttackSlot, gameModeAttack) &&
	    Native::matchesVirtual(base, survivalModeVtable, gameModeAttackSlot, survivalAttack)) {
		auto* target = const_cast<std::uint8_t*>(base + gameModeAttack.rva);
		void* original = nullptr;
		auto status = HookLifetime::create(target, reinterpret_cast<void*>(&onAttack), &original);
		if (status == MH_OK) {
			api.originalAttack = reinterpret_cast<decltype(api.originalAttack)>(original);
			status = MH_EnableHook(target);
		}
		result.attack = status == MH_OK;
		if (result.attack && names) result.player |= playerBit(PlayerModule::NoFriends);
		if (!result.attack) Diagnostics::write("Local attack hook unavailable: %s.", MH_StatusToString(status));
	}
	bindings.store(result.player, std::memory_order_release);
	return result;
}

void configure(const PlayerSettings& settings) {
	selected.store(settings.mask() & bindings.load(std::memory_order_acquire), std::memory_order_release);
}

void trackWorld(const BuildContext& world) {
	if (stopping.load(std::memory_order_acquire) || !bindings.load(std::memory_order_acquire)) return;
	const auto key = rosterKey(world);
	const std::lock_guard lock(rosterMutex);
	if (!stopping.load(std::memory_order_relaxed)) changeRosterWorld(key);
}

std::string friendCommand(const BuildContext& world, std::string_view args) {
	if (stopping.load(std::memory_order_acquire) || !bindings.load(std::memory_order_acquire)) return "Friend bindings are unavailable.";
	const auto key = rosterKey(world);
	if (!key) return "Friends require a locally hosted world.";
	const std::lock_guard lock(rosterMutex);
	if (stopping.load(std::memory_order_relaxed)) return "Horion is stopping.";
	changeRosterWorld(key);
	return roster.command(args);
}

std::string togglePickedFriend(const BuildContext& world) {
	if (!enabled(PlayerModule::MidClick)) return {};
	const auto key = rosterKey(world);
	if (!key) return {};
	const auto* hit = static_cast<const std::uint8_t*>(world.level) + Profile::levelSolidHitOffset;
	if (field<int>(hit, Profile::hitTypeOffset) != 1) return {};
	const auto name = playerName(world, field<const void*>(hit, Profile::hitActorOffset));
	if (name.empty()) return {};
	const std::lock_guard lock(rosterMutex);
	if (!enabled(PlayerModule::MidClick)) return {};
	changeRosterWorld(key);
	return roster.toggle(name);
}

void stop() noexcept {
	stopping.store(true, std::memory_order_release);
}

}  // namespace Horion::McChinaDev::NativePlayerTools
