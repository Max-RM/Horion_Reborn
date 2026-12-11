#include "NativeMovement.h"

#include "NativeConstruction.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::McChinaDev::NativeMovement {
namespace {

using namespace Win32;
using ReadBool = bool(__thiscall*)(const void*);
using SetBool = void(__thiscall*)(void*, bool);
using SetVector = void(__thiscall*)(void*, const Position*);
using Fall = std::uintptr_t(__thiscall*)(void*, float);
using Knockback = std::uintptr_t(__thiscall*)(void*, const void*, int, float, float, float, float, float);
using WebContact = std::uintptr_t(__thiscall*)(void*, void*, const BlockPosition*, void*);
using Bounds = std::array<Position, 2>;

struct MovementApi {
	const std::uint8_t* base = nullptr;
	SetVector motion = nullptr, position = nullptr;
	ReadBool grounded = nullptr, water = nullptr, lava = nullptr, alive = nullptr, sleeping = nullptr;
	ReadBool sneaking = nullptr, sprinting = nullptr;
	ReadBool creative = nullptr;
	SetBool sneak = nullptr, sprint = nullptr;
	void(__thiscall* jump)(void*) = nullptr;
	void*(__thiscall* originalClimb)(void*) = nullptr;
	float(__thiscall* originalJumpPower)(const void*) = nullptr;
	float(__thiscall* originalStepHeight)(const void*) = nullptr;
	Fall originalClientFall = nullptr, originalHostFall = nullptr;
	Knockback originalKnockback = nullptr;
	WebContact originalWeb = nullptr;
	int(__thiscall* useTime)(const void*) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* chunk)(const void*, const std::array<int, 2>*) = nullptr;
} api;

std::atomic<std::uint32_t> bindings{0}, selected{0};
std::atomic<bool> stopping{false};
std::atomic<float> jumpPower{1.f}, stepHeight{1.f}, knockbackXZ{0.f}, knockbackY{0.f};

struct Scope {
	BuildContext world{};
	const void* host = nullptr;
	std::uint64_t id = 0;
	ULONGLONG expires = 0;
	bool phase = false;
};
SRWLOCK scopeLock = SRWLOCK_INIT;
Scope activeScope;

struct SafePose {
	Position position;
	BlockPosition feet;
};

struct PhaseExit {
	SafePose origin;
	Bounds bounds;
	std::uint64_t actorId;
};

struct Session {
	const void* client = nullptr;
	BuildContext world{};
	MovementMemory motion;
	bool ownsSneak = false, ownsSprint = false;
	std::optional<SafePose> safePose;
	std::optional<PhaseExit> phase;
	std::optional<PathGoal> goal;
	std::vector<BlockPosition> route;
	RouteProgress progress;
};

std::mutex sessionMutex;
std::condition_variable movementIdle;
Session session;

bool hasTable(const void* object, std::uint32_t table) { return hasNativeVtable(api.base, object, table); }

bool enabled(MoveModule module) {
	return !stopping.load(std::memory_order_acquire) && (selected.load(std::memory_order_acquire) & moveBit(module));
}

void publish(Scope scope) {
	AcquireSRWLockExclusive(&scopeLock);
	activeScope = scope;
	ReleaseSRWLockExclusive(&scopeLock);
}

bool withinScope(const void* actor, bool phaseOnly = false) {
	AcquireSRWLockShared(&scopeLock);
	const auto scope = activeScope;
	ReleaseSRWLockShared(&scopeLock);
	if (!actor || !scope.host || GetTickCount64() >= scope.expires || (phaseOnly && !scope.phase)) return false;
	const bool local = actor == scope.world.player && hasTable(actor, Profile::localPlayerVtable);
	if (local && scope.id && scope.id != UINT64_MAX && field<std::uint64_t>(actor, Profile::actorUniqueIdOffset) != scope.id) return false;
	if (!local && (!hasTable(actor, Profile::serverPlayerVtable) || !scope.id || scope.id == UINT64_MAX ||
	               field<std::uint64_t>(actor, Profile::actorUniqueIdOffset) != scope.id)) return false;
	const auto* level = local ? scope.world.level : scope.host;
	if (field<const void*>(actor, Profile::actorLevelOffset) != level) return false;
	const auto* dimension = Native::regionDimension(api.base, Native::actorRegion(api.base, actor));
	return dimension && field<const void*>(dimension, Profile::dimensionLevelOffset) == level &&
	       field<int>(dimension, Profile::dimensionIdOffset) == scope.world.dimension;
}

