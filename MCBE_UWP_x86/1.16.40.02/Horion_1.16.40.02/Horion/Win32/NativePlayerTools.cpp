#include "NativePlayerTools.h"

#include "Diagnostics.h"
#include "HookLifetime.h"
#include "NativeAbi.h"
#include "NativeCombat.h"
#include "WorldTools.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::Win32::NativePlayerTools {
namespace {

using Attack = bool(__thiscall*)(void*, const void*);
using Swing = float(__thiscall*)(const void*, float);
using StartUse = std::uint8_t(__thiscall*)(void*, const void*, int);
using ReadBool = bool(__thiscall*)(const void*);
using ReadStack = const void*(__thiscall*)(const void*, int);

struct Api {
	const std::uint8_t* base = nullptr;
	ReadBool creative = nullptr, alive = nullptr, empty = nullptr, chestCanInteract = nullptr;
	std::uint8_t(__thiscall* permission)(const void*) = nullptr;
	const GameString*(__thiscall* name)(const void*) = nullptr;
	int(__thiscall* size)(const void*) = nullptr;
	ReadStack item = nullptr, armor = nullptr, handsItem = nullptr;
	void(__thiscall* setItem)(void*, int, const void*, bool) = nullptr;
	void(__thiscall* sync)(void*, bool) = nullptr;
	void(__thiscall* setArmor)(void*, int, const void*) = nullptr;
	void(__thiscall* setOffhand)(void*, const void*) = nullptr;
	bool(__thiscall* drop)(void*, const void*, bool) = nullptr;
	std::uint8_t(__thiscall* maxCount)(const void*) = nullptr;
	void*(__thiscall* copy)(void*, const void*) = nullptr;
	void(__thiscall* destroy)(void*, unsigned) = nullptr;
	bool(__thiscall* compatible)(const void*, const void*) = nullptr;
	int(__thiscall* useTime)(const void*) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* chunk)(const void*, const std::array<int, 2>*) = nullptr;
	SceneLookup clientStack = nullptr, mainStack = nullptr, topScene = nullptr;
	const void*(__thiscall* chestStack)(const void*, const GameString*, int) = nullptr;
	void(__thiscall* autoPlace)(void*, int, const GameString*, int) = nullptr;
	void(__thiscall* closeChest)(void*) = nullptr;
	Attack originalAttack = nullptr;
	Swing originalSwing = nullptr;
	StartUse originalUse = nullptr;
} api;

std::atomic<std::uint32_t> bindings{0}, selection{0};
std::atomic<int> eatTicks{5};
std::atomic<bool> stopped{false};

struct SessionKey {
	const void* level = nullptr;
	const void* server = nullptr;
	bool operator==(const SessionKey& b) const { return level == b.level && server == b.server; }
};
struct Scope {
	SessionKey key;
	const void* local = nullptr;
	std::uint64_t actorId = 0;
	int dimension = 0;
	ULONGLONG expires = 0;
	bool playing = false;
	PlayerSettings settings;
};
struct Cleanup {
	ULONGLONG expires = 0;
	std::uint32_t serial = 0;
	int next = 9, dropped = 0;
	PlayerSettings settings;
};
std::mutex stateMutex;
Scope scope;
FriendRoster friends;
Cleanup cleaner;
std::uint32_t nextSerial = 0;
std::string_view notice;
ULONGLONG nextInventoryAction = 0;
struct ChestAim {
	SessionKey key;
	int dimension = 0;
	std::optional<BlockPosition> last;
	ULONGLONG next = 0;
} chestAim; // Only touched by the client tick.

struct LootSession {
	SessionKey key;
	const void* player = nullptr;
	int dimension = 0;
	const void* controller = nullptr;
	int idle = 0, pending = -1, count = 0;
	const void* type = nullptr;
	ULONGLONG next = 0;
} loot; // Native pointers are compared, never used after the active screen changes.

bool hasTable(const void* p, unsigned rva) { return hasNativeVtable(api.base, p, rva); }

SessionKey keyFor(const BuildContext& world) {
	if (!world.level || !hasTable(world.player, Profile::localPlayerVtable) ||
	    field<const void*>(world.player, Profile::actorLevelOffset) != world.level) return {};
	return {world.level, hostedLevel(api.base, world.localServer)};
}

SessionKey normalized(SessionKey key) { return key.server ? key : SessionKey{}; }

void resetSession(SessionKey key) {
	if (scope.key == key) return;
	scope = {};
	scope.key = key;
	friends.clear();
	cleaner = {};
	notice = {};
	nextInventoryAction = 0;
}

