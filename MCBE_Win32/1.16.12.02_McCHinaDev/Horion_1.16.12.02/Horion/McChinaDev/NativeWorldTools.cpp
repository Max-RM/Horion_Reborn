#include "NativeWorldTools.h"

#include "NativeConstruction.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::McChinaDev::NativeWorldTools {
namespace {

using namespace Win32;

using StartMining = bool(__thiscall*)(void*, const BlockPosition*, std::uint8_t, bool*);
using Build = bool(__thiscall*)(void*, const BlockPosition*, std::uint8_t);
using MayReplace = bool(__thiscall*)(const void*, const void*, const BlockPosition*);

struct WorldApi {
	const std::uint8_t* base = nullptr;
	PlayingWorld playingWorld = nullptr;
	const void*(__thiscall* getBlock)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* getChunk)(const void*, const std::array<int, 2>*) = nullptr;
	void(__thiscall* availableChunk)(const void*, GameSharedReference*, const std::array<int, 2>*) = nullptr;
	const void*(__thiscall* selectedItem)(const void*) = nullptr;
	bool(__thiscall* emptyStack)(const void*) = nullptr;
	const void*(__thiscall* inventoryItem)(const void*, int) = nullptr;
	void(__cdecl* selectHotbar)(void*, int) = nullptr;
	void(__thiscall* setMotion)(void*, const Position*) = nullptr;
	bool(__thiscall* creative)(const void*) = nullptr;
	std::uint8_t(__thiscall* permission)(const void*) = nullptr;
	float(__thiscall* attackAnimation)(const void*, float) = nullptr;
	StartMining originalStart = nullptr;
} api;

enum Feature : unsigned {
	Bridge = 1, Pillar = 2, Area = 4, Fast = 8, Spoof = 16, ChestAura = 32, NoSwing = 64,
	TargetedBreak = 128, WarpTerrain = 256, SurveyTerrain = 512, ConstructionProbe = 1024
};
std::atomic<unsigned> bindings{0};
std::atomic<bool> stopped{false}, sawBridge{false}, sawPillar{false}, sawSlot{false}, sawArea{false}, sawFast{false};
std::atomic<bool> hideSwing{false};
std::atomic<bool> sawTargetedBreak{false};
std::atomic<int> areaChoice{0}, speed{0};
constexpr int veinBit = 0x100;

struct AreaRequest {
	BuildContext world;
	const void* mode;
	AreaTarget target;
	ULONGLONG expires;
};

std::mutex areaMutex;
std::optional<AreaRequest> pendingArea;

struct TickState {
	BuildContext world{};
	const void* mode = nullptr;
	AreaSweep sweep, targeted;
	ULONGLONG nextScan = 0, nextPlacement = 0, nextTargetScan = 0;
};
static_assert(std::is_trivially_destructible_v<TickState>);
thread_local TickState tickState;
thread_local bool sweeping = false;

struct ChestAim {
	BuildContext world{};
	std::optional<BlockPosition> last;
	ULONGLONG next = 0;
};
static_assert(std::is_trivially_destructible_v<ChestAim>);
thread_local ChestAim chestAim;

bool hasVtable(const void* object, std::uint32_t rva) { return hasNativeVtable(api.base, object, rva); }

bool validMode(const void* mode) {
	return hasVtable(mode, Profile::gameModeVtable) || hasVtable(mode, Profile::survivalModeVtable);
}

void* playerMode(const void* player) {
	if (!hasVtable(player, Profile::localPlayerVtable)) return nullptr;
	auto* mode = field<void*>(player, Profile::playerGameModeOffset);
	return validMode(mode) && field<const void*>(mode, Profile::gameModePlayerOffset) == player ? mode : nullptr;
}

BuildContext worldForMode(const void* mode) {
	if (!validMode(mode)) return {};
	const auto* player = field<const void*>(mode, Profile::gameModePlayerOffset);
	return playerMode(player) == mode ? api.playingWorld(player) : BuildContext{};
}

template <typename Method>
Method virtualMethod(const void* object, std::uint32_t slot) {
	return field<Method>(field<const void*>(object, 0), slot * sizeof(void*));
}

struct Cell {
	const void* state = nullptr;
	const void* legacy = nullptr;
	const void* material = nullptr;
};