void* __fastcall onClimb(void* actor, void*) {
	auto* result = api.originalClimb(actor);
	if (enabled(MoveModule::FastLadder) && withinScope(actor)) {
		auto motion = field<Position>(actor, Profile::actorMotionOffset);
		motion.y = .6f;
		api.motion(actor, &motion);
	}
	return result;
}

float __fastcall onJumpPower(const void* actor, void*) {
	const auto requested = jumpPower.load(std::memory_order_relaxed);
	return std::isfinite(requested) && enabled(MoveModule::HighJump) && withinScope(actor) ? requested : api.originalJumpPower(actor);
}

const void* proxyPlayer(const void* proxy) {
	return hasTable(proxy, Profile::directPlayerMovementProxyVtable) || hasTable(proxy, Profile::clientPlayerMovementProxyVtable)
	       ? field<const void*>(proxy, Profile::movementProxyActorOffset) : nullptr;
}

float __fastcall onStepHeight(const void* proxy, void*) {
	const auto caller = _ReturnAddress();
	const auto original = api.originalStepHeight(proxy);
	using namespace Profile;
	if (!enabled(MoveModule::Step) || (caller != api.base + stepProbeReturn && caller != api.base + stepTestReturn &&
	    caller != api.base + stepFirstReturn && caller != api.base + stepSecondReturn) ||
	    !std::isfinite(original) || original < 0.f || !withinScope(proxyPlayer(proxy))) return original;
	return std::max(original, stepHeight.load(std::memory_order_relaxed));
}

float fallDistance(const void* actor, float distance) {
	return distance > 0.f && std::isfinite(distance) && enabled(MoveModule::NoFall) && withinScope(actor) ? 0.f : distance;
}

std::uintptr_t __fastcall onClientFall(void* actor, void*, float distance) {
	return api.originalClientFall(actor, fallDistance(actor, distance));
}

std::uintptr_t __fastcall onHostFall(void* actor, void*, float distance) {
	return api.originalHostFall(actor, fallDistance(actor, distance));
}

std::uintptr_t __fastcall onKnockback(void* actor, void*, const void* source, int damage, float dx, float dz, float strength, float up, float limit) {
	const bool tune = enabled(MoveModule::Velocity) && withinScope(actor);
	const auto previous = tune ? field<Position>(actor, Profile::actorMotionOffset) : Position{};
	const auto result = api.originalKnockback(actor, source, damage, dx, dz, strength, up, limit);
	if (tune && enabled(MoveModule::Velocity) && withinScope(actor)) {
		const auto linear = knockbackXZ.load(std::memory_order_relaxed);
		const auto height = knockbackY.load(std::memory_order_relaxed);
		if (linear == 1.f && height == 1.f) return result;
		const auto velocity = scaledKnockback(previous, field<Position>(actor, Profile::actorMotionOffset),
		    linear, height);
		api.motion(actor, &velocity);
	}
	return result;
}

std::uintptr_t __fastcall onWeb(void* web, void*, void* region, const BlockPosition* cell, void* actor) {
	if (enabled(MoveModule::NoWeb) && hasTable(web, Profile::webBlockVtable) && withinScope(actor)) return 0;
	return api.originalWeb(web, region, cell, actor);
}

void leavePhase(const void* client, const BuildContext& world);

void releaseInput(void* player, bool keepSneak, bool keepSprint, const MovementInput& input) {
	if (session.ownsSneak && !keepSneak) {
		if (player && !input.sneak && api.sneaking(player)) api.sneak(player, false);
		session.ownsSneak = false;
	}
	if (session.ownsSprint && !keepSprint) {
		if (player && !input.sprint && api.sprinting(player)) api.sprint(player, false);
		session.ownsSprint = false;
	}
	movementIdle.notify_all();
}

bool useWorld(const void* client, const BuildContext& world, const MovementInput& input = {}) {
	if (session.client == client && NativeConstruction::sameWorld(world, session.world)) return false;
	const bool hadRoute = session.goal.has_value();
	publish({});
	leavePhase(client, world);
	// Only the currently observed player may receive a release of owned input.
	auto* live = session.client == client && session.world.localServer == world.localServer && session.world.player == world.player ?
	             const_cast<void*>(world.player) : nullptr;
	releaseInput(live, false, false, input);
	session = {};
	session.client = client;
	session.world = world;
	return hadRoute;
}

void clearRoute() {
	session.goal.reset();
	session.route.clear();
	session.progress = {};
}

bool loaded(const void* region, const BlockPosition& pos) {
	if (!region || !validWorldCell(pos) || pos[1] >= field<std::int16_t>(region, Profile::regionHeightOffset)) return false;
	const std::array<int, 2> chunk{pos[0] >> 4, pos[2] >> 4};
	return api.chunk(region, &chunk) != nullptr;
}

