#include "NativeWorldTools.h"

#include "CursorLimitBridge.h"
#include "Diagnostics.h"
#include "HookLifetime.h"
#include "NativeAbi.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::Win32::NativeWorldTools {
namespace {

using StartMining = std::uint8_t(__thiscall*)(void*, const BlockPosition*, std::uint8_t, std::uint8_t*);
using Build = std::uint8_t(__thiscall*)(void*, const BlockPosition*, std::uint8_t);
using MayReplace = std::uint8_t(__thiscall*)(const void*, const void*, const BlockPosition*);

struct Api {
	const std::uint8_t* base = nullptr;
	PlayingWorld playingWorld = nullptr;
	StartMining originalStart = nullptr;
	const void*(__thiscall* getBlock)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* getChunk)(const void*, const std::array<int, 2>*) = nullptr;
	void(__thiscall* availableChunk)(const void*, GameSharedReference*, const std::array<int, 2>*) = nullptr;
	bool(__thiscall* creative)(const void*) = nullptr;
	const void*(__thiscall* selectedItem)(const void*) = nullptr;
	bool(__thiscall* emptyStack)(const void*) = nullptr;
	const void*(__thiscall* inventoryItem)(const void*, int) = nullptr;
	void(__fastcall* selectHotbar)(void*, int) = nullptr;
	void(__thiscall* setMotion)(void*, const Position*) = nullptr;
};
Api api;
enum Feature : unsigned { Bridge = 1, Pillar = 2, Area = 4, Fast = 8, Spoof = 16, BreakSpecific = 32, WarpCheck = 64, ConstructionProbe = 128 };
std::atomic<unsigned> bound{0};
std::atomic<unsigned> bridgePlaced{0}, pillarPlaced{0}, areaBroken{0}, miningBoosted{0};
std::atomic<int> manualAreaSetting{0}, miningMultiplier{0};
constexpr int matchStateBit = 0x100;
std::atomic<bool> stopping{false};

struct WorldKey {
	const void* level = nullptr;
	const void* player = nullptr;
	const void* server = nullptr;
	int dimension = 0;
	bool operator==(const WorldKey& b) const {
		return level == b.level && player == b.player && server == b.server && dimension == b.dimension;
	}
};

WorldKey keyOf(const BuildContext& world) { return {world.level, world.player, world.localServer, world.dimension}; }

struct AreaRequest {
	WorldKey world;
	AreaTarget target;
	ULONGLONG expires;
};
std::mutex requestMutex;
std::optional<AreaRequest> requestedArea;
thread_local bool sweeping = false;

struct TickState {
	WorldKey world;
	AreaSweep sweep;
	AreaSweep specific;
	ULONGLONG nextScan = 0;
	ULONGLONG nextSpecific = 0;
	ULONGLONG nextPlacement = 0;
};
thread_local TickState tickState;
static_assert(std::is_trivially_destructible_v<TickState>, "Do not leave a DLL-owned TLS destructor on the game thread after Ctrl+L.");

bool hasVtable(const void* object, std::uint32_t rva) { return hasNativeVtable(api.base, object, rva); }

bool validMode(const void* mode) {
	return hasVtable(mode, Profile::gameModeVtable) || hasVtable(mode, Profile::survivalModeVtable);
}

void* playerMode(const void* player) {
	auto* mode = field<void*>(player, Profile::playerGameModeOffset);
	return validMode(mode) && field<const void*>(mode, Profile::gameModePlayerOffset) == player ? mode : nullptr;
}

BuildContext worldForMode(const void* mode) {
	if (!validMode(mode))
		return {};
	const auto* player = field<const void*>(mode, Profile::gameModePlayerOffset);
	const auto world = api.playingWorld(player);
	return world.player && playerMode(player) == mode ? world : BuildContext{};
}

template <typename Method>
Method virtualMethod(const void* object, std::uint32_t slot) {
	return field<Method>(field<const void*>(object, 0), slot * sizeof(void*));
}

const void* playerRegion(const void* player) {
	const auto* region = field<const void*>(player, Profile::playerRegionOffset);
	return hasVtable(region, Profile::blockSourceVtable) ? region : nullptr;
}