Cell inspect(const void* region, const BlockPosition& position) {
	if (!region || !validWorldCell(position) || position[1] >= field<std::int16_t>(region, Profile::regionHeightOffset)) return {};
	const auto chunkCoordinate = [](int block) { return block >= 0 ? block / 16 : -((15 - block) / 16); };
	const std::array<int, 2> chunk{chunkCoordinate(position[0]), chunkCoordinate(position[2])};
	if (!api.getChunk(region, &chunk)) return {};
	const auto* state = api.getBlock(region, &position);
	if (!hasVtable(state, Profile::blockVtable)) return {};
	const auto* holder = field<const void*>(state, Profile::blockLegacyOffset);
	const auto* legacy = holder ? field<const void*>(holder, 0) : nullptr;
	return legacy ? Cell{state, legacy, field<const void*>(legacy, Profile::blockMaterialOffset)} : Cell{};
}

bool openAimedChest(const BuildContext& world, bool playing, int range) {
	using namespace Profile;
	if (!range || !world.level) {
		if (chestAim.world.level) chestAim = {};
		return false;
	}
	if (!NativeConstruction::sameWorld(world, chestAim.world)) chestAim = {world};
	if (!playing) return false;
	const auto* hit = static_cast<const std::uint8_t*>(world.level) + levelSolidHitOffset;
	if (field<int>(hit, hitTypeOffset) != 0) {
		chestAim.last.reset();
		return false;
	}
	const auto pos = field<BlockPosition>(hit, hitBlockOffset);
	if (chestAim.last == pos) return false;
	chestAim.last.reset();
	const auto now = GetTickCount64();
	const auto face = field<std::uint8_t>(hit, hitFaceOffset);
	const float distance = std::hypot(pos[0] + .5f - world.feet.x, pos[1] + .5f - field<float>(world.player, actorFeetYOffset),
	                                  pos[2] + .5f - world.feet.z);
	if (now < chestAim.next || face > 5 || !(distance <= float(std::clamp(range, 1, 10)))) return false;
	const auto* region = Native::actorRegion(api.base, world.player);
	if (!hasVtable(inspect(region, pos).legacy, chestBlockVtable)) return false;
	const auto* hand = api.selectedItem(world.player);
	if (!hasVtable(hand, itemStackVtable) || !api.emptyStack(hand) || !api.creative(world.player) ||
	    !field<const void*>(world.player, permissionHandlerOffset) || api.permission(world.player) < 1) return false;
	auto* mode = playerMode(world.player);
	if (!mode || stopped.load(std::memory_order_acquire)) return false;
	chestAim.last = pos;
	chestAim.next = now + 750;
	virtualMethod<Build>(mode, gameModeBuildSlot)(mode, &pos, face);
	return true;
}

float __fastcall onAttackAnimation(const void* actor, void*, float partialTick) {
	if (hideSwing.load(std::memory_order_relaxed) && !stopped.load(std::memory_order_acquire) &&
	    hasVtable(actor, Profile::localPlayerVtable) && api.playingWorld(actor).level) return 0.f;
	return api.attackAnimation(actor, partialTick);
}

PlacementCell placementCell(const void* region, const BlockPosition& position) {
	const auto cell = inspect(region, position);
	if (!cell.material) return PlacementCell::Unknown;
	if (hasVtable(cell.legacy, Profile::airBlockVtable)) return PlacementCell::Replaceable;
	const auto mayReplace = virtualMethod<MayReplace>(cell.legacy, Profile::blockMayReplaceSlot);
	const auto rva = reinterpret_cast<std::uintptr_t>(mayReplace) - reinterpret_cast<std::uintptr_t>(api.base);
	if (rva < Profile::textRva || rva - Profile::textRva >= Profile::textSize) return PlacementCell::Unknown;
	if (mayReplace(cell.legacy, region, &position)) return PlacementCell::Replaceable;
	return field<std::uint8_t>(cell.material, Profile::materialBlocksMotionOffset) ? PlacementCell::Support : PlacementCell::Obstruction;
}

bool breakable(const Cell& cell, bool automatic) {
	if (!cell.material || hasVtable(cell.legacy, Profile::airBlockVtable) || hasVtable(cell.legacy, Profile::bedrockBlockVtable) ||
	    field<std::uint8_t>(cell.material, Profile::materialLiquidOffset)) return false;
	const auto hardness = field<float>(cell.legacy, Profile::blockHardnessOffset);
	return std::isfinite(hardness) && hardness >= 0.f && (!automatic || field<std::uint8_t>(cell.material, Profile::materialBlocksMotionOffset));
}