WalkCell walkCell(const void* region, const BlockPosition& pos) {
	if (!loaded(region, pos)) return WalkCell::Unknown;
	const auto* state = api.block(region, &pos);
	const auto* holder = hasTable(state, Profile::blockVtable) ? field<const void*>(state, Profile::blockLegacyOffset) : nullptr;
	const auto* legacy = holder ? field<const std::uint8_t*>(holder, 0) : nullptr;
	if (!legacy) return WalkCell::Unknown;
	if (hasTable(legacy, Profile::airBlockVtable)) return WalkCell::Free;
	const auto* material = field<const void*>(legacy, Profile::blockMaterialOffset);
	if (!material) return WalkCell::Unknown;
	const auto name = Native::stringView(reinterpret_cast<const GameString*>(legacy + Profile::blockLegacyNameOffset), 80);
	if (name.empty() || field<std::uint8_t>(material, Profile::materialLiquidOffset) || name.find("fire") != name.npos ||
	    name.find("cactus") != name.npos || name.find("magma") != name.npos) return WalkCell::Unsafe;
	return field<std::uint8_t>(material, Profile::materialBlocksMotionOffset) ? WalkCell::Support : WalkCell::Unsafe;
}

std::optional<BlockPosition> feetCell(Position feet) {
	feet.y += .015f;
	return floorWorldCell(feet);
}

bool aboveVoid(const void* region, Position feet) {
	if (feet.y < 0.f) return true;
	const auto cell = feetCell(feet);
	if (!cell) return false;
	for (auto p = *cell; p[1] >= 0; --p[1]) if (walkCell(region, p) != WalkCell::Free) return false;
	return true;
}

void stopMotion(void* player) {
	const Position zero{};
	api.motion(player, &zero);
	const float noFall = 0.f;
	std::memcpy(static_cast<std::uint8_t*>(player) + Profile::actorFallDistanceOffset, &noFall, sizeof(noFall));
}

bool restoreSafePose(void* player, const void* region) {
	if (!session.safePose || !walkable(session.safePose->feet, [&](const auto& p) { return walkCell(region, p); })) return false;
	api.position(player, &session.safePose->position);
	stopMotion(player);
	return true;
}

using CellBounds = std::array<BlockPosition, 2>;

std::optional<CellBounds> bodyCells(const Bounds& body, Position shift = {}) {
	const auto lo = floorWorldCell({body[0].x + shift.x + .002f, body[0].y + shift.y + .015f, body[0].z + shift.z + .002f});
	const auto hi = floorWorldCell({body[1].x + shift.x - .002f, body[1].y + shift.y - .002f, body[1].z + shift.z - .002f});
	if (!lo || !hi) return {};
	for (unsigned axis = 0; axis < 3; ++axis) if ((*hi)[axis] < (*lo)[axis] || (*hi)[axis] - (*lo)[axis] > 2) return {};
	return CellBounds{*lo, *hi};
}

bool clearBody(const void* region, const Bounds& body) {
	const auto cells = bodyCells(body);
	if (!cells) return false;
	const auto& lo = (*cells)[0];
	const auto& hi = (*cells)[1];
	for (int x = lo[0]; x <= hi[0]; ++x)
		for (int y = lo[1]; y <= hi[1]; ++y)
			for (int z = lo[2]; z <= hi[2]; ++z)
				if (walkCell(region, {x, y, z}) != WalkCell::Free) return false;
	return true;
}

bool loadedBody(const void* region, const Bounds& body, Position shift) {
	const auto cells = bodyCells(body, shift);
	if (!cells) return false;
	const auto& lo = (*cells)[0];
	const auto& hi = (*cells)[1];
	for (int x : {lo[0], hi[0]})
		for (int z : {lo[2], hi[2]})
			if (!loaded(region, {x, hi[1], z})) return false;
	return true;
}

bool safePhaseOrigin(const void* region, const PhaseExit& saved) {
	return walkable(saved.origin.feet, [&](const auto& p) { return walkCell(region, p); }) && clearBody(region, saved.bounds);
}

// Called under sessionMutex. The old scope is retired before this write, and a
// world change never applies the saved position to a new actor or dimension.
void leavePhase(const void* client, const BuildContext& world) {
	const auto saved = std::exchange(session.phase, std::nullopt);
	if (!saved) return;
	movementIdle.notify_all();
	if (client != session.client || !NativeConstruction::sameWorld(world, session.world) ||
	    !hasTable(world.player, Profile::localPlayerVtable) || field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset) != saved->actorId ||
	    !Native::hostedLevel(api.base, world.localServer) || !api.alive(world.player)) return;
	auto* player = const_cast<void*>(world.player);
	const auto* region = Native::actorRegion(api.base, player);
	if (!clearBody(region, field<Bounds>(player, Profile::actorBoundsOffset)) && safePhaseOrigin(region, *saved))
		api.position(player, &saved->origin.position);
	stopMotion(player);
}