struct Cell {
	const void* state = nullptr;
	const void* legacy = nullptr;
	const void* material = nullptr;
};

Cell inspect(const void* region, const BlockPosition& pos) {
	if (!region || !validWorldCell(pos) || pos[1] >= field<std::int16_t>(region, Profile::blockSourceHeightOffset))
		return {};
	const auto chunkCoord = [](int block) { return block >= 0 ? block / 16 : -((15 - block) / 16); };
	const std::array<int, 2> chunk{chunkCoord(pos[0]), chunkCoord(pos[2])};
	if (!api.getChunk(region, &chunk))
		return {};
	const auto* state = api.getBlock(region, &pos);
	if (!hasVtable(state, Profile::blockVtable))
		return {};
	const auto* holder = field<const void*>(state, Profile::blockLegacyOffset);
	const auto* legacy = holder ? field<const void*>(holder, 0) : nullptr;
	if (!legacy)
		return {};
	return {state, legacy, field<const void*>(legacy, Profile::blockMaterialOffset)};
}

PlacementCell placementCell(const void* region, const BlockPosition& pos) {
	const auto cell = inspect(region, pos);
	if (!cell.material)
		return PlacementCell::Unknown;
	// Air can be filled from an adjacent face even though the native test
	// for using the clicked block's own cell does not set its property bit.
	if (hasVtable(cell.legacy, Profile::airBlockVtable))
		return PlacementCell::Replaceable;
	const auto mayReplace = virtualMethod<MayReplace>(cell.legacy, Profile::blockMayReplaceSlot);
	const auto rva = reinterpret_cast<std::uintptr_t>(mayReplace) - reinterpret_cast<std::uintptr_t>(api.base);
	if (rva < Profile::textRva || rva - Profile::textRva >= Profile::textSize)
		return PlacementCell::Unknown;
	if (mayReplace(cell.legacy, region, &pos))
		return PlacementCell::Replaceable;
	return field<std::uint8_t>(cell.material, Profile::materialBlocksMotionOffset) ? PlacementCell::Support : PlacementCell::Obstruction;
}

bool breakable(const Cell& cell, bool automatic) {
	if (!cell.material || hasVtable(cell.legacy, Profile::airBlockVtable) || hasVtable(cell.legacy, Profile::bedrockBlockVtable) ||
	    field<std::uint8_t>(cell.material, Profile::materialLiquidOffset))
		return false;
	const auto hardness = field<float>(cell.legacy, Profile::blockLegacyHardnessOffset);
	return std::isfinite(hardness) && hardness >= 0.f &&
	       (!automatic || field<std::uint8_t>(cell.material, Profile::materialBlocksMotionOffset));
}

bool isBlockStack(const void* stack) {
	if (!hasVtable(stack, Profile::itemStackVtable) || api.emptyStack(stack))
		return false;
	const auto* holder = field<const void*>(stack, Profile::stackItemOffset);
	const auto* item = holder ? field<const void*>(holder, 0) : nullptr;
	const auto* block = item ? field<const void*>(item, Profile::itemBlockOffset) : nullptr;
	return block && field<const void*>(block, 0);
}

bool blockInHand(const void* player) {
	return hasVtable(field<const void*>(player, Profile::playerInventoryOffset), Profile::playerInventoryVtable) &&
	       isBlockStack(api.selectedItem(player));
}

bool selectBridgeBlock(const void* player) {
	const auto* supplies = field<const void*>(player, Profile::playerInventoryOffset);
	auto* client = field<void*>(player, Profile::playerClientOffset);
	if (!hasVtable(supplies, Profile::playerInventoryVtable) || !hasVtable(client, Profile::clientInstanceVtable) ||
	    field<const void*>(client, Profile::clientPlayerOffset) != player) return false;
	const auto* inventory = field<const void*>(supplies, Profile::backingInventoryOffset);
	if (!hasVtable(inventory, Profile::inventoryVtable)) return false;
	for (int slot = 0; slot < 9; ++slot) {
		if (!isBlockStack(api.inventoryItem(inventory, slot))) continue;
		api.selectHotbar(client, slot + 1);
		return field<int>(supplies, Profile::selectedSlotOffset) == slot;
	}
	return false;
}