struct SweepCall {
	SweepCall() { sweeping = true; }
	~SweepCall() { sweeping = false; }
};

bool blockStack(const void* stack) {
	if (!hasVtable(stack, Profile::itemStackVtable) || api.emptyStack(stack)) return false;
	const auto* holder = field<const void*>(stack, Profile::stackItemOffset);
	const auto* item = holder ? field<const void*>(holder, 0) : nullptr;
	const auto* block = item ? field<const void*>(item, Profile::itemBlockHolderOffset) : nullptr;
	return block && field<const void*>(block, 0);
}

void selectBridgeBlock(const void* player, const void* supplies) {
	auto* client = Native::localPlayerClient(api.base, player);
	const auto* inventory = field<const void*>(supplies, Profile::backingInventoryOffset);
	if (!client || !hasVtable(inventory, Profile::inventoryVtable)) return;
	for (int slot = 0; slot < 9; ++slot) {
		if (!blockStack(api.inventoryItem(inventory, slot))) continue;
		api.selectHotbar(client, slot + 1);
		if (field<int>(supplies, Profile::selectedSlotOffset) == slot && !sawSlot.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Scaffold: selected a block with the native hotbar action.");
		return;
	}
}

void placeBlock(void* mode, const void* region, const BuildContext& world, const WorldToolSettings& settings,
	            bool bridge, bool pillar, bool jumpHeld, ULONGLONG now) {
	const bool tower = pillar && jumpHeld;
	if ((!tower && (!bridge || now < tickState.nextPlacement)) || stopped.load(std::memory_order_acquire)) return;
	auto motion = field<Position>(world.player, Profile::actorMotionOffset);
	if (!std::isfinite(motion.x) || !std::isfinite(motion.y) || !std::isfinite(motion.z) ||
	    (tower ? motion.y <= 0.f : std::hypot(motion.x, motion.z) < .01f)) return;
	const auto* supplies = field<const void*>(world.player, Profile::playerInventoryOffset);
	if (!hasVtable(supplies, Profile::inventoryProxyVtable)) return;
	const bool inHand = blockStack(api.selectedItem(world.player));
	if (!inHand && (tower || !settings.bridgeSpoof || !api.selectHotbar)) return;
	const auto placement = findFootPlacement(world.feet, motion, !tower,
	    [&](const BlockPosition& position) { return placementCell(region, position); });
	if (!placement) return;
	tickState.nextPlacement = now + 50;
	if (!inHand) {
		// The native selection must be visible to the game before using it.
		selectBridgeBlock(world.player, supplies);
		return;
	}
	const auto before = inspect(region, placement->cell).state;
	const auto build = virtualMethod<Build>(mode, Profile::gameModeBuildSlot);
	if (!before || !build(mode, &placement->anchor, placement->face) || stopped.load(std::memory_order_acquire)) return;
	// Opening an interactive support can return success without placing anything.
	if (!NativeConstruction::sameWorld(world, api.playingWorld(world.player))) return;
	const auto after = inspect(region, placement->cell).state;
	if (!after || after == before) return;
	if (tower) {
		motion = field<Position>(world.player, Profile::actorMotionOffset);
		motion.y = std::clamp(settings.pillarMotion, .3f, 1.f);
		if (std::isfinite(motion.x) && std::isfinite(motion.y) && std::isfinite(motion.z))
			api.setMotion(const_cast<void*>(world.player), &motion);
		if (!sawPillar.exchange(true, std::memory_order_relaxed)) Diagnostics::write("Tower: placed a block beneath the local player.");
	} else if (!sawBridge.exchange(true, std::memory_order_relaxed)) {
		Diagnostics::write("Scaffold: placed a held block at the edge.");
	}
}

bool __fastcall onStartMining(void* mode, void*, const BlockPosition* position, std::uint8_t face, bool* destroyed) {
	std::optional<AreaRequest> request;
	const auto choice = areaChoice.load(std::memory_order_relaxed);
	if (choice && !sweeping && !stopped.load(std::memory_order_acquire) && position && face < 6 && validWorldCell(*position)) {
		try {
			const auto world = worldForMode(mode);
			if (world.player && api.creative(world.player)) {
				const auto cell = inspect(Native::actorRegion(api.base, world.player), *position);
				if (breakable(cell, false))
					request = AreaRequest{world, mode, {*position, choice & 0xFF, face, (choice & veinBit) ? cell.state : nullptr}, GetTickCount64() + 1500};
			}
		} catch (...) {
			// Observing a local mining action must not interrupt the game call.
		}
	}
	const bool result = api.originalStart(mode, position, face, destroyed);
	if (result && destroyed && *destroyed && request && !stopped.load(std::memory_order_acquire)) {
		const std::lock_guard lock(areaMutex);
		if (choice == areaChoice.load(std::memory_order_relaxed)) pendingArea = request;
	}
	return result;
}

bool sweepBlocks(void* mode, const void* region, const BuildContext& world, const WorldToolSettings& settings, ULONGLONG now) {
	std::optional<AreaRequest> request;
	{
		const std::lock_guard lock(areaMutex);
		request = std::exchange(pendingArea, std::nullopt);
	}
	auto& sweep = tickState.sweep;
	if (!api.creative(world.player)) {
		sweep.reset();
		return false;
	}
	const auto radius = std::clamp(settings.radius, 1, WorldToolSettings::maxRadius);
	if (sweep.target() && (sweep.target()->automatic != settings.autoDestroy || sweep.target()->radius != radius ||
	    (!settings.autoDestroy && (sweep.target()->match != nullptr) != settings.veinMiner))) sweep.reset();
	if (settings.autoDestroy) {
		const auto center = floorWorldCell(world.feet);
		if (!center) {
			sweep.reset();
			return false;
		}
		const auto movedAway = [&] {
			const auto& origin = sweep.target()->center;
			return std::abs((*center)[0] - origin[0]) > 1 || std::abs((*center)[1] - origin[1]) > 1 || std::abs((*center)[2] - origin[2]) > 1;
		};
		if (!sweep.target() || movedAway() || (sweep.finished() && (now >= tickState.nextScan || sweep.target()->center != *center))) {
			sweep.start({*center, radius, 1, nullptr, true});
			tickState.nextScan = now + 500;
		}
	} else if (request && request->mode == mode && NativeConstruction::sameWorld(request->world, world) && request->expires >= now &&
	           request->target.radius == radius && (request->target.match != nullptr) == settings.veinMiner) {
		sweep.start(request->target);
	}
	if (sweep.finished()) return false;
	const auto target = *sweep.target();
	const auto start = virtualMethod<StartMining>(mode, Profile::gameModeStartMiningSlot);
	const SweepCall guard;
	int attempts = 0;
	for (int examined = 0; examined < 96 && attempts < 4 && !sweep.finished(); ++examined) {
		const auto position = sweep.next();
		if (!canSweepCell(target, position, world.feet)) continue;
		const auto cell = inspect(region, position);
		if (!breakable(cell, target.automatic) || (target.match && cell.state != target.match)) continue;
		if (stopped.load(std::memory_order_acquire)) break;
		bool destroyed = false;
		++attempts;
		if (start(mode, &position, target.face, &destroyed) && destroyed && !sawArea.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Nuker: the native Creative start action confirmed a queued break.");
		if (!NativeConstruction::sameWorld(world, api.playingWorld(world.player)) || playerMode(world.player) != mode) {
			sweep.reset();
			break;
		}
	}
	return attempts != 0;
}

bool breakSelected(void* mode, const void* region, const BuildContext& local, const MiscSettings& settings, ULONGLONG now) {
	if (!api.creative(local.player) || now < tickState.nextTargetScan) return false;
	const auto center = floorWorldCell(local.feet);
	if (!center) return false;
	const int radius = std::clamp(settings.autoBreakRange, 1, WorldToolSettings::maxRadius);
	auto& sweep = tickState.targeted;
	if (!sweep.target() || sweep.finished() || sweep.target()->center != *center || sweep.target()->radius != radius)
		sweep.start({*center, radius, 1, nullptr, true});
	for (int examined = 0; examined < 96 && !sweep.finished(); ++examined) {
		const auto position = sweep.next();
		if (!canSweepCell(*sweep.target(), position, local.feet)) continue;
		const auto cell = inspect(region, position);
		if (!breakable(cell, false)) continue;
		const auto* name = reinterpret_cast<const GameString*>(static_cast<const std::uint8_t*>(cell.legacy) + Profile::blockLegacyNameOffset);
		if (!autoBreakMatches(settings, Native::stringView(name, 80))) continue;
		if (stopped.load(std::memory_order_acquire)) break;
		const SweepCall guard;
		bool destroyed = false;
		const auto start = virtualMethod<StartMining>(mode, Profile::gameModeStartMiningSlot);
		if (start(mode, &position, 1, &destroyed) && destroyed && !sawTargetedBreak.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Fucker: the native Creative action confirmed a selected block break.");
		tickState.nextTargetScan = now + 150;
		return true;
	}
	if (sweep.finished()) tickState.nextTargetScan = now + 400;
	return false;
}

void __cdecl scaleMiningDelta(const void* mode, float* delta) noexcept {
	const auto multiplier = speed.load(std::memory_order_relaxed);
	if (multiplier <= 1 || stopped.load(std::memory_order_acquire)) return;
	const auto adjusted = fasterMiningProgress(*delta, multiplier);
	if (!(adjusted > *delta)) return;
	try {
		if (worldForMode(mode).player) {
			*delta = adjusted;
			if (!sawFast.exchange(true, std::memory_order_relaxed)) Diagnostics::write("InstaBreak: scaled positive local mining progress.");
		}
	} catch (...) {
		// No exception may leave this callback through the native bridge.
	}
}

void* continueMining = nullptr;

// EDI identifies GameMode. The desktop method adds XMM0 to its current progress.
__declspec(naked) void miningProgressDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [esp + 160]
		push eax
		push edi
		call scaleMiningDelta
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueMining]
	}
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
	if (status != MH_OK) Diagnostics::write("World tools: hook at RVA 0x%08X unavailable: %s.", signature.rva, MH_StatusToString(status));
	return status == MH_OK;
}

}  // namespace