void __cdecl collisionFlag(const void* proxy, const Position* displacement, std::uint32_t* result) noexcept {
	if (!(*result & 0xFFu) || !enabled(MoveModule::Spectator)) return;
	const auto* actor = proxyPlayer(proxy);
	if (!withinScope(actor, true) || !api.creative(actor)) return;
	const auto delta = *displacement;
	if (!(std::abs(delta.x) <= 1.f && std::abs(delta.y) <= 1.f && std::abs(delta.z) <= 1.f)) return;
	if (loadedBody(Native::actorRegion(api.base, actor), field<Bounds>(actor, Profile::actorBoundsOffset), delta))
		*result &= ~0xFFu;
}

void* continueCollision = nullptr;
enum { deltaFrameSlot = Profile::moveDeltaFrameOffset };

// EDI is the Player movement proxy and the native displacement is already
// normalized in the current frame. The trampoline replays the original branch.
__declspec(naked) void collisionDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea edx, [eax + 28]
		push edx
		lea edx, [ebp - deltaFrameSlot]
		push edx
		push edi
		call collisionFlag
		add esp, 12
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueCollision]
	}
}

bool __cdecl hideInsideBlockOverlay(const void* actor) noexcept {
	return enabled(MoveModule::Spectator) && hasTable(actor, Profile::localPlayerVtable) &&
	       withinScope(actor, true) && api.creative(actor);
}

void* continueBlockOverlay = nullptr;
const void* finishBlockOverlay = nullptr;
enum { overlayActorSlot = Profile::insideBlockOverlayActorOffset };

// EBX holds the original argument frame after stack alignment. The verified
// draw path has not changed render color or created the overlay texture yet.
__declspec(naked) void insideBlockOverlayDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		push dword ptr [ebx + overlayActorSlot]
		call hideInsideBlockOverlay
		add esp, 4
		test al, al
		jnz skipBlockOverlay
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueBlockOverlay]
	skipBlockOverlay:
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [finishBlockOverlay]
	}
}

TickResult endRoute(std::string_view notice) {
	clearRoute();
	return {notice, true};
}

TickResult routeTick(void* player, Position feet, const void* region, bool grounded, const MovementInput& input) {
	if (input.manualMovement()) return endRoute("FollowPath stopped by manual movement.");
	const auto probe = [region](const auto& p) { return walkCell(region, p); };
	if (session.route.empty()) {
		if (!grounded) return {};
		const auto cell = feetCell(feet);
		std::map<BlockPosition, WalkCell> cache;
		if (cell) session.route = findWalkingPath(*cell, *session.goal, [&](const auto& p) {
			if (const auto it = cache.find(p); it != cache.end()) return it->second;
			return cache.emplace(p, probe(p)).first->second;
		});
		if (session.route.empty()) return endRoute("FollowPath: no safe route in nearby loaded blocks.");
	}
	const auto move = advanceWalkingRoute(session.route, session.progress, feet, grounded, input, probe);
	if (move.status == RouteStatus::Waiting) return {};
	if (move.status == RouteStatus::Manual) return endRoute("FollowPath stopped by manual movement.");
	if (move.jump) api.jump(player);
	auto motion = field<Position>(player, Profile::actorMotionOffset);
	motion.x = move.x;
	motion.z = move.z;
	api.motion(player, &motion);
	if (move.status == RouteStatus::Arrived) return endRoute("FollowPath: arrived.");
	if (move.status == RouteStatus::Changed) return endRoute("FollowPath: a block on the route changed.");
	if (move.status == RouteStatus::Blocked) return endRoute("FollowPath: movement was blocked.");
	return {};
}

std::string_view nextWord(std::string_view& rest) {
	constexpr std::string_view whitespace = " \t\r\n";
	rest.remove_prefix(std::min(rest.size(), rest.find_first_not_of(whitespace)));
	const auto word = rest.substr(0, rest.find_first_of(whitespace));
	rest.remove_prefix(word.size());
	return word;
}

bool readCoordinate(std::string_view word, int& output) {
	if (!word.empty() && word.front() == '+') word.remove_prefix(1);
	if (word.empty()) return false;
	const auto end = word.data() + word.size();
	const auto parsed = std::from_chars(word.data(), end, output);
	return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::optional<Position> feetOf(const void* player) {
	auto feet = Native::actorPosition(player);
	if (!feet) return {};
	feet->y = field<float>(player, Profile::actorFeetYOffset);
	return std::isfinite(feet->y) ? feet : std::nullopt;
}

}  // namespace

