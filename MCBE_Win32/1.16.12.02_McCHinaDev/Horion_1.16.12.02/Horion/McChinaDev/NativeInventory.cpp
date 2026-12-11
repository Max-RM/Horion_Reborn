#include "NativeInventory.h"

#include "NativeConstruction.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"
#include "../Common/ItemSnbt.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::McChinaDev::NativeInventory {
namespace {

using namespace Win32;
using Destroy = void(__thiscall*)(void*, unsigned);
using SlotItem = const void*(__thiscall*)(const void*, int);

struct ByteInput {
	const void* vtable;
	std::uint32_t cursor, size;
	const char* bytes;
};
struct ByteOutput {
	const void* vtable;
	GameString* text;
};
static_assert(sizeof(ByteInput) == 16 && offsetof(ByteInput, bytes) == 12 && sizeof(ByteOutput) == 8);

struct InventoryApi {
	HostTick observeHost = nullptr;
	const std::uint8_t* base = nullptr;
	Native::GameStrings strings;
	void(__thiscall* originalTick)(void*) = nullptr;
	void**(__cdecl* newTag)(void**, unsigned) = nullptr;
	Destroy destroyTag = nullptr, destroyStack = nullptr;
	void(__thiscall* loadTag)(void*, ByteInput*) = nullptr;
	void(__thiscall* writeTag)(const void*, ByteOutput*) = nullptr;
	void**(__thiscall* saveStack)(const void*, void**) = nullptr;
	void(__thiscall* loadStack)(void*, const void*) = nullptr;
	void*(__thiscall* copyStack)(void*, const void*) = nullptr;
	bool(__thiscall* empty)(const void*) = nullptr, (__thiscall* compatible)(const void*, const void*) = nullptr;
	int(__thiscall* decodeCount)(const void*) = nullptr;
	void*(__thiscall* encodeCount)(void*, const std::uint8_t*) = nullptr;
	std::uint8_t(__thiscall* maxCount)(const void*) = nullptr, (__thiscall* permission)(const void*) = nullptr;
	bool(__thiscall* creative)(const void*) = nullptr;
	int(__thiscall* size)(const void*) = nullptr;
	SlotItem item = nullptr, armor = nullptr;
	const void*(__thiscall* offhand)(const void*) = nullptr;
	void(__thiscall* setItem)(void*, int, const void*, bool) = nullptr;
	void(__thiscall* setArmor)(void*, int, const void*) = nullptr;
	void(__thiscall* setOffhand)(void*, const void*) = nullptr;
	void(__thiscall* sync)(void*, bool) = nullptr;
	void(__cdecl* select)(void*, int) = nullptr;
	bool(__thiscall* saveActor)(const void*, void*) = nullptr;
	bool(__thiscall* alive)(const void*) = nullptr;
	bool(__thiscall* drop)(void*, const void*, bool) = nullptr;
	std::uintptr_t(__thiscall* originalStartUse)(void*, const void*, int) = nullptr;
	const void*(__thiscall* chestStack)(const void*, const GameString*, int) = nullptr;
	void(__thiscall* quickMove)(void*, int, const GameString*, int) = nullptr;
	bool(__thiscall* chestCanInteract)(const void*) = nullptr;
	void(__thiscall* closeChest)(void*) = nullptr;
} api;

std::atomic<bool> ready{false}, stopping{false};
Features available;
constexpr auto automaticHelpers = playerBit(PlayerModule::AutoArmor) | playerBit(PlayerModule::AutoTotem) | playerBit(PlayerModule::StackableItem);
constexpr auto inventoryHelpers = automaticHelpers | playerBit(PlayerModule::InventoryCleaner) | playerBit(PlayerModule::FastEat);
constexpr std::string_view cleanerPrefix = "[InventoryCleaner] ";

struct Target {
	const void* client = nullptr;
	BuildContext world{};
	const void* hostLevel = nullptr;
	std::uint64_t id = 0;
	explicit operator bool() const { return hostLevel != nullptr; }
};

struct Outcome {
	std::string message, snbt;
	int hotbar = -1;
	const void* receivedType = nullptr;
};

enum class Stage { Queued, Running, Complete };
struct Job {
	Target target;
	Operation operation;
	int slot;
	bool selectedSlot;
	std::string bytes;
	ULONGLONG deadline;
	Stage stage = Stage::Queued;
	Outcome result;
};

struct PlayerScope {
	Target target;
	PlayerSettings settings;
	ULONGLONG deadline = 0;
	ULONGLONG authorizedUntil = 0;
	const void* chest = nullptr;
};

struct Cleanup {
	Target target;
	PlayerSettings settings;
	ULONGLONG deadline;
	unsigned serial;
	int next = 9, dropped = 0;
	std::string_view notice;
};

std::mutex jobsMutex;
std::shared_ptr<Job> pending;
PlayerScope playerScope;
std::optional<Cleanup> cleaner;
unsigned cleanerSerial = 0;
ULONGLONG nextInventoryStep = 0;

// Owned by the client update. Chest and manager pointers are identity keys
// across frames; only the freshly resolved screen may be used for a call.
struct LootSession {
	Target target;
	void* controller = nullptr;
	const void* manager = nullptr;
	const void* item = nullptr;
	int pendingSlot = -1, count = 0, damage = 0;
	ULONGLONG nextMove = 0, nextScan = 0, emptySince = 0;
} loot;

bool hasTable(const void* object, std::uint32_t table) { return hasNativeVtable(api.base, object, table); }
bool stack(const void* object) { return hasTable(object, Profile::itemStackVtable); }

const void* supplies(const void* player) {
	const auto* result = field<const void*>(player, Profile::playerInventoryOffset);
	return hasTable(result, Profile::inventoryProxyVtable) ? result : nullptr;
}

void* inventory(const void* supplies) {
	auto* result = field<void*>(supplies, Profile::backingInventoryOffset);
	return hasTable(result, Profile::inventoryVtable) ? result : nullptr;
}

const void* itemType(const void* item) {
	if (!stack(item) || api.empty(item)) return nullptr;
	const auto* holder = field<const void*>(item, Profile::stackItemOffset);
	return holder ? field<const void*>(holder, 0) : nullptr;
}

int count(const void* item) {
	return api.decodeCount(static_cast<const std::uint8_t*>(item) + Profile::stackCountOffset);
}

bool sameStack(const void* actual, const void* expected) {
	if (!stack(actual) || !stack(expected)) return false;
	const auto* type = itemType(expected);
	return type ? itemType(actual) == type && count(actual) == count(expected) &&
	              field<std::int16_t>(actual, Profile::stackDamageOffset) == field<std::int16_t>(expected, Profile::stackDamageOffset)
	            : api.empty(actual) && api.empty(expected);
}

const void* nativeEmpty() {
	const auto* empty = api.base + Profile::nativeEmptyStack;
	return stack(empty) && api.empty(empty) ? empty : nullptr;
}

struct StackCopy {
	alignas(16) std::array<std::uint8_t, Profile::itemStackSize> bytes{};
	bool valid;
	explicit StackCopy(const void* source) : valid(stack(source) && api.copyStack(bytes.data(), source) == bytes.data() && stack(bytes.data())) {}
	~StackCopy() { if (valid) api.destroyStack(bytes.data(), 0); }
	StackCopy(const StackCopy&) = delete;
	StackCopy& operator=(const StackCopy&) = delete;
	const void* get() const { return valid ? bytes.data() : nullptr; }
	void setCount(int amount) {
		const auto value = static_cast<std::uint8_t>(amount);
		api.encodeCount(bytes.data() + Profile::stackCountOffset, &value);
	}
};

struct Tag {
	void* value = nullptr;
	~Tag() { if (hasTable(value, Profile::compoundTagVtable)) api.destroyTag(value, 1); }
	bool create() { return api.newTag(&value, 10) == &value && hasTable(value, Profile::compoundTagVtable); }
};

struct NativeOutput {
	GameString text{{}, 0, 15};
	~NativeOutput() { api.strings.destroy(&text); }
};

std::optional<std::string> serialize(const Tag& tag, std::string& error, NbtExport mode = NbtExport::FullCompound) {
	NativeOutput native;
	ByteOutput output{api.base + Profile::stringByteOutputVtable, &native.text};
	api.writeTag(tag.value, &output);
	return decodeItemSnbt(Native::stringView(&native.text, itemNbtLimit), error, mode);
}

Target capture(const BuildContext& world) {
	if (!world.level || !hasTable(world.player, Profile::localPlayerVtable) || !hasTable(world.localServer, Profile::serverInstanceVtable)) return {};
	const auto* client = Native::localPlayerClient(api.base, world.player);
	const auto* host = Native::hostedLevel(api.base, world.localServer);
	const auto id = field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset);
	return client && host && host != world.level && id && id != UINT64_MAX ? Target{client, world, host, id} : Target{};
}