std::uint8_t __fastcall onStartMining(void* mode, void*, const BlockPosition* pos, std::uint8_t face, std::uint8_t* destroyed) {
	std::optional<AreaRequest> request;
	const int choice = manualAreaSetting.load(std::memory_order_relaxed);
	if (!stopping.load(std::memory_order_relaxed) && !sweeping && choice && pos && face < 6 && validWorldCell(*pos)) {
		const auto world = worldForMode(mode);
		if (world.player && api.creative(world.player)) {
			const auto cell = inspect(playerRegion(world.player), *pos);
			if (breakable(cell, false))
				request = AreaRequest{keyOf(world), {*pos, choice & 0xFF, face, (choice & matchStateBit) ? cell.state : nullptr},
				                      GetTickCount64() + 1500};
		}
	}
	const auto result = api.originalStart(mode, pos, face, destroyed);
	if (result && destroyed && *destroyed && request && !stopping.load(std::memory_order_relaxed)) {
		const std::lock_guard<std::mutex> lock(requestMutex);
		if (manualAreaSetting.load(std::memory_order_relaxed) == choice)
			requestedArea = request;
	}
	return result;
}

void __cdecl speedUpMining(const void* mode, float* delta) noexcept {
	const auto rate = miningMultiplier.load(std::memory_order_relaxed);
	const auto adjusted = fasterMiningProgress(*delta, rate);
	if (!stopping.load(std::memory_order_relaxed) && adjusted > *delta && worldForMode(mode).player) {
		*delta = adjusted;
		if (miningBoosted.fetch_add(1, std::memory_order_relaxed) == 0)
			Diagnostics::write("InstaBreak: scaled positive local mining progress.");
	}
}

bool sweepBlocks(void* mode, const void* region, const BuildContext& world, const WorldToolSettings& settings, ULONGLONG now) {
	auto& state = tickState;
	auto& sweep = state.sweep;
	std::optional<AreaRequest> request;
	{
		const std::lock_guard<std::mutex> lock(requestMutex);
		request = std::exchange(requestedArea, std::nullopt);
	}
	if (!(bound.load(std::memory_order_acquire) & Area) || !settings.area || !api.creative(world.player)) {
		sweep.reset();
		return false;
	}
	if (sweep.target() && (sweep.target()->automatic != settings.autoDestroy || sweep.target()->radius != settings.radius ||
	    (!settings.autoDestroy && (sweep.target()->match != nullptr) != settings.veinMiner)))
		sweep.reset();
	if (settings.autoDestroy) {
		const auto center = floorWorldCell(world.feet);
		if (!center) {
			sweep.reset();
			return false;
		}
		const auto movedAway = [&] {
			const auto& origin = sweep.target()->center;
			return std::abs((*center)[0] - origin[0]) > 1 || std::abs((*center)[1] - origin[1]) > 1 ||
			       std::abs((*center)[2] - origin[2]) > 1;
		};
		if (!sweep.target() || movedAway() || (sweep.finished() && (now >= state.nextScan || sweep.target()->center != *center))) {
			sweep.start({*center, settings.radius, 1, nullptr, true});
			state.nextScan = now + 500;
		}
	} else if (request && request->world == state.world && request->expires >= now && request->target.radius == settings.radius &&
	           (request->target.match != nullptr) == settings.veinMiner) {
		sweep.start(request->target);
	}
	if (sweep.finished())
		return false;
	const auto goal = *sweep.target();
	const auto start = virtualMethod<StartMining>(mode, Profile::gameModeStartMiningSlot);
	struct AreaCall {
		AreaCall() { sweeping = true; }
		~AreaCall() { sweeping = false; }
	} areaCall;
	int attempts = 0;
	for (int examined = 0; examined < 96 && attempts < 4 && !sweep.finished(); ++examined) {
		const auto cell = sweep.next();
		if (!canSweepCell(goal, cell, world.feet))
			continue;
		const auto native = inspect(region, cell);
		if (!breakable(native, goal.automatic) || (goal.match && native.state != goal.match))
			continue;
		if (stopping.load(std::memory_order_relaxed))
			break;
		std::uint8_t destroyed = 0;
		++attempts;
		if (start(mode, &cell, goal.face, &destroyed) && destroyed && areaBroken.fetch_add(1, std::memory_order_relaxed) == 0)
			Diagnostics::write("Nuker: native Creative mining confirmed a queued block action.");
	}
	return attempts != 0;
}