std::uint32_t install(const std::uint8_t* base) {
	using namespace Profile;
	const auto checked = [base](std::initializer_list<Signature> signatures) {
		for (const auto& sig : signatures) if (!Native::matches(base, sig)) return false;
		return true;
	};
	const auto slot = [base](std::uint32_t table, std::uint32_t index, const Signature& method) {
		return Native::matchesVirtual(base, table, index, method);
	};
	const auto local = [&](std::uint32_t index, const Signature& method) { return slot(localPlayerVtable, index, method); };
	const auto host = [&](std::uint32_t index, const Signature& method) { return slot(serverPlayerVtable, index, method); };
	const auto bind = [base](auto& function, const Signature& method) {
		function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(base + method.rva);
	};
	const auto hook = [base](const Signature& method, auto detour, auto& original) {
		auto* target = const_cast<std::uint8_t*>(base + method.rva);
		void* trampoline = nullptr;
		auto status = HookLifetime::create(target, reinterpret_cast<void*>(detour), &trampoline);
		if (status == MH_OK) {
			original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(trampoline);
			status = MH_EnableHook(target);
		}
		if (status != MH_OK) Diagnostics::write("Movement hook at RVA 0x%08X: %s.", method.rva, MH_StatusToString(status));
		return status == MH_OK;
	};
	if (!checked({actorMotionStore, actorFeetStore, serverLevelOwner, getMinecraftLevel,
	              getActorRegion, regionDimensionLoad, dimensionLevelLoad, actorUniqueIdAccess}) ||
	    !local(actorSetMotionSlot, actorSetMotion) || !local(actorGroundSlot, actorOnGround) ||
	    !local(actorWaterSlot, actorInWater) || !local(actorLavaSlot, actorInLava) ||
	    !local(actorAliveSlot, mobAlive) || !local(playerSleepingSlot, playerSleeping)) return 0;
	api.base = base;
	bind(api.motion, actorSetMotion);
	bind(api.grounded, actorOnGround);
	bind(api.water, actorInWater);
	bind(api.lava, actorInLava);
	bind(api.alive, mobAlive);
	bind(api.sleeping, playerSleeping);
	std::uint32_t mask = 0;
	const auto add = [&](std::initializer_list<MoveModule> modules) { for (auto id : modules) mask |= moveBit(id); };
	add({MoveModule::AirStuck, MoveModule::AirSwim, MoveModule::CubeGlide, MoveModule::Fly, MoveModule::AirJump,
	     MoveModule::Glide, MoveModule::Speed, MoveModule::Jetpack, MoveModule::Jesus});
	if (checked({actorSneaking})) {
		bind(api.sneaking, actorSneaking);
		if (local(actorSetSneakingSlot, localSetSneaking)) {
			bind(api.sneak, localSetSneaking);
			add({MoveModule::AutoSneak});
		}
		if (checked({mobSprinting}) && local(mobSetSprintingSlot, localSetSprinting)) {
			bind(api.sprinting, mobSprinting);
			bind(api.sprint, localSetSprinting);
			add({MoveModule::AutoSprint});
		}
	}
	if (local(playerItemUseSlot, playerItemUseTime)) {
		bind(api.useTime, playerItemUseTime);
		add({MoveModule::NoSlowDown});
	}
	if (checked({actorStateVector}) && local(mobLadderSlot, mobAscendLadder) && host(mobLadderSlot, mobAscendLadder) &&
	    host(actorSetMotionSlot, actorSetMotion) && hook(mobAscendLadder, &onClimb, api.originalClimb)) add({MoveModule::FastLadder});
	if (local(playerGroundJumpSlot, localJumpFromGround) && checked({localJumpCall, playerJumpDispatch, mobJumpMotion})) {
		bind(api.jump, localJumpFromGround);
		add({MoveModule::Bhop});
		if (checked({craftingControllerStore, chestControllerStore, uiHudControllerLoad})) add({MoveModule::InventoryMove});
		if (slot(directMobMovementProxyVtable, proxyJumpPowerSlot, jumpPowerForward) &&
		    local(mobJumpPowerSlot, mobJumpPower) && host(mobJumpPowerSlot, mobJumpPower) &&
		    hook(mobJumpPower, &onJumpPower, api.originalJumpPower)) add({MoveModule::HighJump});
	}
	if (checked({regionChunkCall, regionLoadedChunk, blockMaterialLoad, blockLegacyNameStore, materialBlocksMotion, materialIsLiquid}) &&
	    slot(regionVtable, getBlockSlot, getRegionBlock) && slot(blockVtable, blockLegacySlot, useBlockLegacy)) {
		bind(api.block, getRegionBlock);
		bind(api.chunk, regionLoadedChunk);
		add({MoveModule::Spider});
		if (api.jump) add({MoveModule::FollowPath});
		if (local(localPlayerPositionSlot, setLocalPlayerPosition) && checked({actorFallDistanceClear})) {
			bind(api.position, setLocalPlayerPosition);
			add({MoveModule::AntiVoid});
		}
	}
	if (local(actorFallDamageSlot, localCauseFallDamage) && host(actorFallDamageSlot, mobCauseFallDamage) &&
	    hook(localCauseFallDamage, &onClientFall, api.originalClientFall) && hook(mobCauseFallDamage, &onHostFall, api.originalHostFall))
		add({MoveModule::NoFall});
	if (local(mobKnockbackSlot, mobKnockback) && host(mobKnockbackSlot, serverKnockback) && host(actorSetMotionSlot, actorSetMotion) &&
	    checked({mobKnockbackMotion, serverKnockbackCall, actorStateVector}) &&
	    hook(mobKnockback, &onKnockback, api.originalKnockback)) add({MoveModule::Velocity});
	if (slot(webBlockVtable, webEntityInsideSlot, webEntityInside) && checked({webSlowdown}) &&
	    hook(webEntityInside, &onWeb, api.originalWeb)) add({MoveModule::NoWeb});

	const auto proxy = [&](std::uint32_t index, const Signature& method) {
		return slot(clientPlayerMovementProxyVtable, index, method) && slot(directPlayerMovementProxyVtable, index, method);
	};
	if (local(actorMoveSlot, localPlayerMove) && host(actorMoveSlot, playerMove) &&
	    proxy(movementProxyStateSlot, playerProxyStateVector) && proxy(movementProxyAsPlayerSlot, playerProxyAsPlayer) &&
	    checked({localPlayerMoveCall, playerMoveCommon, moveReceiver, moveCapture})) {
		if (proxy(movementProxyStepSlot, proxyStepHeight) && checked({stepProbeExpansion, stepHeightTest, stepFirstTry, stepSecondTry}) &&
		    hook(proxyStepHeight, &onStepHeight, api.originalStepHeight)) add({MoveModule::Step});
		if (api.position && local(creativePlayerSlot, isCreativePlayer) && host(creativePlayerSlot, isCreativePlayer) &&
		    checked({actorCollisionFlag, actorCollisionBranch, visualActorBounds})) {
			bind(api.creative, isCreativePlayer);
			if (hook(actorCollisionBranch, &collisionDetour, continueCollision)) add({MoveModule::Spectator});
		}
	}
	if ((mask & moveBit(MoveModule::Spectator)) && checked({fullScreenEffectCall, fullScreenEffectRender, insideBlockOverlayDraw, insideBlockOverlayDone})) {
		finishBlockOverlay = base + insideBlockOverlayDone.rva;
		if (hook(insideBlockOverlayDraw, &insideBlockOverlayDetour, continueBlockOverlay))
			Diagnostics::write("Spectator: inside-block overlay suppression installed.");
	}
	bindings.store(mask, std::memory_order_release);
	return mask;
}