bool sameTarget(const Target& a, const Target& b) {
	return a.client == b.client && a.hostLevel == b.hostLevel && a.id == b.id && NativeConstruction::sameWorld(a.world, b.world);
}

bool matchingPlayer(const Target& target, const void* player) {
	if (!target || field<const void*>(player, Profile::actorLevelOffset) != target.hostLevel ||
	    field<std::uint64_t>(player, Profile::actorUniqueIdOffset) != target.id) return false;
	const auto* dimension = Native::regionDimension(api.base, Native::actorRegion(api.base, player));
	return dimension && field<const void*>(dimension, Profile::dimensionLevelOffset) == target.hostLevel &&
	       field<int>(dimension, Profile::dimensionIdOffset) == target.world.dimension;
}

bool mayWrite(const void* player) {
	return api.creative(player) && field<const void*>(player, Profile::permissionHandlerOffset) && api.permission(player) >= 1;
}

std::string_view itemName(const void* type) {
	return type ? Native::stringView(reinterpret_cast<const GameString*>(static_cast<const std::uint8_t*>(type) + Profile::itemFullNameOffset), 80)
	            : std::string_view{};
}

void* currentChest(const Target& target, const void* scene) {
	using namespace Profile;
	if (!target || !hasTable(scene, uiSceneVtable)) return nullptr;
	const auto* view = field<const void*>(scene, uiSceneViewOffset);
	auto* controller = view ? field<void*>(view, uiViewControllerOffset) : nullptr;
	if (!hasTable(controller, chestControllerVtable) || field<std::uint8_t>(controller, chestLeaveRequestedOffset) ||
	    !field<const void*>(controller, chestAccessOwnerOffset) || !hasTable(field<const void*>(controller, chestManagerOffset), chestManagerVtable)) return nullptr;
	const auto* model = field<const void*>(controller, hudModelOffset);
	return hasTable(model, screenModelVtable) && field<const void*>(model, screenModelClientOffset) == target.client && mayWrite(target.world.player) ? controller : nullptr;
}

bool reading(Operation op) { return op == Operation::ReadFull || op == Operation::ReadTag; }