bool sameClient(const Scope& s, const void* p) {
	return p && p == s.local && hasTable(p, Profile::localPlayerVtable) && field<const void*>(p, Profile::actorLevelOffset) == s.key.level &&
	       field<int>(p, Profile::playerDimensionOffset) == s.dimension;
}

bool sameHost(const Scope& s, const void* p) {
	return s.actorId && s.actorId != UINT64_MAX && hasTable(p, Profile::serverPlayerVtable) &&
	       field<const void*>(p, Profile::actorLevelOffset) == s.key.server &&
	       field<std::uint64_t>(p, Profile::actorUniqueIdOffset) == s.actorId && field<int>(p, Profile::playerDimensionOffset) == s.dimension;
}

bool live(const Scope& s) { return s.key.server && s.playing && GetTickCount64() < s.expires; }

bool allowInventory(const void* player) {
	return api.creative && api.permission && api.creative(player) && field<const void*>(player, Profile::playerPermissionsOffset) && api.permission(player) >= 1;
}

std::string_view text(const GameString* s, unsigned limit) {
	if (!s || !s->length || s->length > limit || s->length > s->capacity || s->capacity < 15) return {};
	const auto* data = s->capacity < 16 ? s->inlineText : s->heapText;
	return data ? std::string_view(data, s->length) : std::string_view{};
}

const std::uint8_t* itemType(const void* stack) {
	if (!hasTable(stack, Profile::itemStackVtable) || api.empty(stack)) return nullptr;
	const auto* ref = field<const void*>(stack, Profile::stackItemOffset);
	return ref ? field<const std::uint8_t*>(ref, 0) : nullptr;
}

std::string_view itemName(const std::uint8_t* item) {
	return item ? text(reinterpret_cast<const GameString*>(item + Profile::itemNameOffset), 80) : std::string_view{};
}

PlayerItem inspect(const void* stack) {
	if (!hasTable(stack, Profile::itemStackVtable)) return {};
	if (api.empty(stack)) { PlayerItem result; result.known = true; return result; }
	const auto* item = itemType(stack);
	const auto name = itemName(item);
	if (!item || name.empty()) return {};
	PlayerItem result;
	result.known = true;
	result.count = field<std::uint8_t>(stack, Profile::stackCountOffset);
	result.nativeLimit = api.maxCount ? api.maxCount(stack) : 0;
	if (result.count <= 0) return {};
	result.tagged = field<const void*>(stack, Profile::stackUserTagOffset) != nullptr;
	if (hasTable(item, Profile::armorItemVtable)) {
		result.group = ItemGroup::Armor;
		result.armorSlot = field<int>(item, Profile::armorItemSlotOffset);
		result.protection = field<int>(item, Profile::armorItemDefenseOffset);
		if (result.armorSlot < 0 || result.armorSlot >= 4 || result.protection < 0 || result.protection > 30) return {};
	} else {
		const auto* ref = field<const void*>(item, Profile::itemBlockOffset);
		classifyPlayerItem(result, name, ref && field<const void*>(ref, 0));
	}
	return result;
}

void* inventory(const void* player) {
	const auto* supplies = field<const void*>(player, Profile::playerInventoryOffset);
	if (!hasTable(supplies, Profile::playerInventoryVtable)) return nullptr;
	auto* result = field<void*>(supplies, Profile::backingInventoryOffset);
	return hasTable(result, Profile::inventoryVtable) ? result : nullptr;
}

const void* emptyStack() {
	const auto* stack = api.base + Profile::nativeEmptyStack;
	return hasTable(stack, Profile::itemStackVtable) && api.empty(stack) ? stack : nullptr;
}

struct StackCopy {
	alignas(16) std::array<std::uint8_t, Profile::itemStackSize> storage{};
	bool valid = false;
	explicit StackCopy(const void* stack) {
		if (hasTable(stack, Profile::itemStackVtable))
			valid = api.copy(storage.data(), stack) == storage.data() && hasTable(storage.data(), Profile::itemStackVtable);
	}
	~StackCopy() { if (valid) api.destroy(storage.data(), 0); }
	StackCopy(const StackCopy&) = delete;
	StackCopy& operator=(const StackCopy&) = delete;
	const void* get() const { return storage.data(); }
	void setCount(int count) { storage[Profile::stackCountOffset] = static_cast<std::uint8_t>(count); }
};