void configure(const MovementSettings& settings) {
	jumpPower.store(std::clamp(settings.jumpHeight, .5f, 5.f), std::memory_order_relaxed);
	stepHeight.store(std::clamp(settings.stepHeight, 1.f, 10.f), std::memory_order_relaxed);
	knockbackXZ.store(std::clamp(settings.knockbackLinear, 0.f, 1.f), std::memory_order_relaxed);
	knockbackY.store(std::clamp(settings.knockbackHeight, 0.f, 1.f), std::memory_order_relaxed);
	selected.store(settings.mask() & bindings.load(std::memory_order_acquire), std::memory_order_release);
}

bool inventoryScreen(const void* scene) {
	if (!enabled(MoveModule::InventoryMove) || !hasTable(scene, Profile::uiSceneVtable)) return false;
	const auto* view = field<const void*>(scene, Profile::uiSceneViewOffset);
	const auto* controller = view ? field<const void*>(view, Profile::uiViewControllerOffset) : nullptr;
	return hasTable(controller, Profile::craftingControllerVtable) || hasTable(controller, Profile::chestControllerVtable);
}

TickResult tick(void* client, const BuildContext& world, bool playing, bool inventory, const MovementInput& input, const MovementSettings& settings) {
	if (stopping.load(std::memory_order_acquire)) return {};
	const auto mask = bindings.load(std::memory_order_acquire);
	if (!mask) return {};
	const auto wanted = settings.mask() & mask;
	const std::lock_guard lock(sessionMutex);
	if (!wanted && session.client != client) return {};
	const bool routeEnded = useWorld(client, world, input);
	auto* player = const_cast<void*>(world.player);
	const auto* host = wanted && player && world.level ? Native::hostedLevel(api.base, world.localServer) : nullptr;
	if (!host || !api.alive(player) || api.sleeping(player)) {
		releaseInput(player, false, false, input);
		publish({});
		leavePhase(client, world);
		const bool cancel = routeEnded || session.goal.has_value();
		session = {};
		return {{}, cancel};
	}
	const auto on = [wanted](MoveModule module) { return (wanted & moveBit(module)) != 0; };
	const auto feet = feetOf(player);
	const auto angles = field<ViewAngles>(player, Profile::actorPitchOffset);
	const bool liquid = api.water(player) || api.lava(player);
	const bool grounded = api.grounded(player);
	const auto* region = Native::actorRegion(api.base, player);
	const auto id = field<std::uint64_t>(player, Profile::actorUniqueIdOffset);
	const bool phaseRequested = playing && on(MoveModule::Spectator) && id && id != UINT64_MAX && api.creative(player);
	Position flight{};
	bool flying = false;
	if (phaseRequested) {
		const auto body = field<Bounds>(player, Profile::actorBoundsOffset);
		if (!session.phase && grounded && !liquid && feet) {
			const auto cell = feetCell(*feet);
			const auto position = Native::actorPosition(player);
			if (cell && position) {
				const PhaseExit saved{{*position, *cell}, body, id};
				if (safePhaseOrigin(region, saved)) session.phase = saved;
			}
		}
		const auto direction = movementDirection(input, angles.yaw);
		flight = {direction.x * .32f, float(int(input.jump) - int(input.sneak)) * .26f, direction.z * .32f};
		flying = session.phase && session.phase->actorId == id && safePhaseOrigin(region, *session.phase) && loadedBody(region, body, flight);
	}
	publish(playing ? Scope{world, host, id, GetTickCount64() + 600, flying} : Scope{});
	if (!flying && session.phase) {
		leavePhase(client, world);
		return {{}, routeEnded};
	}
	if (flying) {
		releaseInput(player, false, false, input);
		session.motion = {input.jump, grounded, 0};
		if (!stopping.load(std::memory_order_acquire)) api.motion(player, &flight);
		return session.goal ? endRoute("FollowPath stopped for Spectator.") : TickResult{{}, routeEnded};
	}

	const bool autoSneak = playing && on(MoveModule::AutoSneak) && !liquid;
	const bool autoSprint = playing && on(MoveModule::AutoSprint) && !liquid && !autoSneak && !input.sneak &&
	                        (settings.sprintAllDirections ? input.directionHeld() : input.forward && !input.back);
	releaseInput(player, autoSneak, autoSprint, input);
	if (autoSneak && !input.sneak && !api.sneaking(player)) { api.sneak(player, true); session.ownsSneak = true; }
	if (autoSprint && !input.sprint && !api.sprinting(player) && !api.sneaking(player)) { api.sprint(player, true); session.ownsSprint = true; }

	if (!on(MoveModule::FollowPath)) clearRoute();
	const auto motion = field<Position>(player, Profile::actorMotionOffset);
	if (playing && on(MoveModule::AntiVoid) && feet && !liquid) {
		const auto cell = feetCell(*feet);
		const auto position = grounded ? Native::actorPosition(player) : std::nullopt;
		if (position && cell && walkable(*cell, [&](const auto& p) { return walkCell(region, p); }))
			session.safePose = SafePose{*position, *cell};
		if (!grounded && motion.y < 0.f && field<float>(player, Profile::actorFallDistanceOffset) >= float(std::clamp(settings.voidDistance, 1, 20)) &&
		    aboveVoid(region, *feet) && restoreSafePose(player, region)) {
			constexpr auto notice = "AntiVoid: returned to the last safe footing.";
			return session.goal ? endRoute(notice) : TickResult{notice, routeEnded};
		}
	} else if (!on(MoveModule::AntiVoid)) session.safePose.reset();
	if (playing && session.goal) {
		session.motion.previousJump = input.jump;
		session.motion.wasGrounded = grounded;
		return liquid || !feet ? endRoute("FollowPath: no longer on a walkable route.") : routeTick(player, *feet, region, grounded, input);
	}

	MovementFrame frame{motion, angles.yaw, angles.pitch, playing, inventory, grounded, liquid,
	                    on(MoveModule::NoSlowDown) && api.useTime(player) > 0, api.sneaking && api.sneaking(player)};
	if (playing && on(MoveModule::Spider) && input.directionHeld() && feet) {
		const auto direction = movementDirection(input, angles.yaw);
		const auto current = feetCell(*feet);
		const auto ahead = feetCell({feet->x + direction.x * .51f, feet->y, feet->z + direction.z * .51f});
		if (current && ahead && *current != *ahead) {
			auto above = *ahead;
			for (int up = 0; up < 5 && walkCell(region, above) == WalkCell::Support; ++up, ++above[1]) {
				frame.wall = true;
				frame.ledge = above[1] + 1.f - feet->y;
			}
		}
	}
	auto decision = movementDecision(settings, mask, input, frame, session.motion);
	if (decision.groundJump && api.jump) {
		api.jump(player);
		decision.velocity.y = field<Position>(player, Profile::actorMotionOffset).y;
	}
	if (decision.changed && !stopping.load(std::memory_order_acquire)) api.motion(player, &decision.velocity);
	return {{}, routeEnded};
}