Outcome exportStack(const void* item, int slot, Operation op) {
	if (!stack(item) || api.empty(item)) return {"That slot is empty or unavailable."};
	Tag tag;
	if (api.saveStack(item, &tag.value) != &tag.value || !hasTable(tag.value, Profile::compoundTagVtable))
		return {"Minecraft did not return an item compound."};
	std::string error;
	auto text = serialize(tag, error, op == Operation::ReadTag ? NbtExport::ItemUserTag : NbtExport::FullCompound);
	if (!text) return {std::move(error)};
	return {"Exported slot " + std::to_string(slot) + " as SNBT.", std::move(*text)};
}

int emptySlot(const void* inv, int size, int preferred) {
	const auto empty = [&](int slot) {
		const auto* item = api.item(inv, slot);
		return stack(item) && api.empty(item);
	};
	if (preferred >= 0 && preferred < size && empty(preferred)) return preferred;
	for (int slot = 0; slot < size; ++slot) if (empty(slot)) return slot;
	return -1;
}

Outcome useInventory(void* player, const Job& job) {
	const auto* carried = supplies(player);
	auto* inv = carried ? inventory(carried) : nullptr;
	if (!inv) return {"The native player inventory is unavailable."};
	const int size = std::min(api.size(inv), 36);
	const bool give = job.operation == Operation::Give || job.operation == Operation::GiveBlock;
	int slot = job.slot;
	if (!give) {
		if (slot < 0 || slot >= size) return {"That inventory slot is unavailable."};
		if (job.selectedSlot && field<int>(carried, Profile::selectedSlotOffset) != slot)
			return {"Selected slot changed. Try again or specify the slot number."};
	}
	if (reading(job.operation)) return exportStack(api.item(inv, slot), slot, job.operation);
	if (!mayWrite(player)) return {"Writing items requires local Creative mode and operator permissions."};

	if (give) {
		slot = emptySlot(inv, size, job.operation == Operation::GiveBlock ? job.slot : -1);
		if (slot < 0) return {"Inventory is full. The item was not added."};
	}
	Tag tag;
	if (!tag.create()) return {"Minecraft could not allocate an item compound."};
	ByteInput input{api.base + Profile::stringByteInputVtable, 0, static_cast<std::uint32_t>(job.bytes.size()), job.bytes.data()};
	api.loadTag(tag.value, &input);
	if (input.cursor != input.size) return {"Minecraft did not consume the complete item compound."};
	StackCopy item(nativeEmpty());
	if (!item.valid) return {"Minecraft could not construct an item stack."};
	api.loadStack(item.bytes.data(), tag.value);
	const auto* type = itemType(item.get());
	if (!type) return {"Minecraft rejected the item or block state in this version."};
	if (job.operation == Operation::GiveBlock && !field<const void*>(item.get(), Profile::stackTagOffset))
		return {"Minecraft did not retain the configured block data."};
	const int amount = count(item.get());
	if (amount < 1 || amount > api.maxCount(item.get())) return {"Count exceeds this item's native stack limit."};

	const StackCopy previous(api.item(inv, slot));
	if (!previous.valid || (give && !api.empty(previous.get()))) return {"That slot is no longer available."};
	if (stopping.load(std::memory_order_acquire)) return {"The item editor is stopping."};
	bool written = false;
	try {
		api.setItem(inv, slot, item.get(), false);
		written = sameStack(api.item(inv, slot), item.get());
	} catch (...) {
		Diagnostics::write("Inventory: native item update failed.");
	}
	if (!written) {
		api.setItem(inv, slot, previous.get(), false);
		api.sync(player, slot < 9);
		return {"Minecraft did not accept the item in that slot."};
	}
	api.sync(player, slot < 9);
	Outcome result{std::string(give ? "Added item to slot " : "Updated slot ") + std::to_string(slot) + '.'};
	if (job.operation == Operation::GiveBlock && slot < 9 && api.select) {
		result.hotbar = slot;
		result.receivedType = type;
	}
	return result;
}

const void* wornOffhand(const void* player) {
	return field<const void*>(player, Profile::actorHandsOffset) ? api.offhand(player) : nullptr;
}

PlayerItem describe(const void* item, const void* totem, bool classify = false) {
	if (!stack(item)) return {};
	PlayerItem result;
	result.known = true;
	if (api.empty(item)) return result;
	const auto* type = itemType(item);
	if (!type) return {};
	result.count = count(item);
	result.nativeLimit = api.maxCount(item);
	result.tagged = field<const void*>(item, Profile::stackTagOffset) != nullptr;
	if (hasTable(type, Profile::armorItemVtable)) {
		result.group = ItemGroup::Armor;
		result.armorSlot = field<int>(type, Profile::armorSlotOffset);
		result.protection = field<int>(type, Profile::armorDefenseOffset);
		if (result.armorSlot < 0 || result.armorSlot >= 4 || result.protection < 0 || result.protection > 30) return {};
	} else if (type == totem) {
		result.group = ItemGroup::Totem;
	} else if (classify) {
		const auto name = itemName(type);
		if (name.empty()) return {};
		const auto* ref = field<const void*>(type, Profile::itemBlockHolderOffset);
		classifyPlayerItem(result, name, ref && field<const void*>(ref, 0));
	}
	return result.count > 0 ? result : PlayerItem{};
}

bool canReceive(const void* inv, const void* source) {
	for (int slot = 0; slot < 36; ++slot) {
		const auto* item = api.item(inv, slot);
		if (!stack(item)) continue;
		if (api.empty(item) || (api.compatible(source, item) && count(item) < api.maxCount(item))) return true;
	}
	return false;
}