std::string_view blockName(const void* legacy) {
	const auto value = field<GameString>(legacy, Profile::blockVisualNameOffset);
	if (!value.length || value.length > 90 || value.length > value.capacity || value.capacity < 15) return {};
	const auto* data = value.capacity < 16 ? static_cast<const char*>(legacy) + Profile::blockVisualNameOffset : value.heapText;
	return data ? std::string_view(data, value.length) : std::string_view{};
}

bool breakSelected(void* mode, const void* region, const BuildContext& world, const MiscSettings& settings, ULONGLONG now) {
	if (!api.creative(world.player) || now < tickState.nextSpecific) return false;
	const auto center = floorWorldCell(world.feet);
	if (!center) return false;
	const int radius = std::clamp(settings.autoBreakRange, 1, WorldToolSettings::maxRadius);
	auto& scan = tickState.specific;
	if (!scan.target() || scan.finished() || scan.target()->center != *center || scan.target()->radius != radius)
		scan.start({*center, radius, 1, nullptr, true});
	for (int examined = 0; examined < 96 && !scan.finished(); ++examined) {
		const auto cell = scan.next();
		if (!canSweepCell(*scan.target(), cell, world.feet)) continue;
		const auto native = inspect(region, cell);
		if (!breakable(native, false) || !autoBreakMatches(settings, blockName(native.legacy))) continue;
		const auto start = virtualMethod<StartMining>(mode, Profile::gameModeStartMiningSlot);
		struct ScanCall { ScanCall() { sweeping = true; } ~ScanCall() { sweeping = false; } } guard;
		std::uint8_t destroyed = 0;
		start(mode, &cell, 1, &destroyed);
		tickState.nextSpecific = now + 150;
		return true;
	}
	if (scan.finished()) tickState.nextSpecific = now + 400;
	return false;
}

void placeBlock(void* mode, const void* region, const BuildContext& world, const WorldToolSettings& settings,
	            unsigned active, bool jumpHeld, ULONGLONG now) {
	const bool tower = (active & Pillar) && jumpHeld;
	const bool held = blockInHand(world.player);
	const bool canSelect = !tower && settings.bridgeSpoof && (bound.load(std::memory_order_acquire) & Spoof);
	if ((!tower && now < tickState.nextPlacement) || (!held && !canSelect))
		return;
	auto motion = field<Position>(world.player, Profile::playerMotionOffset);
	if (!std::isfinite(motion.x) || !std::isfinite(motion.y) || !std::isfinite(motion.z) ||
	    (tower ? motion.y <= 0.f : !(active & Bridge) || std::hypot(motion.x, motion.z) < .01f))
		return;
	const auto placement = findFootPlacement(world.feet, motion, !tower, [&](const BlockPosition& cell) { return placementCell(region, cell); });
	if (!placement || stopping.load(std::memory_order_relaxed))
		return;
	if (!held) {
		// Switch the real slot using the vanilla UI handler. Start placing on
		// a later tick so the native selected-item update runs first.
		selectBridgeBlock(world.player);
		tickState.nextPlacement = now + 50;
		return;
	}
	const auto previous = inspect(region, placement->cell).state;
	if (!previous)
		return;
	tickState.nextPlacement = now + 50;
	const auto build = virtualMethod<Build>(mode, Profile::gameModeBuildSlot);
	if (!build(mode, &placement->anchor, placement->face))
		return;
	// An interactive support can return success without placing a block.
	// Only propel the player after seeing the requested target actually change.
	const auto placed = inspect(region, placement->cell).state;
	if (!placed || placed == previous)
		return;
	if (tower) {
		motion = field<Position>(world.player, Profile::playerMotionOffset);
		motion.y = std::clamp(settings.pillarMotion, .3f, 1.f);
		api.setMotion(const_cast<void*>(world.player), &motion);
		if (pillarPlaced.fetch_add(1, std::memory_order_relaxed) == 0)
			Diagnostics::write("Tower: placed a held block and continued upward motion.");
	} else if (bridgePlaced.fetch_add(1, std::memory_order_relaxed) == 0) {
		Diagnostics::write("Scaffold: placed a held block at the edge.");
	}
}

}  // namespace