std::string command(void* client, const BuildContext& world, std::string_view args, MovementSettings& settings) {
	constexpr auto help = "Use .path xz <x> <z>, .path xyz <x> <y> <z>, .path y <y>, or .path stop.";
	if (!(bindings.load(std::memory_order_acquire) & moveBit(MoveModule::FollowPath))) return "FollowPath bindings are unavailable.";
	if (!world.level || !Native::hostedLevel(api.base, world.localServer)) return "FollowPath requires a locally hosted world.";
	const auto action = nextWord(args);
	const std::lock_guard lock(sessionMutex);
	if (stopping.load(std::memory_order_acquire)) return "Horion is unloading.";
	useWorld(client, world);
	if (action == "stop" && nextWord(args).empty()) {
		clearRoute();
		settings[MoveModule::FollowPath] = false;
		configure(settings);
		return "FollowPath stopped.";
	}
	const auto feet = feetOf(world.player);
	const auto here = feet ? feetCell(*feet) : std::nullopt;
	if (!here) return "Stand at a valid block position first.";
	PathGoal goal{*here, PathAxes::XYZ};
	bool valid = false;
	if (action == "y") { goal.axes = PathAxes::Y; valid = readCoordinate(nextWord(args), goal.block[1]); }
	if (action == "xz") { goal.axes = PathAxes::XZ; valid = readCoordinate(nextWord(args), goal.block[0]) && readCoordinate(nextWord(args), goal.block[2]); }
	if (action == "xyz") valid = readCoordinate(nextWord(args), goal.block[0]) && readCoordinate(nextWord(args), goal.block[1]) && readCoordinate(nextWord(args), goal.block[2]);
	if (!valid || !nextWord(args).empty()) return help;
	if (!validWorldCell(goal.block) || std::abs(goal.block[0] - (*here)[0]) > pathHorizontalLimit ||
	    std::abs(goal.block[2] - (*here)[2]) > pathHorizontalLimit || std::abs(goal.block[1] - (*here)[1]) > pathVerticalLimit)
		return "Choose a nearby target (32 blocks per horizontal axis, 16 in Y).";
	clearRoute();
	session.goal = goal;
	settings[MoveModule::FollowPath] = true;
	configure(settings);
	return "FollowPath queued. Close chat on solid ground; move manually to cancel.";
}

bool trackingClient(const void* client) {
	if (!bindings.load(std::memory_order_acquire)) return false;
	const std::lock_guard lock(sessionMutex);
	return session.client == client;
}

void updateClient(const void* client, bool playing, const MovementInput& input) {
	const bool unloading = stopping.load(std::memory_order_acquire);
	const std::lock_guard lock(sessionMutex);
	if (session.client != client) return;
	if (playing && !unloading && (!session.phase || enabled(MoveModule::Spectator))) return;
	publish({});
	if (session.ownsSneak || session.ownsSprint || session.phase) {
		const auto world = Native::buildWorld(api.base, client);
		const bool samePlayer = world.player == session.world.player && world.localServer == session.world.localServer;
		releaseInput(samePlayer ? const_cast<void*>(world.player) : nullptr, false, false, input);
		leavePhase(client, world);
	}
	if (unloading) session = {};
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

bool prepareUnload() {
	std::unique_lock lock(sessionMutex);
	return movementIdle.wait_for(lock, std::chrono::seconds(2), [] { return !session.ownsSneak && !session.ownsSprint && !session.phase; });
}

}  // namespace Horion::McChinaDev::NativeMovement