void lootChest(const Target& target, void* controller, const PlayerSettings& settings, ULONGLONG now) {
	const auto* manager = field<const void*>(controller, Profile::chestManagerOffset);
	if (!sameTarget(loot.target, target) || loot.controller != controller || loot.manager != manager) loot = {target, controller, manager};
	if (now < loot.nextScan || !api.chestCanInteract(controller) || stopping.load(std::memory_order_acquire)) return;
	loot.nextScan = now + 50;
	const auto* carried = supplies(target.world.player);
	const auto* inv = carried ? inventory(carried) : nullptr;
	if (!inv || api.size(inv) != 36) return;

	constexpr GameString collection{{"container_items"}, 15, 15};
	if (loot.pendingSlot >= 0) {
		const auto* item = api.chestStack(controller, &collection, loot.pendingSlot);
		if (itemType(item) == loot.item && count(item) == loot.count && field<std::int16_t>(item, Profile::stackDamageOffset) == loot.damage) return;
		loot.pendingSlot = -1;
	}
	bool eligible = false;
	for (int slot = 0; slot < 54; ++slot) {
		const auto* item = api.chestStack(controller, &collection, slot);
		const auto* type = itemType(item);
		if (!type || count(item) <= 0 || (settings.lootUsefulOnly && !keepItem(settings, describe(item, nullptr, true)))) continue;
		eligible = true;
		loot.emptySince = 0;
		if (now < loot.nextMove || !canReceive(inv, item)) continue;
		loot.pendingSlot = slot;
		loot.item = type;
		loot.count = count(item);
		loot.damage = field<std::int16_t>(item, Profile::stackDamageOffset);
		loot.nextMove = now + 150;
		api.quickMove(controller, INT_MAX, &collection, slot);
		return;
	}
	// The first eligible stack may not fit, but another one might merge.
	// Track an empty interval only if every remaining stack was filtered out.
	if (eligible) return;
	if (!loot.emptySince) loot.emptySince = now;
	if (now - loot.emptySince >= 50ULL * std::clamp(settings.lootCloseDelay, 0, 20)) api.closeChest(controller);
}

bool equip(void* player, void* inv, int source, int armorSlot) {
	const auto getWorn = [&] { return armorSlot < 0 ? wornOffhand(player) : api.armor(player, armorSlot); };
	const auto setWorn = [&](const void* item) {
		if (armorSlot < 0) api.setOffhand(player, item);
		else api.setArmor(player, armorSlot, item);
	};
	const StackCopy held(api.item(inv, source)), worn(getWorn());
	if (!held.valid || !worn.valid || stopping.load(std::memory_order_acquire)) return false;
	try {
		setWorn(held.get());
		if (sameStack(getWorn(), held.get())) {
			api.setItem(inv, source, worn.get(), false);
			if (sameStack(api.item(inv, source), worn.get())) {
				api.sync(player, source < 9);
				return true;
			}
		}
	} catch (...) {
		Diagnostics::write("Inventory: native equipment update failed.");
	}
	api.setItem(inv, source, held.get(), false);
	setWorn(worn.get());
	api.sync(player, source < 9);
	return false;
}

bool merge(void* player, void* inv, const Backpack& items, StackMerge plan) {
	const StackCopy oldSource(api.item(inv, plan.source)), oldDestination(api.item(inv, plan.destination));
	StackCopy source(oldSource.get()), destination(oldDestination.get());
	const int left = items[plan.source].count - plan.count;
	const auto* remaining = left ? source.get() : nativeEmpty();
	if (!source.valid || !destination.valid || !remaining || stopping.load(std::memory_order_acquire)) return false;
	if (left) source.setCount(left);
	destination.setCount(items[plan.destination].count + plan.count);
	const bool hotbar = plan.source < 9 || plan.destination < 9;
	try {
		api.setItem(inv, plan.destination, destination.get(), false);
		if (sameStack(api.item(inv, plan.destination), destination.get())) {
			api.setItem(inv, plan.source, remaining, false);
			if (sameStack(api.item(inv, plan.source), remaining)) {
				api.sync(player, hotbar);
				return true;
			}
		}
	} catch (...) {
		Diagnostics::write("StackableItem: native stack update failed.");
	}
	api.setItem(inv, plan.destination, oldDestination.get(), false);
	api.setItem(inv, plan.source, oldSource.get(), false);
	api.sync(player, hotbar);
	return false;
}

bool dropSlot(void* player, void* inv, int slot) {
	const StackCopy source(api.item(inv, slot));
	const auto* empty = nativeEmpty();
	if (!source.valid || !itemType(source.get()) || !empty || stopping.load(std::memory_order_acquire)) return false;
	// Clear the authoritative slot first. The drop routine spawns from this
	// retained copy; a rejected drop puts the original stack back.
	bool dropped = false;
	try {
		api.setItem(inv, slot, empty, false);
		if (sameStack(api.item(inv, slot), empty)) dropped = api.drop(player, source.get(), false);
	} catch (...) { Diagnostics::write("InventoryCleaner: native drop failed."); }
	if (!dropped) api.setItem(inv, slot, source.get(), false);
	api.sync(player, false);
	return dropped;
}