bool constructionProbeAvailable() { return (bound.load(std::memory_order_acquire) & ConstructionProbe) != 0; }

AreaReadiness constructionReadiness(const void* dimension, const ConstructionArea& area) {
	if (!constructionProbeAvailable() || !dimension) return {};
	const auto* source = field<const void*>(dimension, Profile::constructionDimensionSourceOffset);
	if (!source) return {};
	return sampleConstructionColumns(area, [&](const auto& column) {
		GameSharedReference chunk;
		api.availableChunk(source, &chunk, &column);
		const bool ready = chunk.object != nullptr;
		releaseGameSharedControl(chunk.control);
		return ready;
	});
}

Features available() {
	const auto mask = bound.load(std::memory_order_acquire);
	return {bool(mask & Bridge), bool(mask & Pillar), bool(mask & Area), bool(mask & Fast), bool(mask & Spoof)};
}

std::string report() {
	const auto features = available();
	const auto status = [](bool ok) { return ok ? "bound" : "unavailable"; };
	char text[190];
	std::snprintf(text, sizeof(text), "Scaffold %s (%u), Spoof %s; Tower %s (%u); Nuker %s (%u); InstaBreak %s (%u)",
	              status(features.bridge), bridgePlaced.load(std::memory_order_relaxed), status(features.bridgeSpoof),
	              status(features.pillar), pillarPlaced.load(std::memory_order_relaxed),
	              status(features.area), areaBroken.load(std::memory_order_relaxed), status(features.fast), miningBoosted.load(std::memory_order_relaxed));
	return text;
}

void configure(const WorldToolSettings& settings) {
	if (stopping.load(std::memory_order_relaxed))
		return;
	const auto features = available();
	const int radius = std::clamp(settings.radius, 1, WorldToolSettings::maxRadius);
	const auto choice = features.area && settings.area && !settings.autoDestroy ? radius | (settings.veinMiner ? matchStateBit : 0) : 0;
	if (manualAreaSetting.exchange(choice, std::memory_order_relaxed) != choice) {
		const std::lock_guard<std::mutex> lock(requestMutex);
		requestedArea.reset();
	}
	miningMultiplier.store(features.fast && settings.fastBreak ? settings.breakSpeed : 0, std::memory_order_relaxed);
}

std::uint32_t miscAvailable() {
	const auto value = bound.load(std::memory_order_acquire);
	return (value & BreakSpecific ? miscBit(MiscModule::Fucker) : 0u) | (value & WarpCheck ? miscBit(MiscModule::Teleport) : 0u);
}

std::optional<Position> warpDestination(const BuildContext& world, const BlockPosition& block, bool onlyHand) {
	if (!world.player || !world.localServer || !validWorldCell(block) || block[1] > 253 ||
	    !(miscAvailable() & miscBit(MiscModule::Teleport))) return std::nullopt;
	const auto* region = playerRegion(world.player);
	if (onlyHand) {
		if (!hasVtable(field<const void*>(world.player, Profile::playerInventoryOffset), Profile::playerInventoryVtable)) return std::nullopt;
		const auto* held = api.selectedItem(world.player);
		if (!hasVtable(held, Profile::itemStackVtable) || !api.emptyStack(held)) return std::nullopt;
	}
	const auto support = inspect(region, block);
	if (!support.material || !field<std::uint8_t>(support.material, Profile::materialBlocksMotionOffset)) return std::nullopt;
	const auto feet = inspect(region, {block[0], block[1] + 1, block[2]});
	const auto head = inspect(region, {block[0], block[1] + 2, block[2]});
	if (!hasVtable(feet.legacy, Profile::airBlockVtable) || !hasVtable(head.legacy, Profile::airBlockVtable)) return std::nullopt;
	return Position{block[0] + .5f, block[1] + 1.f, block[2] + .5f};
}