const void* offhand(const void* player) {
	const auto* hands = field<const void*>(player, Profile::actorHandContainerOffset);
	return hasTable(hands, Profile::handContainerVtable) ? api.handsItem(hands, 1) : nullptr;
}

bool equip(void* player, void* inv, int src, int slot) {
	const auto get = [&] { return slot < 0 ? offhand(player) : api.armor(player, slot); };
	const auto set = [&](const void* item) { if (slot < 0) api.setOffhand(player, item); else api.setArmor(player, slot, item); };
	const StackCopy held(api.item(inv, src)), worn(get());
	const auto* type = held.valid ? itemType(held.get()) : nullptr;
	if (!type || !worn.valid) return false;
	set(held.get());
	const auto* result = get();
	if (itemType(result) != type || field<std::uint8_t>(result, Profile::stackCountOffset) != 1) {
		set(worn.get());
		return false;
	}
	api.setItem(inv, src, worn.get(), false);
	api.sync(player, src < 9);
	return true;
}

bool merge(void* player, void* inv, const Backpack& items, StackMerge plan) {
	const auto* emptied = emptyStack();
	if (!emptied) return false;
	StackCopy from(api.item(inv, plan.source)), to(api.item(inv, plan.destination));
	if (!from.valid || !to.valid) return false;
	const int left = items[plan.source].count - plan.count;
	from.setCount(left);
	to.setCount(items[plan.destination].count + plan.count);
	api.setItem(inv, plan.destination, to.get(), false);
	api.setItem(inv, plan.source, left ? from.get() : emptied, false);
	api.sync(player, plan.destination < 9 || plan.source < 9);
	return true;
}

void stepCleaner(void* player, void* inv, const Backpack& items, Cleanup work) {
	if (const auto slot = chooseDrop(items, work.settings, work.next)) {
		const auto* stack = api.item(inv, *slot);
		const auto* cleared = emptyStack();
		if (cleared && itemType(stack) && api.drop(player, stack, false)) {
			api.setItem(inv, *slot, cleared, false);
			api.sync(player, false);
			++work.dropped;
		}
		work.next = *slot + 1;
		const std::lock_guard<std::mutex> lock(stateMutex);
		if (cleaner.serial == work.serial) cleaner = work;
		return;
	}
	if (work.settings.autoSort) {
		if (const auto sword = chooseSword(items)) {
			const StackCopy first(api.item(inv, 0)), best(api.item(inv, *sword));
			if (first.valid && best.valid) {
				api.setItem(inv, 0, best.get(), false);
				api.setItem(inv, *sword, first.get(), false);
				api.sync(player, true);
			}
		}
	}
	const std::lock_guard<std::mutex> lock(stateMutex);
	if (cleaner.serial == work.serial) {
		cleaner = {};
		notice = work.dropped ? "InventoryCleaner finished; dropped stacks are on the ground." : "InventoryCleaner finished; no stack was dropped.";
	}
}

void openAimedChest(const BuildContext& w, const Scope& s, bool freshAim) {
	if (!(chestAim.key == s.key) || chestAim.dimension != w.dimension) chestAim = {s.key, w.dimension};
	if (!freshAim || field<int>(w.level, Profile::hitTypeOffset) != 0) { chestAim.last.reset(); return; }
	const auto pos = field<BlockPosition>(w.level, Profile::hitBlockOffset);
	const auto now = GetTickCount64();
	if (chestAim.last == pos) return;
	chestAim.last.reset();
	if (!validWorldCell(pos) || now < chestAim.next) return;
	const auto face = field<std::uint8_t>(w.level, Profile::hitFaceOffset);
	const float range = std::hypot(pos[0] + .5f - w.feet.x, pos[1] + .5f - w.feet.y, pos[2] + .5f - w.feet.z);
	if (face > 5 || !(range <= float(std::clamp(s.settings.chestRange, 1, 10)))) return;
	const auto* region = field<const void*>(w.player, Profile::playerRegionOffset);
	const std::array<int, 2> chunk{pos[0] >> 4, pos[2] >> 4};
	if (!hasTable(region, Profile::blockSourceVtable) || !api.chunk(region, &chunk)) return;
	const auto* block = api.block(region, &pos);
	const auto* ref = hasTable(block, Profile::blockVtable) ? field<const void*>(block, Profile::blockLegacyOffset) : nullptr;
	if (!ref || !hasTable(field<const void*>(ref, 0), Profile::chestBlockVtable)) return;
	const auto* inv = inventory(w.player);
	if (!inv) return;
	const auto* supplies = field<const void*>(w.player, Profile::playerInventoryOffset);
	const int selectedSlot = field<int>(supplies, Profile::selectedSlotOffset);
	if (selectedSlot < 0 || selectedSlot >= 9 || selectedSlot >= api.size(inv) || !inspect(api.item(inv, selectedSlot)).empty()) return;
	auto* mode = field<void*>(w.player, Profile::playerGameModeOffset);
	if ((!hasTable(mode, Profile::gameModeVtable) && !hasTable(mode, Profile::survivalModeVtable)) ||
	    field<const void*>(mode, Profile::gameModePlayerOffset) != w.player) return;
	using Build = bool(__thiscall*)(void*, const BlockPosition*, std::uint8_t);
	const auto build = field<Build>(field<const void*>(mode, 0), Profile::gameModeBuildSlot * sizeof(void*));
	chestAim.last = pos;
	chestAim.next = now + 750;
	build(mode, &pos, face);
}