bool constructionProbeAvailable() { return (bindings.load(std::memory_order_acquire) & ConstructionProbe) != 0; }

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

int selectedHotbar(const BuildContext& world) {
	if (!api.selectHotbar || !world.level || !world.player) return -1;
	const auto* supplies = field<const void*>(world.player, Profile::playerInventoryOffset);
	if (!hasVtable(supplies, Profile::inventoryProxyVtable)) return -1;
	const int slot = field<int>(supplies, Profile::selectedSlotOffset);
	return slot >= 0 && slot < 9 ? slot : -1;
}

void restoreHotbar(void* client, const BuildContext& world, int slot) {
	if (slot < 0 || slot >= 9 || !world.player || Native::localPlayerClient(api.base, world.player) != client) return;
	const auto selected = selectedHotbar(world);
	if (selected >= 0 && selected != slot) api.selectHotbar(client, slot + 1);
}

Features install(const std::uint8_t* base, PlayingWorld playingWorld) {
	using namespace Profile;
	const auto checked = [base](std::initializer_list<Signature> signatures) {
		for (const auto& signature : signatures)
			if (!Native::matches(base, signature)) return false;
		return true;
	};
	const auto slot = [base](std::uint32_t table, std::uint32_t index, const Signature& method) {
		return Native::matchesVirtual(base, table, index, method);
	};
	api.base = base;
	api.playingWorld = playingWorld;
	if (checked({slot1Registration, slot1Callback, selectHotbar, selectHotbarCall, selectHotbarStore}))
		api.selectHotbar = reinterpret_cast<decltype(api.selectHotbar)>(base + selectHotbar.rva);
	unsigned available = 0;
	if (checked({regionDimensionLoad, dimensionLevelLoad, getDimensionId, constructionDimensionSourceCall, constructionDimensionSource,
	             constructionAvailableChunk, constructionChunkStateCheck, constructionChunkStateAddress, constructionChunkReferenceReturn})) {
		api.availableChunk = reinterpret_cast<decltype(api.availableChunk)>(base + constructionAvailableChunk.rva);
		available |= ConstructionProbe;
	}
	if (slot(mobVtable, attackAnimationSlot, mobAttackAnimation) && slot(localPlayerVtable, attackAnimationSlot, mobAttackAnimation) &&
	    hook(mobAttackAnimation, &onAttackAnimation, api.attackAnimation)) available |= NoSwing;
	const bool ownedMode = checked({gameModeOwner, playerGameModeStore});
	const bool terrain = ownedMode && checked({regionChunkCall, regionLoadedChunk, blockMaterialLoad, actorFeetStore, materialBlocksMotion}) &&
	                     slot(regionVtable, getBlockSlot, getRegionBlock) && slot(blockVtable, blockLegacySlot, useBlockLegacy);
	if (terrain) {
		api.getBlock = reinterpret_cast<decltype(api.getBlock)>(base + getRegionBlock.rva);
		api.getChunk = reinterpret_cast<decltype(api.getChunk)>(base + regionLoadedChunk.rva);
		available |= SurveyTerrain;
		const bool creative = slot(localPlayerVtable, creativePlayerSlot, isCreativePlayer);
		if (creative) api.creative = reinterpret_cast<decltype(api.creative)>(base + isCreativePlayer.rva);
		const bool useBlock = checked({playerSelectedItem, inventorySelectedItem, isItemStackEmpty}) &&
		                      slot(gameModeVtable, gameModeBuildSlot, gameModeBuild) && slot(survivalModeVtable, gameModeBuildSlot, survivalBuild);
		if (useBlock) {
			api.selectedItem = reinterpret_cast<decltype(api.selectedItem)>(base + playerSelectedItem.rva);
			api.emptyStack = reinterpret_cast<decltype(api.emptyStack)>(base + isItemStackEmpty.rva);
			available |= WarpTerrain;
			if (creative && checked({chestBlockStore, getSolidHit, permissionPointer, permissionByte}) &&
			    slot(localPlayerVtable, commandPermissionSlot, getCommandPermission)) {
				api.permission = reinterpret_cast<decltype(api.permission)>(base + getCommandPermission.rva);
				available |= ChestAura;
			}
		}
		if (useBlock && checked({actorMotionStore}) && slot(blockItemVtable, blockItemPropertySlot, itemBlockHolderLoad) &&
		    slot(blockLegacyVtable, blockMayReplaceSlot, baseBlockMayReplace) && slot(airBlockVtable, blockMayReplaceSlot, baseBlockMayReplace)) {
			available |= Bridge;
			if (slot(localPlayerVtable, actorSetMotionSlot, actorSetMotion)) {
				api.setMotion = reinterpret_cast<decltype(api.setMotion)>(base + actorSetMotion.rva);
				available |= Pillar;
			}
			if (api.selectHotbar && slot(inventoryVtable, inventoryItemSlot, getInventoryItem)) {
				api.inventoryItem = reinterpret_cast<decltype(api.inventoryItem)>(base + getInventoryItem.rva);
				available |= Spoof;
			}
		}
		if (creative && checked({blockHardnessRead, materialIsLiquid}) &&
		    slot(gameModeVtable, gameModeStartMiningSlot, gameModeStartMining) && slot(survivalModeVtable, gameModeStartMiningSlot, survivalStartMining)) {
			if (hook(gameModeStartMining, &onStartMining, api.originalStart)) available |= Area;
			if (checked({blockLegacyNameStore})) available |= TargetedBreak;
		}
	}
	if (ownedMode && checked({miningProgressInput, miningProgressAdd}) && slot(gameModeVtable, gameModeContinueMiningSlot, gameModeContinueMining) &&
	    slot(survivalModeVtable, gameModeContinueMiningSlot, gameModeContinueMining) && hook(miningProgressAdd, &miningProgressDetour, continueMining))
		available |= Fast;
	bindings.store(available, std::memory_order_release);
	return {bool(available & Bridge), bool(available & Pillar), bool(available & Area), bool(available & Fast), bool(available & Spoof),
	        bool(available & ChestAura), bool(available & NoSwing), bool(available & TargetedBreak), bool(available & WarpTerrain),
	        bool(available & SurveyTerrain)};
}