void sortSword(void* player, void* inv, int slot) {
	const StackCopy first(api.item(inv, 0)), sword(api.item(inv, slot));
	if (!first.valid || !sword.valid || stopping.load(std::memory_order_acquire)) return;
	bool moved = false;
	try {
		api.setItem(inv, 0, sword.get(), false);
		if (sameStack(api.item(inv, 0), sword.get())) {
			api.setItem(inv, slot, first.get(), false);
			moved = sameStack(api.item(inv, slot), first.get());
		}
	} catch (...) { Diagnostics::write("InventoryCleaner: native hotbar sort failed."); }
	if (!moved) {
		api.setItem(inv, slot, sword.get(), false);
		api.setItem(inv, 0, first.get(), false);
	}
	api.sync(player, true);
}

void stepCleaner(void* player, void* inv, const Backpack& items, Cleanup work) {
	if (const auto slot = chooseDrop(items, work.settings, work.next)) {
		if (dropSlot(player, inv, *slot)) ++work.dropped;
		work.next = *slot + 1;
	} else {
		if (work.settings.autoSort) {
			if (const auto sword = chooseSword(items)) sortSword(player, inv, *sword);
		}
		work.notice = work.dropped ? "Cleanup finished. Dropped stacks are on the ground." : "Cleanup finished. No stack was dropped.";
	}
	const std::lock_guard lock(jobsMutex);
	if (cleaner && cleaner->serial == work.serial) *cleaner = work;
}

void runHelpers(void* player, const PlayerSettings& settings, const std::optional<Cleanup>& cleanup) {
	if (!mayWrite(player)) return;
	if (cleanup && (!api.alive(player) || field<int>(player, Profile::playerItemUseOffset) > 0)) return;
	const auto* carried = supplies(player);
	auto* inv = carried ? inventory(carried) : nullptr;
	if (!inv) return;
	const auto enabled = [&](PlayerModule mod) { return (available.player & playerBit(mod)) && settings[mod]; };
	const auto* totemRef = enabled(PlayerModule::AutoTotem) ? field<const void*>(api.base, Profile::totemRegistryOffset) : nullptr;
	const auto* totem = totemRef ? field<const void*>(totemRef, 0) : nullptr;
	Backpack items{};
	const int size = std::min(api.size(inv), static_cast<int>(items.size()));
	for (int i = 0; i < size; ++i) items[i] = describe(api.item(inv, i), totem, cleanup.has_value());
	if (cleanup) return stepCleaner(player, inv, items, *cleanup);
	if (totem) {
		if (const auto slot = chooseTotem(items, describe(wornOffhand(player), totem)); slot && equip(player, inv, *slot, -1)) return;
	}
	if (enabled(PlayerModule::AutoArmor) && field<const void*>(player, Profile::actorArmorOffset)) {
		WornArmor worn;
		for (int i = 0; i < 4; ++i) worn[i] = describe(api.armor(player, i), totem);
		if (const auto plan = chooseArmor(items, worn); plan && equip(player, inv, plan->source, plan->armorSlot)) return;
	}
	if (enabled(PlayerModule::StackableItem)) {
		const auto compatible = [&](int from, int to) { return api.compatible(api.item(inv, from), api.item(inv, to)); };
		if (const auto plan = chooseMerge(items, settings.stackLimit, compatible)) merge(player, inv, items, *plan);
	}
}

void serverInventoryTick(void* player) {
	if (!ready.load(std::memory_order_acquire) || stopping.load(std::memory_order_acquire) || !hasTable(player, Profile::serverPlayerVtable)) return;
	const auto now = GetTickCount64();
	std::shared_ptr<Job> work;
	std::optional<PlayerSettings> helpers;
	std::optional<Cleanup> cleanup;
	{
		const std::lock_guard lock(jobsMutex);
		const bool scoped = now < playerScope.deadline && matchingPlayer(playerScope.target, player);
		if (scoped && (playerScope.chest || playerScope.settings[PlayerModule::FastEat]))
			playerScope.authorizedUntil = mayWrite(player) ? now + 400 : 0;
		if (pending && pending->stage == Stage::Queued && now < pending->deadline && matchingPlayer(pending->target, player)) {
			work = pending;
			work->stage = Stage::Running;
		} else if (!pending && scoped && !playerScope.chest && now >= nextInventoryStep) {
			if (cleaner && cleaner->notice.empty() && now < cleaner->deadline && sameTarget(cleaner->target, playerScope.target)) cleanup = cleaner;
			if (cleanup || (playerScope.settings.mask() & available.player & automaticHelpers)) {
				helpers = playerScope.settings;
				nextInventoryStep = now + 150;
			}
		}
	}
	if (!work) {
		if (helpers && !stopping.load(std::memory_order_acquire)) runHelpers(player, *helpers, cleanup);
		return;
	}
	Outcome result;
	try { result = useInventory(player, *work); }
	catch (...) { result.message = "The native inventory operation failed."; }
	const std::lock_guard lock(jobsMutex);
	if (pending == work) {
		work->result = std::move(result);
		work->stage = Stage::Complete;
		work->deadline = GetTickCount64() + 1200;
	}
}

void __fastcall onServerTick(void* player, void*) {
	if (api.observeHost) api.observeHost(player);
	try { serverInventoryTick(player); }
	catch (...) { Diagnostics::write("Inventory: authoritative tick failed."); }
	api.originalTick(player);
}