void* currentChest(const BuildContext& w) {
	const auto* client = field<const void*>(w.player, Profile::playerClientOffset);
	if (!hasTable(client, Profile::clientInstanceVtable) || field<const void*>(client, Profile::clientPlayerOffset) != w.player) return nullptr;
	auto* controller = topScreenController(api.base, client, api.clientStack, api.mainStack, api.topScene);
	if (!hasTable(controller, Profile::chestControllerVtable) ||
	    field<std::uint8_t>(controller, Profile::chestLeaveRequestedOffset) ||
	    !hasTable(field<const void*>(controller, Profile::chestManagerOffset), Profile::chestManagerVtable)) return nullptr;
	return controller;
}

bool canReceive(const void* inv, const void* source) {
	for (int i = 0; i < 36; ++i) {
		const auto* stack = api.item(inv, i);
		if (!hasTable(stack, Profile::itemStackVtable)) continue;
		if (api.empty(stack) || (api.compatible(source, stack) && field<std::uint8_t>(stack, Profile::stackCountOffset) < api.maxCount(stack)))
			return true;
	}
	return false;
}

void lootChest(const BuildContext& w, const Scope& s) {
	auto* controller = currentChest(w);
	if (!controller) { loot = {}; return; }
	if (!(loot.key == s.key) || loot.player != w.player || loot.dimension != w.dimension || loot.controller != controller)
		loot = {s.key, w.player, w.dimension, controller};
	if (!api.chestCanInteract(controller)) return;
	const auto* inv = inventory(w.player);
	if (!inv || api.size(inv) != 36) return;
	constexpr GameString container{{"container_items"}, 15, 15};
	const auto now = GetTickCount64();
	if (loot.pending >= 0) {
		const auto* stack = api.chestStack(controller, &container, loot.pending);
		if (itemType(stack) == loot.type && field<std::uint8_t>(stack, Profile::stackCountOffset) == loot.count) return;
		loot.pending = -1;
	}
	bool eligible = false;
	for (int i = 0; i < 54; ++i) {
		const auto* stack = api.chestStack(controller, &container, i);
		const auto* type = itemType(stack);
		if (!type) continue;
		const auto sample = inspect(stack);
		if (s.settings.lootUsefulOnly && sample.known && !keepItem(s.settings, sample)) continue;
		eligible = true;
		if (now >= loot.next && canReceive(inv, stack)) {
			loot.idle = 0; loot.next = now + 150;
			loot.pending = i; loot.type = type; loot.count = field<std::uint8_t>(stack, Profile::stackCountOffset);
			api.autoPlace(controller, 0x7FFFFFFF, &container, i);
			return;
		}
	}
	if (eligible) { loot.idle = 0; return; }  // Leave a full inventory's chest open.
	if (++loot.idle > std::clamp(s.settings.lootCloseDelay, 0, 20)) api.closeChest(controller);
}

bool __fastcall onAttack(void* mode, void*, const void* target) {
	if (selected(PlayerModule::NoFriends) && (hasTable(mode, Profile::gameModeVtable) || hasTable(mode, Profile::survivalModeVtable)) &&
	    hasTable(target, Profile::remotePlayerVtable)) {
		const auto* player = field<const void*>(mode, Profile::gameModePlayerOffset);
		try {
			const std::lock_guard<std::mutex> lock(stateMutex);
			if (live(scope) && sameClient(scope, player) && field<const void*>(target, Profile::actorLevelOffset) == scope.key.level &&
			    friends.contains(text(api.name(target), 128))) return false;
		} catch (...) {}
	}
	if ((hasTable(mode, Profile::gameModeVtable) || hasTable(mode, Profile::survivalModeVtable)) &&
	    NativeCombat::deferOrDeny(field<const void*>(mode, Profile::gameModePlayerOffset), target)) return false;
	return api.originalAttack(mode, target);
}