void tick(const BuildContext& world, bool playing, bool jumpHeld, const WorldToolSettings& settings, const MiscSettings& misc) {
	const unsigned mask = bound.load(std::memory_order_acquire);
	const unsigned placement = mask & ((settings.bridge ? unsigned(Bridge) : 0u) | (settings.pillar ? unsigned(Pillar) : 0u));
	const bool area = (mask & Area) && settings.area;
	const bool specific = (mask & BreakSpecific) && misc[MiscModule::Fucker];
	if (!playing || (!placement && !area && !specific) || stopping.load(std::memory_order_relaxed)) {
		if (tickState.world.player) {
			tickState = {};
			const std::lock_guard<std::mutex> lock(requestMutex);
			requestedArea.reset();
		}
		return;
	}
	const auto key = keyOf(world);
	if (!(tickState.world == key)) {
		tickState = {};
		tickState.world = key;
	}
	auto* mode = playerMode(world.player);
	const auto* region = playerRegion(world.player);
	if (!mode || !region) {
		tickState.sweep.reset();
		return;
	}
	const auto now = GetTickCount64();
	if (!area)
		tickState.sweep.reset();
	else if (sweepBlocks(mode, region, world, settings, now))
		return;
	if (!specific) tickState.specific.reset();
	else if (breakSelected(mode, region, world, misc, now)) return;
	if (placement)
		placeBlock(mode, region, world, settings, placement, jumpHeld, now);
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

int selectedHotbar(const BuildContext& world) {
	if (!api.selectHotbar || !world.level || !world.player) return -1;
	const auto* supplies = field<const void*>(world.player, Profile::playerInventoryOffset);
	if (!hasVtable(supplies, Profile::playerInventoryVtable)) return -1;
	const int slot = field<int>(supplies, Profile::selectedSlotOffset);
	return slot >= 0 && slot < 9 ? slot : -1;
}

void restoreHotbar(void* client, const BuildContext& world, int slot) {
	if (slot < 0 || slot >= 9 || !hasVtable(client, Profile::clientInstanceVtable) ||
	    field<const void*>(client, Profile::clientPlayerOffset) != world.player) return;
	const auto selected = selectedHotbar(world);
	if (selected >= 0 && selected != slot) api.selectHotbar(client, slot + 1);
}

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld playingWorld) {
	api.base = base;
	api.playingWorld = playingWorld;
	const auto check = [&](const Profile::Signature& signature) { return matches(base, signature); };
	const auto slot = [&](unsigned table, unsigned index, const Profile::Signature& method) {
		return field<const void*>(base + table, index * sizeof(void*)) == base + method.rva;
	};
	const auto target = [&](const Profile::Signature& signature) { return const_cast<std::uint8_t*>(base + signature.rva); };
	if (check(Profile::selectHotbar) && check(Profile::selectHotbarStore) && check(Profile::selectHotbarButton))
		api.selectHotbar = reinterpret_cast<decltype(api.selectHotbar)>(target(Profile::selectHotbar));
	if (!check(Profile::gameModeOwner) || !check(Profile::playerGameModeSlotStore))
		return;
	unsigned mask = 0;
	if (check(Profile::modRegionDimension) && check(Profile::dimensionLevelStore) && check(Profile::constructionDimensionSource) &&
	    check(Profile::constructionDimensionIdRead) && check(Profile::constructionAvailableChunk) &&
	    check(Profile::constructionChunkStateCheck) && check(Profile::constructionChunkReferenceReturn)) {
		api.availableChunk = reinterpret_cast<decltype(api.availableChunk)>(target(Profile::constructionAvailableChunk));
		mask |= ConstructionProbe;
	}
	const bool terrain = check(Profile::regionGetBlock) && check(Profile::regionLoadedChunk) && check(Profile::blockSolidMaterial);
	if (terrain) {
		api.getBlock = reinterpret_cast<decltype(api.getBlock)>(target(Profile::regionGetBlock));
		api.getChunk = reinterpret_cast<decltype(api.getChunk)>(target(Profile::regionLoadedChunk));
		if (check(Profile::playerSelectedItem) && check(Profile::isItemStackEmpty)) {
			api.selectedItem = reinterpret_cast<decltype(api.selectedItem)>(target(Profile::playerSelectedItem));
			api.emptyStack = reinterpret_cast<decltype(api.emptyStack)>(target(Profile::isItemStackEmpty));
			mask |= WarpCheck;
		}
	}
	if (terrain && check(Profile::blockPlacementTarget) && check(Profile::baseBlockMayReplace) &&
	    slot(Profile::blockLegacyVtable, Profile::blockMayReplaceSlot, Profile::baseBlockMayReplace) &&
	    slot(Profile::airBlockVtable, Profile::blockMayReplaceSlot, Profile::baseBlockMayReplace) &&
	    check(Profile::gameModeBuild) && check(Profile::survivalBuild) &&
	    check(Profile::playerSelectedItem) && check(Profile::isItemStackEmpty) &&
	    slot(Profile::gameModeVtable, Profile::gameModeBuildSlot, Profile::gameModeBuild) &&
	    slot(Profile::survivalModeVtable, Profile::gameModeBuildSlot, Profile::survivalBuild)) {
		api.selectedItem = reinterpret_cast<decltype(api.selectedItem)>(target(Profile::playerSelectedItem));
		api.emptyStack = reinterpret_cast<decltype(api.emptyStack)>(target(Profile::isItemStackEmpty));
		mask |= Bridge;
		if (api.selectHotbar && check(Profile::getInventoryItem) && slot(Profile::inventoryVtable, Profile::getInventoryItemSlot, Profile::getInventoryItem)) {
			api.inventoryItem = reinterpret_cast<decltype(api.inventoryItem)>(target(Profile::getInventoryItem));
			mask |= Spoof;
		}
		if (check(Profile::actorSetMotion) && slot(Profile::localPlayerVtable, Profile::actorSetMotionSlot, Profile::actorSetMotion)) {
			api.setMotion = reinterpret_cast<decltype(api.setMotion)>(target(Profile::actorSetMotion));
			mask |= Pillar;
		}
	}
	if (terrain && check(Profile::blockHardnessRead) && check(Profile::blockUseLiquidTest) &&
	    check(Profile::gameModeStartMining) && check(Profile::survivalStartMining) && check(Profile::isCreativePlayer) &&
	    slot(Profile::gameModeVtable, Profile::gameModeStartMiningSlot, Profile::gameModeStartMining) &&
	    slot(Profile::survivalModeVtable, Profile::gameModeStartMiningSlot, Profile::survivalStartMining) &&
	    slot(Profile::localPlayerVtable, Profile::creativePlayerSlot, Profile::isCreativePlayer)) {
		api.creative = reinterpret_cast<decltype(api.creative)>(target(Profile::isCreativePlayer));
		if (check(Profile::blockVisualNameStore)) mask |= BreakSpecific;
		void* original = nullptr;
		auto* start = target(Profile::gameModeStartMining);
		if (HookLifetime::create(start, reinterpret_cast<void*>(&onStartMining), &original) == MH_OK) {
			api.originalStart = reinterpret_cast<StartMining>(original);
			if (MH_EnableHook(start) == MH_OK)
				mask |= Area;
		}
	}
	if (check(Profile::gameModeContinueMining) && check(Profile::miningRateCall) && check(Profile::miningProgressAdd) &&
	    slot(Profile::gameModeVtable, Profile::gameModeContinueMiningSlot, Profile::gameModeContinueMining) &&
	    slot(Profile::survivalModeVtable, Profile::gameModeContinueMiningSlot, Profile::gameModeContinueMining)) {
		void* original = nullptr;
		auto* progress = target(Profile::miningProgressAdd);
		if (HookLifetime::create(progress, reinterpret_cast<void*>(&miningProgressDetour), &original) == MH_OK) {
			bindMiningProgressBridge(&speedUpMining, original);
			if (MH_EnableHook(progress) == MH_OK)
				mask |= Fast;
		}
	}
	bound.store(mask, std::memory_order_release);
}

}  // namespace Horion::Win32::NativeWorldTools