std::uintptr_t __fastcall onStartUse(void* player, void*, const void* stack, int duration) {
	if (duration == 32 && ready.load(std::memory_order_acquire) && !stopping.load(std::memory_order_acquire)) {
		try {
			const auto now = GetTickCount64();
			int shortened = 0;
			{
				const std::lock_guard lock(jobsMutex);
				const auto& scope = playerScope;
				if (!scope.chest && now < scope.deadline && scope.settings[PlayerModule::FastEat]) {
					const auto* client = player == scope.target.world.player ? Native::localPlayerClient(api.base, player) : nullptr;
					const bool local = client && client == scope.target.client && now < scope.authorizedUntil &&
					    Native::localWorld(api.base, client).server == scope.target.world.localServer &&
					    field<const void*>(player, Profile::actorLevelOffset) == scope.target.world.level;
					const bool host = hasTable(player, Profile::serverPlayerVtable) && matchingPlayer(scope.target, player);
					if (local || host) shortened = std::clamp(scope.settings.eatTicks, 5, 20);
				}
			}
			if (shortened && mayWrite(player) && isFoodItem(itemName(itemType(stack))) && !stopping.load(std::memory_order_acquire)) duration = shortened;
		} catch (...) { Diagnostics::write("FastEat: could not check the native food action."); }
	}
	return api.originalStartUse(player, stack, duration);
}

template <typename Detour, typename Original>
bool hook(const Profile::Signature& signature, Detour detour, Original& original) {
	auto* target = const_cast<std::uint8_t*>(api.base + signature.rva);
	void* trampoline = nullptr;
	auto status = HookLifetime::create(target, reinterpret_cast<void*>(detour), &trampoline);
	if (status == MH_OK) {
		original = reinterpret_cast<Original>(trampoline);
		status = MH_EnableHook(target);
	}
	if (status != MH_OK) Diagnostics::write("Inventory hook at RVA 0x%08X unavailable: %s.", signature.rva, MH_StatusToString(status));
	return status == MH_OK;
}

}  // namespace

Features install(const std::uint8_t* base, Native::GameStrings strings, HostTick observeHost) {
	using namespace Profile;
	api.base = base;
	api.strings = strings;
	const auto checked = [base](std::initializer_list<Signature> entries) {
		for (const auto& sig : entries) if (!Native::matches(base, sig)) return false;
		return true;
	};
	const auto slot = [base](std::uint32_t table, std::uint32_t index, const Signature& sig) {
		return Native::matchesVirtual(base, table, index, sig);
	};
	const auto bind = [base](auto& fn, const Signature& sig) {
		fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(base + sig.rva);
	};
	api.observeHost = observeHost;
	available.hostTick = slot(serverPlayerVtable, localPlayerTickSlot, serverInventoryTickEntry) &&
	                     hook(serverInventoryTickEntry, &onServerTick, api.originalTick);
	const bool codec = strings && checked({tagFactory, destroyString}) &&
	                   slot(compoundTagVtable, 0, compoundDestroy) && slot(compoundTagVtable, tagWriteSlot, writeCompoundTag) &&
	                   slot(stringByteOutputVtable, stringByteRawSlot, stringByteWrite);
	if (codec) {
		bind(api.newTag, tagFactory);
		bind(api.destroyTag, compoundDestroy);
		bind(api.writeTag, writeCompoundTag);
		available.mobs = checked({makeEntityHit, getSolidHit, getActorRegion, regionDimensionLoad, dimensionLevelLoad, playScreenPickActorStore}) &&
		                 slot(actorVtable, actorSaveSlot, actorSave) && slot(actorVtable, actorTypeSlot, actorType);
		if (available.mobs) bind(api.saveActor, actorSave);
	}

	const bool common = checked({getMinecraftLevel, serverLevelOwner, actorUniqueIdAccess, getActorRegion, regionDimensionLoad, dimensionLevelLoad,
	                             getDimensionId, inventorySelectedItem, isItemStackEmpty, stackCopy, stackCountDecode, stackCountSaveCall, stackMaxCount,
	                             permissionPointer, permissionByte}) &&
	                    slot(itemStackVtable, 0, stackDestroy) && slot(serverPlayerVtable, creativePlayerSlot, isCreativePlayer) &&
	                    slot(serverPlayerVtable, commandPermissionSlot, getCommandPermission) && slot(serverPlayerVtable, inventorySyncSlot, inventorySync) &&
	                    slot(inventoryVtable, inventoryItemSlot, getInventoryItem) && slot(inventoryVtable, inventorySetSlot, inventorySet) &&
	                    slot(inventoryVtable, inventorySizeSlot, inventorySize);
	if (!common) return available;

	bind(api.copyStack, stackCopy);
	bind(api.destroyStack, stackDestroy);
	bind(api.empty, isItemStackEmpty);
	bind(api.decodeCount, stackCountDecode);
	bind(api.maxCount, stackMaxCount);
	bind(api.creative, isCreativePlayer);
	bind(api.permission, getCommandPermission);
	bind(api.size, inventorySize);
	bind(api.item, getInventoryItem);
	bind(api.setItem, inventorySet);
	bind(api.sync, inventorySync);

	available.items = codec && checked({stackSave, stackLoad}) && slot(compoundTagVtable, tagLoadSlot, loadCompoundTag) &&
	                  slot(stringByteInputVtable, stringByteRawSlot, stringByteRead);
	if (available.items) {
		bind(api.saveStack, stackSave);
		bind(api.loadStack, stackLoad);
		bind(api.loadTag, loadCompoundTag);
		if (checked({selectHotbar, selectHotbarCall, selectHotbarStore})) bind(api.select, selectHotbar);
	}
	if (checked({armorFields}) && slot(serverPlayerVtable, armorGetSlot, getArmor) && slot(serverPlayerVtable, armorSetSlot, setArmor)) {
		bind(api.armor, getArmor);
		bind(api.setArmor, setArmor);
		available.player |= playerBit(PlayerModule::AutoArmor);
	}
	if (checked({getOffhand, totemRegistryUse}) && slot(serverPlayerVtable, offhandSetSlot, setOffhand)) {
		bind(api.offhand, getOffhand);
		bind(api.setOffhand, setOffhand);
		available.player |= playerBit(PlayerModule::AutoTotem);
	}
	if (checked({stackCanMerge})) bind(api.compatible, stackCanMerge);
	if (api.compatible && checked({stackCountStore, stackCountStoreCall})) {
		bind(api.encodeCount, stackCountStore);
		available.player |= playerBit(PlayerModule::StackableItem);
	}
	const bool localPermissions = slot(localPlayerVtable, creativePlayerSlot, isCreativePlayer) &&
	                              slot(localPlayerVtable, commandPermissionSlot, getCommandPermission);
	const bool itemNames = checked({visualItemName});
	if (localPermissions && itemNames && checked({itemBlockHolderLoad}) && slot(serverPlayerVtable, playerDropStackSlot, playerDropStack) &&
	    slot(serverPlayerVtable, actorAliveSlot, mobAlive) && slot(serverPlayerVtable, playerItemUseSlot, playerItemUseTime)) {
		bind(api.drop, playerDropStack);
		bind(api.alive, mobAlive);
		available.player |= playerBit(PlayerModule::InventoryCleaner);
	}
	const bool eat = localPermissions && itemNames && checked({playerStartItemUse, playerItemUseStore, playerStartFoodCall});
	const bool autoLoot = localPermissions && api.compatible && itemNames && checked({itemBlockHolderLoad, chestControllerStore, chestOwnerRead,
	    screenModelPlayer, chestManagerStore, chestManagerVtableStore, chestStackDispatch, chestSlotControllerDispatch,
	    chestSlotModelDispatch, chestCollectionName, chestAutoPlace, chestAutoPlaceCallback}) &&
	    slot(chestControllerVtable, chestStackSlot, chestStackRead) && slot(chestControllerVtable, chestCanInteractSlot, chestCanInteract) &&
	    slot(chestControllerVtable, chestLeaveSlot, chestLeave) && slot(chestManagerVtable, chestManagerStackSlot, chestManagerStack) &&
	    slot(levelContainerModelVtable, levelContainerStackSlot, levelContainerStack);
	if (autoLoot) {
		bind(api.chestStack, chestStackRead);
		bind(api.quickMove, chestAutoPlace);
		bind(api.chestCanInteract, chestCanInteract);
		bind(api.closeChest, chestLeave);
		available.player |= playerBit(PlayerModule::ChestStealer);
	}
	if (!available.hostTick) {
		available.items = false;
		available.player = 0;
		return available;
	}
	if (eat && hook(playerStartItemUse, &onStartUse, api.originalStartUse)) available.player |= playerBit(PlayerModule::FastEat);
	ready.store(true, std::memory_order_release);
	return available;
}