float __fastcall onSwing(const void* player, void*, float partialTick) {
	if (selected(PlayerModule::NoSwing) && hasTable(player, Profile::localPlayerVtable)) {
		const std::lock_guard<std::mutex> lock(stateMutex);
		if (live(scope) && sameClient(scope, player)) return 0.f;
	}
	return api.originalSwing(player, partialTick);
}

std::uint8_t __fastcall onStartUse(void* player, void*, const void* stack, int duration) {
	if (duration == 32 && selected(PlayerModule::FastEat) &&
	    (hasTable(player, Profile::localPlayerVtable) || hasTable(player, Profile::serverPlayerVtable))) {
		bool verified;
		{
			const std::lock_guard<std::mutex> lock(stateMutex);
			verified = live(scope) && (sameClient(scope, player) || sameHost(scope, player));
		}
		if (verified && allowInventory(player) && isFoodItem(itemName(itemType(stack)))) duration = eatTicks.load(std::memory_order_relaxed);
	}
	return api.originalUse(player, stack, duration);
}

}  // namespace

std::uint32_t available() { return bindings.load(std::memory_order_acquire); }
bool selected(PlayerModule id) {
	return !stopped.load(std::memory_order_acquire) && (selection.load(std::memory_order_acquire) & playerBit(id));
}

void configure(const PlayerSettings& settings) {
	eatTicks.store(std::clamp(settings.eatTicks, 5, 20), std::memory_order_relaxed);
	selection.store(settings.mask() & available(), std::memory_order_release);
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

void trackLocal(const BuildContext& world, bool playing) {
	const auto key = normalized(keyFor(world));
	const std::lock_guard<std::mutex> lock(stateMutex);
	resetSession(key);
	if (!playing || scope.local != world.player || scope.dimension != world.dimension) scope.playing = false;
}

std::string_view clientTick(const BuildContext& world, bool playing, bool freshAim, const PlayerSettings& settings) {
	if (stopped.load(std::memory_order_acquire)) return {};
	const auto key = normalized(keyFor(world));
	if (!key.server) { loot = {}; return {}; }
	const auto actorId = field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset);
	const Scope current{key, world.player, actorId, world.dimension, GetTickCount64() + 1500, playing, settings};
	std::string_view result;
	{
		const std::lock_guard<std::mutex> lock(stateMutex);
		resetSession(key);
		if (scope.local && (scope.local != current.local || scope.dimension != current.dimension)) cleaner = {};
		scope = current;
		if (!selected(PlayerModule::InventoryCleaner)) cleaner = {};
		else if (cleaner.expires && cleaner.expires <= GetTickCount64()) { cleaner = {}; notice = "InventoryCleaner request expired."; }
		result = std::exchange(notice, {});
	}
	if (playing && selected(PlayerModule::ChestAura) && allowInventory(world.player)) openAimedChest(world, current, freshAim);
	else if (!selected(PlayerModule::ChestAura)) chestAim = {};
	if (!playing && selected(PlayerModule::ChestStealer) && allowInventory(world.player)) lootChest(world, current);
	else loot = {};
	return result;
}

void serverTick(void* player) {
	constexpr auto automatic = playerBit(PlayerModule::AutoArmor) | playerBit(PlayerModule::AutoTotem) | playerBit(PlayerModule::StackableItem);
	if (stopped.load(std::memory_order_acquire) || !(selection.load(std::memory_order_relaxed) & (automatic | playerBit(PlayerModule::InventoryCleaner)))) return;
	Scope current;
	Cleanup work;
	{
		const std::lock_guard<std::mutex> lock(stateMutex);
		const auto now = GetTickCount64();
		if (now < nextInventoryAction || !live(scope) || !sameHost(scope, player)) return;
		current = scope;
		if (selected(PlayerModule::InventoryCleaner) && cleaner.expires > now) work = cleaner;
		if (!work.expires && !(current.settings.mask() & available() & automatic)) return;
		nextInventoryAction = now + 180;
	}
	if (!allowInventory(player) || !api.alive(player) || api.useTime(player) > 0) return;
	auto* inv = inventory(player);
	if (!inv || api.size(inv) != 36) return;
	Backpack items;
	for (int i = 0; i < 36; ++i) items[i] = inspect(api.item(inv, i));
	if (work.expires) { stepCleaner(player, inv, items, work); return; }
	if (selected(PlayerModule::AutoTotem)) {
		if (const auto choice = chooseTotem(items, inspect(offhand(player))); choice && equip(player, inv, *choice, -1)) return;
	}
	if (selected(PlayerModule::AutoArmor) && field<const void*>(player, Profile::actorArmorContainerOffset)) {
		WornArmor worn;
		for (int i = 0; i < 4; ++i) worn[i] = inspect(api.armor(player, i));
		if (const auto choice = chooseArmor(items, worn); choice && equip(player, inv, choice->source, choice->armorSlot)) return;
	}
	if (selected(PlayerModule::StackableItem)) {
		if (const auto plan = chooseMerge(items, current.settings.stackLimit, [&](int a, int b) { return api.compatible(api.item(inv, a), api.item(inv, b)); }))
			merge(player, inv, items, *plan);
	}
}