void configure(const WorldToolSettings& settings, bool swingAnim) {
	if (stopped.load(std::memory_order_acquire)) return;
	const auto available = bindings.load(std::memory_order_acquire);
	hideSwing.store((available & NoSwing) && swingAnim, std::memory_order_relaxed);
	const auto radius = std::clamp(settings.radius, 1, WorldToolSettings::maxRadius);
	const int choice = (available & Area) && settings.area && !settings.autoDestroy ? radius | (settings.veinMiner ? veinBit : 0) : 0;
	if (areaChoice.exchange(choice, std::memory_order_relaxed) != choice) {
		const std::lock_guard lock(areaMutex);
		pendingArea.reset();
	}
	speed.store((available & Fast) && settings.fastBreak ? settings.breakSpeed : 0, std::memory_order_relaxed);
}

bool safeFooting(const BuildContext& world, const BlockPosition& support, bool onlyHand) {
	const auto available = bindings.load(std::memory_order_acquire);
	if (!(available & SurveyTerrain) || !world.level || !world.player || !world.localServer ||
	    !validWorldCell(support) || support[1] > 253) return false;
	if (onlyHand) {
		if (!(available & WarpTerrain) || !hasVtable(field<const void*>(world.player, Profile::playerInventoryOffset), Profile::inventoryProxyVtable)) return false;
		const auto* item = api.selectedItem(world.player);
		if (!hasVtable(item, Profile::itemStackVtable) || !api.emptyStack(item)) return false;
	}
	const auto* region = Native::actorRegion(api.base, world.player);
	const auto block = inspect(region, support);
	return block.material && field<std::uint8_t>(block.material, Profile::materialBlocksMotionOffset) &&
	       hasVtable(inspect(region, {support[0], support[1] + 1, support[2]}).legacy, Profile::airBlockVtable) &&
	       hasVtable(inspect(region, {support[0], support[1] + 2, support[2]}).legacy, Profile::airBlockVtable);
}