std::string submit(const BuildContext& world, Operation op, std::optional<int> slot, std::string_view snbt) {
	if (!ready.load(std::memory_order_acquire) || !available.items || stopping.load(std::memory_order_acquire))
		return "The native item editor is unavailable.";
	const auto target = capture(world);
	const auto* carried = target ? supplies(world.player) : nullptr;
	if (!carried) return "Wait until the locally hosted world's inventory is ready.";
	const int selected = field<int>(carried, Profile::selectedSlotOffset);
	std::string payload;
	if (!reading(op)) {
		std::string error;
		auto encoded = encodeItemSnbt(snbt, error);
		if (!encoded) return error;
		payload = std::move(*encoded);
	}
	const std::lock_guard lock(jobsMutex);
	if (stopping.load(std::memory_order_acquire)) return "The item editor is stopping.";
	if (pending) return "Wait for the current inventory request.";
	pending = std::make_shared<Job>(Job{target, op, slot.value_or(selected), !slot, std::move(payload), GetTickCount64() + 3000});
	return {};
}

std::string_view cleanerCommand(const BuildContext& world, std::string_view args, const PlayerSettings& settings) {
	if (!ready.load(std::memory_order_acquire) || !(available.player & playerBit(PlayerModule::InventoryCleaner))) return "Native cleanup bindings are unavailable.";
	const auto target = capture(world);
	if (!target) return "InventoryCleaner requires a locally hosted world.";
	const auto first = args.find_first_not_of(" \t\r\n");
	args = first == args.npos ? std::string_view{} : args.substr(first, args.find_last_not_of(" \t\r\n") - first + 1);
	const std::lock_guard lock(jobsMutex);
	if (stopping.load(std::memory_order_acquire)) return "Horion is stopping.";
	if (args == "stop") { cleaner.reset(); return "Cleanup stopped."; }
	if (args != "clean") return "Use .inv clean or .inv stop.";
	if (!settings[PlayerModule::InventoryCleaner]) return "Enable InventoryCleaner first.";
	if (!mayWrite(world.player)) return "InventoryCleaner requires local Creative mode and operator permissions.";
	cleaner = Cleanup{target, settings, GetTickCount64() + 12000, ++cleanerSerial};
	playerScope = {}; // Wait for the live gameplay HUD after chat closes.
	return "Cleanup queued. Close chat to start; use .inv stop to cancel.";
}