std::string togglePickedFriend(const BuildContext& world) {
	if (!selected(PlayerModule::MidClick)) return {};
	const auto key = normalized(keyFor(world));
	if (!key.server || field<int>(world.level, Profile::hitTypeOffset) != 1) return {};
	const auto* target = field<const void*>(world.level, Profile::hitActorOffset);
	if (!hasTable(target, Profile::remotePlayerVtable) || field<const void*>(target, Profile::actorLevelOffset) != world.level) return {};
	const auto label = text(api.name(target), 128);
	const std::lock_guard<std::mutex> lock(stateMutex);
	resetSession(key);
	return friends.toggle(label);
}

std::string friendCommand(const BuildContext& world, std::string_view args) {
	if (!(available() & (playerBit(PlayerModule::MidClick) | playerBit(PlayerModule::NoFriends)))) return "Friend bindings are unavailable.";
	const auto key = normalized(keyFor(world));
	if (!key.server) return "Friends require a locally hosted world.";
	const std::lock_guard<std::mutex> lock(stateMutex);
	resetSession(key);
	return friends.command(args);
}

std::string_view inventoryCommand(const BuildContext& world, std::string_view args, const PlayerSettings& settings) {
	if (!(available() & playerBit(PlayerModule::InventoryCleaner))) return "InventoryCleaner bindings are unavailable.";
	const auto start = args.find_first_not_of(" \t");
	args = start == args.npos ? std::string_view{} : args.substr(start, args.find_last_not_of(" \t") - start + 1);
	const auto key = normalized(keyFor(world));
	if (!key.server) return "InventoryCleaner requires a locally hosted world.";
	const bool allowed = allowInventory(world.player);
	const std::lock_guard<std::mutex> lock(stateMutex);
	resetSession(key);
	if (args == "stop") { cleaner = {}; return "InventoryCleaner stopped."; }
	if (args != "clean") return "Use .inv clean or .inv stop.";
	if (!selected(PlayerModule::InventoryCleaner)) return "Enable InventoryCleaner first.";
	if (!allowed) return "InventoryCleaner requires local Creative and operator permissions.";
	cleaner = {GetTickCount64() + 12000, ++nextSerial, 9, 0, settings};
	scope.playing = false;  // Wait for an actual gameplay tick after chat closes.
	return "Cleanup queued. Close chat to start. Use .inv stop to cancel.";
}

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), bool server, bool picking, bool actorMarkers) {
	api.base = base;
	const auto check = [&](std::initializer_list<Profile::Signature> list) {
		for (const auto& s : list) if (!matches(base, s)) { Diagnostics::write("Player binding mismatch at RVA %08X.", s.rva); return false; }
		return true;
	};
	const auto slot = [&](unsigned table, unsigned idx, Profile::Signature s) {
		return field<const void*>(base + table, idx * sizeof(void*)) == base + s.rva;
	};
	const auto playerSlot = [&](unsigned idx, Profile::Signature s) {
		return slot(Profile::localPlayerVtable, idx, s) && slot(Profile::serverPlayerVtable, idx, s);
	};
	const auto bind = [base](auto& fn, Profile::Signature s) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(base + s.rva); };
	const auto hook = [&](Profile::Signature s, auto detour, auto& original) {
		auto* target = const_cast<std::uint8_t*>(base + s.rva);
		void* trampoline = nullptr;
		auto status = HookLifetime::create(target, reinterpret_cast<void*>(detour), &trampoline);
		if (status == MH_OK) {
			original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(trampoline);
			status = MH_EnableHook(target);
		}
		if (status != MH_OK) Diagnostics::write("Player hook at RVA %08X: %s.", s.rva, MH_StatusToString(status));
		return status == MH_OK;
	};
	std::uint32_t result = actorMarkers ? playerBit(PlayerModule::AntiBot) : 0;
	const auto add = [&](PlayerModule id) { result |= playerBit(id); };
	if (check({Profile::actorVisualName}) && slot(Profile::remotePlayerVtable, Profile::actorNameSlot, Profile::actorVisualName)) {
		bind(api.name, Profile::actorVisualName);
		if (picking && check({Profile::makeEntityHit})) add(PlayerModule::MidClick);
		if (check({Profile::gameModeAttack, Profile::survivalAttack}) && slot(Profile::gameModeVtable, Profile::gameModeAttackSlot, Profile::gameModeAttack) &&
		    slot(Profile::survivalModeVtable, Profile::gameModeAttackSlot, Profile::survivalAttack) && hook(Profile::gameModeAttack, &onAttack, api.originalAttack))
			add(PlayerModule::NoFriends);
	}
	if (check({Profile::mobAttackAnimation}) && slot(Profile::localPlayerVtable, Profile::mobAttackAnimationSlot, Profile::mobAttackAnimation) &&
	    hook(Profile::mobAttackAnimation, &onSwing, api.originalSwing)) add(PlayerModule::NoSwing);
	if (check({Profile::isCreativePlayer, Profile::getCommandPermission, Profile::isItemStackEmpty}) &&
	    playerSlot(Profile::creativePlayerSlot, Profile::isCreativePlayer) && playerSlot(Profile::commandPermissionSlot, Profile::getCommandPermission)) {
		bind(api.creative, Profile::isCreativePlayer); bind(api.permission, Profile::getCommandPermission); bind(api.empty, Profile::isItemStackEmpty);
	}
	if (api.empty && server && check({Profile::playerStartItemUse, Profile::playerItemUseStore}) && hook(Profile::playerStartItemUse, &onStartUse, api.originalUse)) add(PlayerModule::FastEat);
	if (api.empty && check({Profile::getInventoryItem, Profile::getInventorySize}) &&
	    slot(Profile::inventoryVtable, Profile::getInventoryItemSlot, Profile::getInventoryItem) &&
	    slot(Profile::inventoryVtable, Profile::getInventorySizeSlot, Profile::getInventorySize)) {
		bind(api.item, Profile::getInventoryItem); bind(api.size, Profile::getInventorySize);
	}
	if (api.item && picking && check({Profile::regionGetBlock, Profile::regionLoadedChunk, Profile::chestBlockConstructorStore, Profile::gameModeBuild, Profile::survivalBuild}) &&
	    field<const void*>(base + Profile::chestBlockConstructorStore.rva, 2) == base + Profile::chestBlockVtable &&
	    slot(Profile::gameModeVtable, Profile::gameModeBuildSlot, Profile::gameModeBuild) && slot(Profile::survivalModeVtable, Profile::gameModeBuildSlot, Profile::survivalBuild)) {
		bind(api.block, Profile::regionGetBlock); bind(api.chunk, Profile::regionLoadedChunk);
		add(PlayerModule::ChestAura);
	}
	if (server && api.item && check({Profile::setInventoryItem, Profile::syncPlayerInventory, Profile::stackCopy, Profile::stackDestroy, Profile::playerSelectedItem,
	                                Profile::stackMaxCount, Profile::playerItemUseTime, Profile::mobVisualAlive}) &&
	    field<const void*>(base + Profile::playerSelectedItem.rva, 25) == base + Profile::nativeEmptyStack &&
	    slot(Profile::inventoryVtable, Profile::setInventoryItemSlot, Profile::setInventoryItem) &&
	    slot(Profile::serverPlayerVtable, Profile::syncInventorySlot, Profile::syncPlayerInventory) &&
	    slot(Profile::serverPlayerVtable, Profile::actorAliveSlot, Profile::mobVisualAlive) &&
	    slot(Profile::serverPlayerVtable, Profile::playerItemUseSlot, Profile::playerItemUseTime) && slot(Profile::itemStackVtable, 0, Profile::stackDestroy)) {
		bind(api.setItem, Profile::setInventoryItem); bind(api.sync, Profile::syncPlayerInventory);
		bind(api.copy, Profile::stackCopy); bind(api.destroy, Profile::stackDestroy); bind(api.maxCount, Profile::stackMaxCount);
		bind(api.alive, Profile::mobVisualAlive); bind(api.useTime, Profile::playerItemUseTime);
		if (check({Profile::actorVisualArmor, Profile::serverSetArmor, Profile::armorItemConstructor}) &&
		    field<const void*>(base + Profile::armorItemConstructor.rva, 37) == base + Profile::armorItemVtable &&
		    slot(Profile::serverPlayerVtable, Profile::actorArmorSlot, Profile::actorVisualArmor) && slot(Profile::serverPlayerVtable, Profile::setArmorSlot, Profile::serverSetArmor)) {
			bind(api.armor, Profile::actorVisualArmor); bind(api.setArmor, Profile::serverSetArmor); add(PlayerModule::AutoArmor);
		}
		if (check({Profile::playerEquippedTotem, Profile::actorHandsStore, Profile::handContainerConstructorStore, Profile::handContainerGetStack, Profile::serverSetOffhand}) &&
		    field<const void*>(base + Profile::handContainerConstructorStore.rva, 2) == base + Profile::handContainerVtable &&
		    slot(Profile::handContainerVtable, Profile::getInventoryItemSlot, Profile::handContainerGetStack) &&
		    slot(Profile::serverPlayerVtable, Profile::equippedTotemSlot, Profile::playerEquippedTotem) &&
		    slot(Profile::serverPlayerVtable, Profile::setOffhandSlot, Profile::serverSetOffhand)) {
			bind(api.handsItem, Profile::handContainerGetStack); bind(api.setOffhand, Profile::serverSetOffhand); add(PlayerModule::AutoTotem);
		}
		if (check({Profile::playerDropStack}) && slot(Profile::serverPlayerVtable, Profile::playerDropStackSlot, Profile::playerDropStack)) {
			bind(api.drop, Profile::playerDropStack); add(PlayerModule::InventoryCleaner);
		}
		if (check({Profile::stackCanMerge})) { bind(api.compatible, Profile::stackCanMerge); add(PlayerModule::StackableItem); }
	}
	if (server && api.item && api.creative && check({Profile::stackMaxCount, Profile::stackCanMerge, Profile::clientSceneStack,
	    Profile::clientMainSceneStack, Profile::sceneStackTop, Profile::sceneStackPriority, Profile::chestControllerStore,
	    Profile::chestStackRead, Profile::chestAutoPlace, Profile::chestAutoPlaceCallback, Profile::chestCanInteract, Profile::chestLeave,
	    Profile::chestManagerStack, Profile::containerModelStack}) &&
	    slot(Profile::clientInstanceVtable, Profile::clientSceneStackSlot, Profile::clientSceneStack) &&
	    slot(Profile::clientInstanceVtable, Profile::clientMainSceneStackSlot, Profile::clientMainSceneStack) &&
	    slot(Profile::sceneStackVtable, Profile::sceneStackTopSlot, Profile::sceneStackTop) &&
	    slot(Profile::chestControllerVtable, Profile::chestStackSlot, Profile::chestStackRead) &&
	    slot(Profile::chestControllerVtable, Profile::chestCanInteractSlot, Profile::chestCanInteract) &&
	    slot(Profile::chestControllerVtable, Profile::chestLeaveSlot, Profile::chestLeave) &&
	    slot(Profile::chestManagerVtable, Profile::chestManagerStackSlot, Profile::chestManagerStack) &&
	    slot(Profile::levelContainerModelVtable, Profile::containerModelStackSlot, Profile::containerModelStack)) {
		bind(api.maxCount, Profile::stackMaxCount); bind(api.compatible, Profile::stackCanMerge);
		bind(api.clientStack, Profile::clientSceneStack); bind(api.mainStack, Profile::clientMainSceneStack); bind(api.topScene, Profile::sceneStackTop);
		bind(api.chestStack, Profile::chestStackRead); bind(api.autoPlace, Profile::chestAutoPlace); bind(api.closeChest, Profile::chestLeave);
		bind(api.chestCanInteract, Profile::chestCanInteract);
		add(PlayerModule::ChestStealer);
	}
	bindings.store(result, std::memory_order_release);
	Diagnostics::write("Player: verified binding mask %03X.", result);
	for (unsigned i = 0; i < playerModuleCount; ++i)
		if (!(result & playerBit(static_cast<PlayerModule>(i)))) Diagnostics::write("Player unavailable: %s.", playerEntries[i].name.data());
}

}  // namespace Horion::Win32::NativePlayerTools