bool clearSurveySpace(const BuildContext& world, Position feet) {
	if (!(bindings.load(std::memory_order_acquire) & SurveyTerrain) || !world.level || !world.player || !world.localServer) return false;
	const auto* region = Native::actorRegion(api.base, world.player);
	for (const float x : {feet.x - .31f, feet.x + .31f}) {
		for (const float z : {feet.z - .31f, feet.z + .31f}) {
			const auto bottom = floorWorldCell({x, feet.y + .01f, z});
			const auto top = floorWorldCell({x, feet.y + 1.79f, z});
			if (!bottom || !top) return false;
			for (auto cell = *bottom; cell[1] <= (*top)[1]; ++cell[1]) {
				if (!hasVtable(inspect(region, cell).legacy, Profile::airBlockVtable)) return false;
			}
		}
	}
	return true;
}

void tick(const BuildContext& world, bool playing, bool jumpHeld, const WorldToolSettings& settings, int chestRange,
          const MiscSettings& misc) {
	const auto available = bindings.load(std::memory_order_acquire);
	if (!stopped.load(std::memory_order_acquire) && openAimedChest(world, playing, (available & ChestAura) ? chestRange : 0)) return;
	const bool bridge = (available & Bridge) && settings.bridge;
	const bool pillar = (available & Pillar) && settings.pillar;
	const bool area = (available & Area) && settings.area;
	const bool targeted = (available & TargetedBreak) && misc[MiscModule::Fucker] && Native::hostedLevel(api.base, world.localServer);
	if (!playing || (!bridge && !pillar && !area && !targeted) || stopped.load(std::memory_order_acquire)) {
		if (tickState.world.player || areaChoice.load(std::memory_order_relaxed)) {
			tickState = {};
			const std::lock_guard lock(areaMutex);
			pendingArea.reset();
		}
		return;
	}
	auto* mode = playerMode(world.player);
	if (!NativeConstruction::sameWorld(world, tickState.world) || tickState.mode != mode) {
		tickState = {};
		tickState.world = world;
		tickState.mode = mode;
	}
	const auto* region = Native::actorRegion(api.base, world.player);
	const auto position = Native::actorPosition(world.player);
	if (!mode || !region || !position) {
		tickState.sweep.reset();
		tickState.targeted.reset();
		return;
	}
	auto local = world;
	local.feet = {position->x, field<float>(world.player, Profile::actorFeetYOffset), position->z};
	if (!std::isfinite(local.feet.y)) return;
	const auto now = GetTickCount64();
	if (!area) tickState.sweep.reset();
	else if (sweepBlocks(mode, region, local, settings, now)) return;
	if (!targeted) tickState.targeted.reset();
	else if (breakSelected(mode, region, local, misc, now)) return;
	if (bridge || pillar) placeBlock(mode, region, local, settings, bridge, pillar, jumpHeld, now);
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

}  // namespace Horion::McChinaDev::NativeWorldTools