std::optional<Reply> updateClient(void* client, const BuildContext& world, bool playing, const PlayerSettings& settings, const void* scene) {
	if (!ready.load(std::memory_order_acquire) || stopping.load(std::memory_order_acquire)) return {};
	const auto now = GetTickCount64();
	const bool helpers = playing && (settings.mask() & available.player & inventoryHelpers);
	const auto liveTarget = capture(world);
	const auto target = liveTarget.client == client ? liveTarget : Target{};
	auto* chest = !playing && settings[PlayerModule::ChestStealer] && (available.player & playerBit(PlayerModule::ChestStealer)) ? currentChest(target, scene) : nullptr;
	bool lootAuthorized = false;
	std::string_view cleanupMessage;
	{
		const std::lock_guard lock(jobsMutex);
		if (stopping.load(std::memory_order_acquire)) return {};
		const bool cleaning = cleaner && cleaner->target.client == client;
		const auto authorization = sameTarget(playerScope.target, target) && playerScope.chest == chest && now < playerScope.deadline
		                           ? playerScope.authorizedUntil : 0;
		if (target && (helpers || chest)) playerScope = {target, settings, now + 400, authorization, chest};
		else if (playerScope.target.client == client) playerScope = {};
		lootAuthorized = chest && now < authorization && !pending;
		if (cleaning) {
			if (!sameTarget(cleaner->target, target) || !settings[PlayerModule::InventoryCleaner]) cleaner.reset();
			else if (!cleaner->notice.empty() || now >= cleaner->deadline) {
				cleanupMessage = cleaner->notice.empty() ? "Cleanup request expired." : cleaner->notice;
				cleaner.reset();
			}
		}
	}
	if (lootAuthorized) lootChest(target, chest, settings, now);
	else if (loot.target.client == client && (!chest || loot.controller != chest || !sameTarget(loot.target, target))) loot = {};
	if (!cleanupMessage.empty()) return Reply{std::string(cleanupMessage), {}, cleanerPrefix};

	std::shared_ptr<Job> complete;
	{
		const std::lock_guard lock(jobsMutex);
		if (!pending || pending->target.client != client) return {};
		if (!sameTarget(pending->target, target)) {
			pending.reset();
			return {};
		}
		if (pending->stage == Stage::Running) return {};
		if (pending->stage == Stage::Queued) {
			if (now < pending->deadline) return {};
			const auto prefix = pending->operation == Operation::GiveBlock ? "[AutoCords] " : "[NBT] ";
			pending.reset();
			return Reply{"No matching local inventory tick; request expired.", {}, prefix};
		}
		complete = pending;
	}
	const auto& result = complete->result;
	if (result.hotbar >= 0 && now < complete->deadline) {
		const auto* carried = supplies(world.player);
		if (carried && field<int>(carried, Profile::selectedSlotOffset) == complete->slot) {
			const auto* inv = inventory(carried);
			if (!playing || !inv || result.hotbar >= api.size(inv) || itemType(api.item(inv, result.hotbar)) != result.receivedType)
				return {}; // Wait for the native inventory sync to reach the client.
			if (!stopping.load(std::memory_order_acquire) && result.hotbar != complete->slot) api.select(client, result.hotbar + 1);
		}
	}
	const std::lock_guard lock(jobsMutex);
	if (pending != complete) return {};
	pending.reset();
	return Reply{std::move(complete->result.message), std::move(complete->result.snbt), complete->operation == Operation::GiveBlock ? "[AutoCords] " : "[NBT] "};
}

std::string readPickedActor(const BuildContext& world) {
	if (!available.mobs || stopping.load(std::memory_order_acquire) || !world.level || !world.localServer) return {};
	const auto* hit = static_cast<const std::uint8_t*>(world.level) + Profile::levelSolidHitOffset;
	if (field<int>(hit, Profile::hitTypeOffset) != 1) return {};
	const auto* actor = field<const void*>(hit, Profile::hitActorOffset);
	if (!actor || actor == world.player) return {};
	const auto* table = field<const std::uint8_t*>(actor, 0);
	const auto rva = reinterpret_cast<std::uintptr_t>(table) - reinterpret_cast<std::uintptr_t>(api.base);
	if (rva < Profile::textRva + Profile::textSize || rva >= Profile::imageSize - (Profile::actorTypeSlot + 1) * sizeof(void*)) return {};
	const auto save = field<const std::uint8_t*>(table, Profile::actorSaveSlot * sizeof(void*));
	const auto saveRva = reinterpret_cast<std::uintptr_t>(save) - reinterpret_cast<std::uintptr_t>(api.base);
	const auto type = field<const std::uint8_t*>(table, Profile::actorTypeSlot * sizeof(void*));
	const auto typeRva = reinterpret_cast<std::uintptr_t>(type) - reinterpret_cast<std::uintptr_t>(api.base);
	const auto inText = [](std::uintptr_t address) { return address >= Profile::textRva && address <= Profile::textRva + Profile::textRawSize - 5; };
	if (!inText(saveRva) || *save != 0xE9 || saveRva + 5 + field<std::int32_t>(save, 1) != Profile::actorSave.rva ||
	    !inText(typeRva) || field<const void*>(actor, Profile::actorLevelOffset) != world.level) return {};
	const unsigned id = reinterpret_cast<unsigned(__thiscall*)(const void*)>(type)(actor);
	if (!(id & 0x100) || (id & 0xFF) == 63) return {}; // ActorType::Mob; exclude Player.
	Tag tag;
	if (!tag.create() || !api.saveActor(actor, tag.value)) return {};
	std::string error;
	const auto snbt = serialize(tag, error);
	return snbt.value_or(std::string{});
}

void stop() {
	stopping.store(true, std::memory_order_release);
	const std::lock_guard lock(jobsMutex);
	pending.reset();
	playerScope = {};
	cleaner.reset();
}

}  // namespace Horion::McChinaDev::NativeInventory
