#include "NativeMovement.h"

#include "CursorLimitBridge.h"
#include "Diagnostics.h"
#include "HookLifetime.h"
#include "NativeAbi.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <map>
#include <mutex>
#include <type_traits>

namespace Horion::Win32::NativeMovement {
namespace {

using ReadBool = bool(__thiscall*)(const void*);
using SetBool = void(__thiscall*)(void*, bool);
using SetVector = void(__thiscall*)(void*, const Position*);
using ActorMove = void*(__thiscall*)(void*, const Position*);
using Jump = void(__thiscall*)(void*);
using Fall = int(__thiscall*)(void*, float);
using Knockback = int(__thiscall*)(void*, void*, int, float, float, float, float, float);
using EntityInside = int(__thiscall*)(void*, void*, const BlockPosition*, void*);

struct Api {
	const std::uint8_t* base = nullptr;
	SetVector motion = nullptr, position = nullptr;
	ReadBool water = nullptr, lava = nullptr, sleeping = nullptr, alive = nullptr, sneaking = nullptr, sprinting = nullptr, creative = nullptr;
	SetBool setSneaking = nullptr, setSprinting = nullptr;
	Jump jump = nullptr;
	SceneLookup mainStack = nullptr, clientStack = nullptr, topScene = nullptr;
	int(__thiscall* useTime)(const void*) = nullptr;
	const void*(__thiscall* getBlock)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* getChunk)(const void*, const std::array<int, 2>*) = nullptr;
	ActorMove originalMove = nullptr;
	float(__thiscall* originalJumpPower)(const void*) = nullptr;
	void(__thiscall* originalClimb)(void*) = nullptr;
	Fall originalClientFall = nullptr, originalHostFall = nullptr;
	Knockback originalKnockback = nullptr;
	EntityInside originalWeb = nullptr;
} api;

std::atomic<std::uint32_t> bound{0}, selected{0};
std::atomic<bool> stopped{false};
std::atomic<float> step{1.f}, jumpPower{1.f}, knockbackXZ{0.f}, knockbackY{0.f};

struct Scope {
	const void* player = nullptr;
	const void* clientLevel = nullptr;
	const void* hostLevel = nullptr;
	std::uint64_t actorId = 0;
	int dimension = 0;
	ULONGLONG expires = 0;
	bool playing = false, phase = false;
};
SRWLOCK scopeLock = SRWLOCK_INIT;
Scope host;

struct Session {
	const void* level = nullptr;
	const void* player = nullptr;
	const void* server = nullptr;
	int dimension = 0;
	MovementMemory memory;
	bool ownedSneak = false, ownedSprint = false, phased = false;
	struct SafePose { Position position; BlockPosition feet; };
	std::optional<SafePose> safePose;
	std::optional<PathGoal> goal;
	std::vector<BlockPosition> route;
	RouteProgress progress;
};
std::mutex sessionMutex;
Session session;

bool hasVtable(const void* p, std::uint32_t rva) { return hasNativeVtable(api.base, p, rva); }
bool isActive(MoveModule id) {
	return !stopped.load(std::memory_order_acquire) && (selected.load(std::memory_order_acquire) & moveBit(id));
}

const void* localHostLevel(const BuildContext& world) {
	return world.level && hasVtable(world.player, Profile::localPlayerVtable) &&
	       field<const void*>(world.player, Profile::actorLevelOffset) == world.level ? hostedLevel(api.base, world.localServer) : nullptr;
}

void publishScope(const BuildContext& world, const void* hostLevel = nullptr, bool playing = false, bool phase = false) {
	Scope scope;
	if (hostLevel && !stopped.load(std::memory_order_acquire)) {
		scope = {world.player, world.level, hostLevel,
		         field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset), world.dimension, GetTickCount64() + 1800, playing, phase};
	}
	AcquireSRWLockExclusive(&scopeLock);
	host = scope;
	ReleaseSRWLockExclusive(&scopeLock);
}

bool matchesHost(const void* actor, bool requirePlaying = false, bool requirePhase = false) noexcept {
	if (!actor) return false;
	AcquireSRWLockShared(&scopeLock);
	const auto scope = host;
	ReleaseSRWLockShared(&scopeLock);
	if (!scope.hostLevel || GetTickCount64() >= scope.expires || (requirePlaying && !scope.playing) || (requirePhase && !scope.phase))
		return false;
	if (actor == scope.player && hasVtable(actor, Profile::localPlayerVtable))
		return field<const void*>(actor, Profile::actorLevelOffset) == scope.clientLevel &&
		       field<int>(actor, Profile::playerDimensionOffset) == scope.dimension;
	return scope.actorId && scope.actorId != UINT64_MAX && hasVtable(actor, Profile::serverPlayerVtable) &&
	       field<const void*>(actor, Profile::actorLevelOffset) == scope.hostLevel &&
	       field<std::uint64_t>(actor, Profile::actorUniqueIdOffset) == scope.actorId &&
	       field<int>(actor, Profile::playerDimensionOffset) == scope.dimension;
}

void* __fastcall onActorMove(void* actor, void*, const Position* vector) {
	if (!isActive(MoveModule::Step) || !matchesHost(actor, true) || (isActive(MoveModule::Spectator) && matchesHost(actor, true, true)))
		return api.originalMove(actor, vector);
	auto* height = static_cast<std::uint8_t*>(actor) + Profile::actorStepHeightOffset;
	const auto previous = field<float>(actor, Profile::actorStepHeightOffset);
	const auto adjusted = step.load(std::memory_order_relaxed);
	if (!std::isfinite(previous) || !std::isfinite(adjusted) || adjusted <= previous) return api.originalMove(actor, vector);
	std::memcpy(height, &adjusted, sizeof(adjusted));
	struct Restore { std::uint8_t* field; float old; ~Restore() { std::memcpy(field, &old, sizeof(old)); } } restore{height, previous};
	return api.originalMove(actor, vector);
}

void __cdecl collisionFlag(const void* actor, unsigned* eax) noexcept {
	if ((*eax & 0xFFu) && isActive(MoveModule::Spectator) && matchesHost(actor, true, true) && api.creative(actor))
		*eax &= ~0xFFu;
}

bool __cdecl hideInsideBlockOverlay(const void* actor) noexcept {
	return isActive(MoveModule::Spectator) && hasVtable(actor, Profile::localPlayerVtable) &&
	       matchesHost(actor, true, true) && api.creative(actor);
}

void* continueBlockOverlay = nullptr;
const void* finishBlockOverlay = nullptr;
enum { overlayActorSlot = Profile::insideBlockOverlayActorOffset };

// Only the inside-block draw follows this site. The other screen effects have
// already run; skipping the draw uses the renderer's stock no-draw epilogue.
__declspec(naked) void insideBlockOverlayDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		push dword ptr [ebp + overlayActorSlot]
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

float __fastcall onJumpPower(const void* actor, void*) {
	const auto power = jumpPower.load(std::memory_order_relaxed);
	return isActive(MoveModule::HighJump) && std::isfinite(power) && matchesHost(actor, true) ? power : api.originalJumpPower(actor);
}

void __fastcall onClimb(void* actor, void*) {
	api.originalClimb(actor);
	if (isActive(MoveModule::FastLadder) && matchesHost(actor, true)) {
		auto velocity = field<Position>(actor, Profile::playerMotionOffset);
		velocity.y = .6f;
		api.motion(actor, &velocity);
	}
}

int __fastcall onClientFall(void* actor, void*, float distance) {
	return api.originalClientFall(actor, isActive(MoveModule::NoFall) && matchesHost(actor) ? 0.f : distance);
}

int __fastcall onHostFall(void* actor, void*, float distance) {
	return api.originalHostFall(actor, isActive(MoveModule::NoFall) && matchesHost(actor) ? 0.f : distance);
}

int __fastcall onKnockback(void* actor, void*, void* source, int damage, float dx, float dz, float strength, float up, float limit) {
	const bool tune = isActive(MoveModule::Velocity) && matchesHost(actor);
	const auto before = tune ? field<Position>(actor, Profile::playerMotionOffset) : Position{};
	const auto result = api.originalKnockback(actor, source, damage, dx, dz, strength, up, limit);
	if (tune) {
		const auto velocity = scaledKnockback(before, field<Position>(actor, Profile::playerMotionOffset),
		                                    knockbackXZ.load(std::memory_order_relaxed), knockbackY.load(std::memory_order_relaxed));
		api.motion(actor, &velocity);
	}
	return result;
}

int __fastcall onWeb(void* blockLegacy, void*, void* region, const BlockPosition* cell, void* actor) {
	if (isActive(MoveModule::NoWeb) && matchesHost(actor)) return 0;
	return api.originalWeb(blockLegacy, region, cell, actor);
}

bool sameWorld(const BuildContext& w) {
	return session.level == w.level && session.player == w.player && session.server == w.localServer && session.dimension == w.dimension;
}

void clearPath() {
	session.goal.reset();
	session.route.clear();
	session.progress = {};
}

bool useWorld(const BuildContext& w) {
	if (sameWorld(w)) return false;
	const bool hadRoute = session.goal.has_value();
	session = {};
	session.level = w.level; session.player = w.player; session.server = w.localServer; session.dimension = w.dimension;
	publishScope({});
	return hadRoute;
}

const void* regionOf(const void* player) {
	const auto* region = field<const void*>(player, Profile::playerRegionOffset);
	return hasVtable(region, Profile::blockSourceVtable) ? region : nullptr;
}

bool loaded(const void* region, const BlockPosition& p) {
	if (!region || !api.getChunk || !validWorldCell(p) || p[1] >= field<std::int16_t>(region, Profile::blockSourceHeightOffset)) return false;
	const std::array<int, 2> chunk{p[0] >> 4, p[2] >> 4};
	return api.getChunk(region, &chunk) != nullptr;
}

std::string_view blockName(const std::uint8_t* legacy) {
	const auto* name = reinterpret_cast<const GameString*>(legacy + Profile::blockVisualNameOffset);
	if (!name->length || name->length > name->capacity || name->length > 80 || name->capacity < 15) return {};
	const auto* data = name->capacity >= 16 ? name->heapText : name->inlineText;
	return data ? std::string_view(data, name->length) : std::string_view{};
}

WalkCell walkCell(const void* region, const BlockPosition& p) {
	if (!loaded(region, p)) return WalkCell::Unknown;
	const auto* state = api.getBlock(region, &p);
	const auto* ref = hasVtable(state, Profile::blockVtable) ? field<const void*>(state, Profile::blockLegacyOffset) : nullptr;
	const auto* legacy = ref ? field<const std::uint8_t*>(ref, 0) : nullptr;
	if (!legacy) return WalkCell::Unknown;
	if (hasVtable(legacy, Profile::airBlockVtable)) return WalkCell::Free;
	const auto* material = field<const void*>(legacy, Profile::blockMaterialOffset);
	if (!material) return WalkCell::Unknown;
	const auto name = blockName(legacy);
	if (field<std::uint8_t>(material, Profile::materialLiquidOffset) || name.find("fire") != name.npos ||
	    name.find("cactus") != name.npos || name.find("magma") != name.npos || name.find("campfire") != name.npos)
		return WalkCell::Unsafe;
	return field<std::uint8_t>(material, Profile::materialBlocksMotionOffset) ? WalkCell::Support : WalkCell::Unsafe;
}

std::optional<BlockPosition> feetCell(Position feet) {
	feet.y += .015f; // Avoid floating-point noise at the top of a full block.
	return floorWorldCell(feet);
}

bool exposedToVoid(const void* region, Position feet) {
	if (feet.y < 0.f) return true;
	const auto cell = feetCell(feet);
	if (!cell) return false;
	for (auto p = *cell; p[1] >= 0; --p[1]) if (walkCell(region, p) != WalkCell::Free) return false;
	return true;
}

bool restorePose(const BuildContext& w, const void* region) {
	if (!api.position || !session.safePose) return false;
	const auto& saved = *session.safePose;
	if (!walkable(saved.feet, [&](const auto& p) { return walkCell(region, p); })) return false;
	auto* player = const_cast<void*>(w.player);
	api.position(player, &saved.position);
	const Position stopMotion{};
	api.motion(player, &stopMotion);
	const float noFall = 0.f;
	std::memcpy(static_cast<std::uint8_t*>(player) + Profile::actorFallDistanceOffset, &noFall, sizeof(noFall));
	return true;
}

bool phaseObstructed(const void* player, const void* region) {
	const auto box = field<std::array<Position, 2>>(player, Profile::actorBoundsOffset);
	const auto lo = floorWorldCell({box[0].x + .002f, box[0].y + .015f, box[0].z + .002f});
	const auto hi = floorWorldCell({box[1].x - .002f, box[1].y - .002f, box[1].z - .002f});
	if (!lo || !hi) return true;
	for (int i = 0; i < 3; ++i) if ((*hi)[i] < (*lo)[i] || (*hi)[i] - (*lo)[i] > 2) return true;
	for (int x = (*lo)[0]; x <= (*hi)[0]; ++x)
		for (int y = (*lo)[1]; y <= (*hi)[1]; ++y)
			for (int z = (*lo)[2]; z <= (*hi)[2]; ++z)
				if (walkCell(region, {x, y, z}) != WalkCell::Free) return true;
	return false;
}

void exitPhase(const BuildContext& w, const void* region) {
	if (!session.phased) return;
	session.phased = false;
	if (phaseObstructed(w.player, region) && restorePose(w, region)) return;
	const Position stopMotion{};
	api.motion(const_cast<void*>(w.player), &stopMotion);
}

void releaseOwned(void* player, bool wantsSneak, bool wantsSprint, const MovementInput& in) {
	if (!wantsSneak && session.ownedSneak) {
		if (!in.sneak && api.sneaking(player)) api.setSneaking(player, false);
		session.ownedSneak = false;
	}
	if (!wantsSprint && session.ownedSprint) {
		if (!in.sprint && api.sprinting(player)) api.setSprinting(player, false);
		session.ownedSprint = false;
	}
}

TickResult endRoute(std::string_view notice) {
	clearPath();
	return {notice, true};
}

TickResult routeTick(void* player, const BuildContext& w, const void* region, bool onGround, const MovementInput& input) {
	if (input.manualMovement()) return endRoute("FollowPath stopped by manual movement.");
	if (session.route.empty()) {
		if (!onGround) return {};
		const auto cell = feetCell(w.feet);
		std::map<BlockPosition, WalkCell> known;
		if (cell) session.route = findWalkingPath(*cell, *session.goal, [&](const auto& p) {
			if (const auto it = known.find(p); it != known.end()) return it->second;
			return known.emplace(p, walkCell(region, p)).first->second;
		});
		if (session.route.empty()) return endRoute("FollowPath: no safe route in nearby loaded blocks.");
	}
	const auto move = advanceWalkingRoute(session.route, session.progress, w.feet, onGround, input,
	                                      [&](const auto& p) { return walkCell(region, p); });
	if (move.status == RouteStatus::Manual) return endRoute("FollowPath stopped by manual movement.");
	if (move.status == RouteStatus::Waiting) return {};
	if (move.jump) api.jump(player);
	auto velocity = field<Position>(player, Profile::playerMotionOffset);
	velocity.x = move.x; velocity.z = move.z;
	api.motion(player, &velocity);
	if (move.status == RouteStatus::Arrived) return endRoute("FollowPath: arrived.");
	if (move.status == RouteStatus::Changed) return endRoute("FollowPath: a block on the route changed.");
	if (move.status == RouteStatus::Blocked) return endRoute("FollowPath: stopped because movement was blocked.");
	return {};
}

bool readInt(std::string_view word, int& output) {
	if (!word.empty() && word.front() == '+') word.remove_prefix(1);
	if (word.empty()) return false;
	const auto parsed = std::from_chars(word.data(), word.data() + word.size(), output);
	return parsed.ec == std::errc{} && parsed.ptr == word.data() + word.size();
}

std::string_view nextWord(std::string_view& rest) {
	rest.remove_prefix(std::min(rest.size(), rest.find_first_not_of(" \t")));
	const auto word = rest.substr(0, rest.find_first_of(" \t"));
	rest.remove_prefix(word.size());
	return word;
}

}  // namespace

std::uint32_t available() { return bound.load(std::memory_order_acquire); }

bool inventoryScreen(const void* client) {
	if (!(available() & moveBit(MoveModule::InventoryMove)) || !hasVtable(client, Profile::clientInstanceVtable)) return false;
	const auto* controller = topScreenController(api.base, client, api.clientStack, api.mainStack, api.topScene);
	return hasVtable(controller, Profile::craftingControllerVtable) || hasVtable(controller, Profile::chestControllerVtable);
}

void configure(const MovementSettings& settings) {
	step.store(std::clamp(settings.stepHeight, 1.f, 10.f), std::memory_order_relaxed);
	jumpPower.store(std::clamp(settings.jumpHeight, .5f, 5.f), std::memory_order_relaxed);
	knockbackXZ.store(std::clamp(settings.knockbackLinear, 0.f, 1.f), std::memory_order_relaxed);
	knockbackY.store(std::clamp(settings.knockbackHeight, 0.f, 1.f), std::memory_order_relaxed);
	selected.store(settings.mask() & available(), std::memory_order_release);
}

std::string command(const BuildContext& w, std::string_view args, MovementSettings& settings) {
	constexpr auto help = "Use .path xz <x> <z>, .path xyz <x> <y> <z>, .path y <y>, or .path stop.";
	if (!(available() & moveBit(MoveModule::FollowPath))) return "FollowPath bindings are unavailable.";
	if (!localHostLevel(w)) return "FollowPath requires a locally hosted world.";
	const auto action = nextWord(args);
	const std::lock_guard<std::mutex> lock(sessionMutex);
	useWorld(w);
	if (action == "stop" && nextWord(args).empty()) {
		clearPath(); settings[MoveModule::FollowPath] = false; configure(settings);
		return "FollowPath stopped.";
	}
	const auto here = feetCell(w.feet);
	if (!here) return "Stand at a valid block position first.";
	PathGoal goal{*here, PathAxes::XYZ};
	bool valid = false;
	if (action == "y") { goal.axes = PathAxes::Y; valid = readInt(nextWord(args), goal.block[1]); }
	if (action == "xz") { goal.axes = PathAxes::XZ; valid = readInt(nextWord(args), goal.block[0]) && readInt(nextWord(args), goal.block[2]); }
	if (action == "xyz") valid = readInt(nextWord(args), goal.block[0]) && readInt(nextWord(args), goal.block[1]) && readInt(nextWord(args), goal.block[2]);
	if (!valid || !nextWord(args).empty()) return help;
	if (!validWorldCell(goal.block) || std::abs(goal.block[0] - (*here)[0]) > pathHorizontalLimit ||
	    std::abs(goal.block[2] - (*here)[2]) > pathHorizontalLimit || std::abs(goal.block[1] - (*here)[1]) > pathVerticalLimit)
		return "Choose a nearby target (32 blocks per horizontal axis, 16 in Y).";
	clearPath(); session.goal = goal; settings[MoveModule::FollowPath] = true; configure(settings);
	return "FollowPath queued. Close chat on solid ground; move manually to cancel.";
}

TickResult tick(const BuildContext& world, bool playing, bool inventory, const MovementInput& in, const MovementSettings& settings) {
	if (stopped.load(std::memory_order_acquire)) return {};
	const auto boundMask = available();
	if (!boundMask) return {};
	const std::lock_guard<std::mutex> lock(sessionMutex);
	const bool worldChanged = useWorld(world);
	const auto wanted = settings.mask() & boundMask;
	const auto* serverLevel = localHostLevel(world);
	if (!serverLevel || (!wanted && !session.ownedSneak && !session.ownedSprint && !session.phased)) {
		publishScope({});
		clearPath();
		session.safePose.reset();
		session.memory = {};
		return {{}, worldChanged};
	}
	const auto on = [&](MoveModule id) { return (wanted & moveBit(id)) != 0; };
	auto* player = const_cast<void*>(world.player);
	if (!api.alive(player) || api.sleeping(player)) {
		publishScope({});
		releaseOwned(player, false, false, in);
		if (session.phased && api.alive(player)) exitPhase(world, regionOf(player));
		else session.phased = false;
		session.safePose.reset();
		session.memory = {};
		return worldChanged || session.goal ? endRoute({}) : TickResult{};
	}
	const auto angles = field<std::array<float, 2>>(player, Profile::playerPitchYawOffset);
	auto velocity = field<Position>(player, Profile::playerMotionOffset);
	const bool grounded = field<std::uint8_t>(player, Profile::actorOnGroundOffset) != 0;
	const bool liquid = api.water(player) || api.lava(player);
	const auto* region = regionOf(player);
	const auto feet = feetCell(world.feet);
	const bool phaseRequested = playing && on(MoveModule::Spectator) && api.creative(player);
	if ((phaseRequested || on(MoveModule::AntiVoid)) && grounded && !session.phased && !liquid && feet &&
	    walkable(*feet, [&](const auto& p) { return walkCell(region, p); }))
		session.safePose = Session::SafePose{field<Position>(player, Profile::playerPositionOffset), *feet};
	else if (!on(MoveModule::Spectator) && !on(MoveModule::AntiVoid) && !session.phased)
		session.safePose.reset();
	const auto direction = movementDirection(in, angles[1]);
	const Position flight{direction.x * .32f, float(int(in.jump) - int(in.sneak)) * .26f, direction.z * .32f};
	const auto destination = feetCell({world.feet.x + flight.x, world.feet.y + flight.y, world.feet.z + flight.z});
	const bool phase = phaseRequested && session.safePose && feet && destination && loaded(region, *destination) &&
	                   walkable(session.safePose->feet, [&](const auto& p) { return walkCell(region, p); });
	publishScope(world, serverLevel, playing || inventory, phase);
	if (!phase && session.phased) {
		exitPhase(world, region);
		return {{}, worldChanged};
	}
	if (!on(MoveModule::FollowPath)) clearPath();
	if (phase) {
		releaseOwned(player, false, false, in);
		session.phased = true;
		session.memory.previousJump = in.jump;
		session.memory.wasGrounded = grounded;
		api.motion(player, &flight);
		return session.goal ? endRoute("FollowPath: stopped for Spectator.") : TickResult{{}, worldChanged};
	}
	const bool autoSneak = playing && on(MoveModule::AutoSneak) && !liquid;
	const bool autoSprint = playing && on(MoveModule::AutoSprint) && !liquid && !autoSneak && !in.sneak &&
	                        (settings.sprintAllDirections ? in.directionHeld() : in.forward && !in.back);
	releaseOwned(player, autoSneak, autoSprint, in);
	if (autoSneak && !api.sneaking(player) && !in.sneak) { api.setSneaking(player, true); session.ownedSneak = true; }
	if (autoSprint && !api.sprinting(player) && !api.sneaking(player) && !in.sprint) { api.setSprinting(player, true); session.ownedSprint = true; }
	if (playing && on(MoveModule::AntiVoid) && !grounded && !liquid && velocity.y < 0.f &&
	    field<float>(player, Profile::actorFallDistanceOffset) >= float(std::clamp(settings.voidDistance, 1, 20)) &&
	    exposedToVoid(region, world.feet) && restorePose(world, region)) {
		constexpr auto saved = "AntiVoid: returned to the last safe footing.";
		return session.goal ? endRoute(saved) : TickResult{saved, worldChanged};
	}
	if (playing && session.goal) {
		session.memory.previousJump = in.jump;
		session.memory.wasGrounded = grounded;
		return liquid ? endRoute("FollowPath: stopped at liquid.") : routeTick(player, world, region, grounded, in);
	}
	const bool usingItem = on(MoveModule::NoSlowDown) && api.useTime(player) > 0;
	MovementFrame frame{velocity, angles[1], angles[0], playing, inventory, grounded, liquid, usingItem, api.sneaking && api.sneaking(player)};
	if (playing && on(MoveModule::Spider) && in.directionHeld() && feet) {
		const auto ahead = feetCell({world.feet.x + direction.x * .51f, world.feet.y, world.feet.z + direction.z * .51f});
		if (ahead && *ahead != *feet) {
			auto above = *ahead;
			for (int dy = 0; dy < 5; ++dy, ++above[1]) {
				if (walkCell(region, above) == WalkCell::Support) {
					frame.wall = true; frame.ledge = above[1] + 1.f - world.feet.y;
				} else if (frame.wall) break;
			}
		}
	}
	const auto decision = movementDecision(settings, boundMask, in, frame, session.memory);
	if (decision.groundJump && api.jump) api.jump(player);
	if (decision.changed) {
		velocity = decision.velocity;
		if (decision.groundJump && api.jump) velocity.y = field<Position>(player, Profile::playerMotionOffset).y;
		api.motion(player, &velocity);
	}
	return {{}, worldChanged};
}

bool trackLocal(const BuildContext& world, bool playing) {
	const std::lock_guard<std::mutex> lock(sessionMutex);
	const auto changed = useWorld(world);
	if (!playing) {
		AcquireSRWLockExclusive(&scopeLock);
		host.playing = host.phase = false;
		ReleaseSRWLockExclusive(&scopeLock);
	}
	return changed;
}

void releaseLocal(const BuildContext& world, const MovementInput& in) {
	const std::lock_guard<std::mutex> lock(sessionMutex);
	publishScope({});
	if (sameWorld(world) && localHostLevel(world)) {
		releaseOwned(const_cast<void*>(world.player), false, false, in);
		if (session.phased && api.alive(world.player)) exitPhase(world, regionOf(world.player));
	}
	session = {};
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&)) {
	api.base = base;
	const auto check = [&](std::initializer_list<Profile::Signature> signatures) {
		for (const auto& s : signatures) if (!matches(base, s)) {
			Diagnostics::write("Movement signature mismatch at RVA %08X.", s.rva); return false;
		}
		return true;
	};
	const auto slot = [&](unsigned table, unsigned index, Profile::Signature s) {
		if (field<const void*>(base + table, index * sizeof(void*)) == base + s.rva) return true;
		Diagnostics::write("Movement: vtable %08X slot %u did not point to RVA %08X.", table, index, s.rva);
		return false;
	};
	const auto local = [&](unsigned index, Profile::Signature s) { return slot(Profile::localPlayerVtable, index, s); };
	const auto server = [&](unsigned index, Profile::Signature s) { return slot(Profile::serverPlayerVtable, index, s); };
	const auto address = [base](Profile::Signature s) { return const_cast<std::uint8_t*>(base + s.rva); };
	const auto bind = [&](auto& fn, Profile::Signature s) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(address(s)); };
	const auto hookStatus = [](MH_STATUS status, Profile::Signature s) {
		if (status == MH_OK) return true;
		Diagnostics::write("Movement hook failed at RVA %08X: %s.", s.rva, MH_StatusToString(status));
		return false;
	};
	const auto hook = [&](Profile::Signature s, auto detour, auto& original) {
		void* trampoline = nullptr;
		if (!hookStatus(HookLifetime::create(address(s), reinterpret_cast<void*>(detour), &trampoline), s)) return false;
		original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(trampoline);
		return hookStatus(MH_EnableHook(address(s)), s);
	};
	if (!check({Profile::actorSetMotion, Profile::actorOnGroundWrite, Profile::mobVisualAlive, Profile::playerSleeping, Profile::actorInWater,
	            Profile::actorInLava, Profile::serverLevelIndirection}) || !local(Profile::actorSetMotionSlot, Profile::actorSetMotion) ||
	    !local(Profile::actorAliveSlot, Profile::mobVisualAlive) || !local(Profile::playerSleepingSlot, Profile::playerSleeping) ||
	    !local(Profile::actorWaterSlot, Profile::actorInWater) || !local(Profile::actorLavaSlot, Profile::actorInLava)) return;
	bind(api.motion, Profile::actorSetMotion); bind(api.water, Profile::actorInWater); bind(api.lava, Profile::actorInLava);
	bind(api.alive, Profile::mobVisualAlive); bind(api.sleeping, Profile::playerSleeping);
	std::uint32_t mask = 0;
	const auto add = [&](std::initializer_list<MoveModule> modules) { for (auto id : modules) mask |= moveBit(id); };
	add({MoveModule::AirStuck, MoveModule::AirSwim, MoveModule::CubeGlide, MoveModule::Fly, MoveModule::AirJump,
	     MoveModule::Glide, MoveModule::Speed, MoveModule::Jetpack, MoveModule::Jesus});
	if (check({Profile::actorSneaking}) && local(Profile::actorSneakingSlot, Profile::actorSneaking)) {
		bind(api.sneaking, Profile::actorSneaking);
		if (check({Profile::localSetSneaking}) && local(Profile::actorSetSneakingSlot, Profile::localSetSneaking)) {
			bind(api.setSneaking, Profile::localSetSneaking);
			add({MoveModule::AutoSneak});
		}
	}
	if (api.sneaking && check({Profile::mobSprinting, Profile::localSetSprinting}) && local(Profile::mobSprintingSlot, Profile::mobSprinting) &&
	    local(Profile::mobSetSprintingSlot, Profile::localSetSprinting)) {
		bind(api.sprinting, Profile::mobSprinting); bind(api.setSprinting, Profile::localSetSprinting);
		add({MoveModule::AutoSprint});
	}
	if (check({Profile::localJumpFromGround}) && local(Profile::playerGroundJumpSlot, Profile::localJumpFromGround)) {
		bind(api.jump, Profile::localJumpFromGround); add({MoveModule::Bhop});
		const auto client = [&](unsigned index, Profile::Signature s) { return slot(Profile::clientInstanceVtable, index, s); };
		const auto ctorTable = [&](Profile::Signature ctor, unsigned vtable) { return field<const void*>(base + ctor.rva, 2) == base + vtable; };
		if (check({Profile::craftingControllerStore, Profile::chestControllerStore, Profile::clientTopScreenName, Profile::clientMainSceneStack,
		           Profile::clientSceneStack, Profile::sceneStackTop, Profile::sceneStackPriority}) &&
		    ctorTable(Profile::craftingControllerStore, Profile::craftingControllerVtable) && ctorTable(Profile::chestControllerStore, Profile::chestControllerVtable) &&
		    client(Profile::clientTopScreenNameSlot, Profile::clientTopScreenName) && client(Profile::clientMainSceneStackSlot, Profile::clientMainSceneStack) &&
		    client(Profile::clientSceneStackSlot, Profile::clientSceneStack) && slot(Profile::sceneStackVtable, Profile::sceneStackTopSlot, Profile::sceneStackTop)) {
			bind(api.mainStack, Profile::clientMainSceneStack); bind(api.clientStack, Profile::clientSceneStack); bind(api.topScene, Profile::sceneStackTop);
			add({MoveModule::InventoryMove});
		}
	}
	if (check({Profile::playerItemUseTime}) && local(Profile::playerItemUseSlot, Profile::playerItemUseTime)) {
		bind(api.useTime, Profile::playerItemUseTime); add({MoveModule::NoSlowDown});
	}
	if (check({Profile::regionGetBlock, Profile::regionLoadedChunk, Profile::blockSolidMaterial, Profile::blockUseLiquidTest,
	           Profile::blockVisualNameStore})) {
		bind(api.getBlock, Profile::regionGetBlock); bind(api.getChunk, Profile::regionLoadedChunk);
		add({MoveModule::Spider});
		if (api.jump) add({MoveModule::FollowPath});
		if (check({Profile::setLocalPlayerPosition, Profile::actorFallDistanceClear}) && local(Profile::actorSetPositionSlot, Profile::setLocalPlayerPosition)) {
			bind(api.position, Profile::setLocalPlayerPosition); add({MoveModule::AntiVoid});
		}
	}
	if (check({Profile::mobJumpPower, Profile::mobJumpMotion}) && local(Profile::mobJumpPowerSlot, Profile::mobJumpPower) &&
	    server(Profile::mobJumpPowerSlot, Profile::mobJumpPower) && hook(Profile::mobJumpPower, &onJumpPower, api.originalJumpPower))
		add({MoveModule::HighJump});
	if (check({Profile::mobAscendLadder}) && server(Profile::actorSetMotionSlot, Profile::actorSetMotion) && local(Profile::mobLadderSlot, Profile::mobAscendLadder) &&
	    server(Profile::mobLadderSlot, Profile::mobAscendLadder) && hook(Profile::mobAscendLadder, &onClimb, api.originalClimb))
		add({MoveModule::FastLadder});
	if (check({Profile::localCauseFallDamage, Profile::mobCauseFallDamage}) &&
	    local(Profile::actorFallDamageSlot, Profile::localCauseFallDamage) && server(Profile::actorFallDamageSlot, Profile::mobCauseFallDamage) &&
	    hook(Profile::localCauseFallDamage, &onClientFall, api.originalClientFall) && hook(Profile::mobCauseFallDamage, &onHostFall, api.originalHostFall))
		add({MoveModule::NoFall});
	if (check({Profile::mobKnockback, Profile::serverKnockback, Profile::serverKnockbackCall}) &&
	    local(Profile::mobKnockbackSlot, Profile::mobKnockback) && server(Profile::mobKnockbackSlot, Profile::serverKnockback) &&
	    server(Profile::actorSetMotionSlot, Profile::actorSetMotion) &&
	    hook(Profile::mobKnockback, &onKnockback, api.originalKnockback)) add({MoveModule::Velocity});
	if (check({Profile::webEntityInside}) && slot(Profile::webBlockVtable, Profile::webEntityInsideSlot, Profile::webEntityInside) &&
	    hook(Profile::webEntityInside, &onWeb, api.originalWeb)) add({MoveModule::NoWeb});
	if (check({Profile::actorMove, Profile::localActorMove, Profile::playerActorMove, Profile::localMoveCall, Profile::serverMoveCall}) &&
	    slot(Profile::actorVtable, Profile::actorMoveSlot, Profile::actorMove) &&
	    local(Profile::actorMoveSlot, Profile::localActorMove) && server(Profile::actorMoveSlot, Profile::playerActorMove)) {
		if (check({Profile::actorStepHeightRead}) && hook(Profile::actorMove, &onActorMove, api.originalMove)) add({MoveModule::Step});
		if (api.position && check({Profile::actorCollisionFlag, Profile::actorCollisionBranch, Profile::isCreativePlayer}) &&
		    local(Profile::creativePlayerSlot, Profile::isCreativePlayer) && server(Profile::creativePlayerSlot, Profile::isCreativePlayer)) {
			bind(api.creative, Profile::isCreativePlayer);
			void* continuation = nullptr;
			auto* c = address(Profile::actorCollisionBranch);
			if (hookStatus(HookLifetime::create(c, reinterpret_cast<void*>(&collisionFlagDetour), &continuation), Profile::actorCollisionBranch)) {
				bindCollisionFlagBridge(&collisionFlag, continuation);
				if (hookStatus(MH_EnableHook(c), Profile::actorCollisionBranch)) add({MoveModule::Spectator});
			}
		}
	}
	if ((mask & moveBit(MoveModule::Spectator)) && check({Profile::fullScreenEffectCall, Profile::fullScreenEffectRender,
	                                                    Profile::insideBlockOverlayDraw, Profile::insideBlockOverlayDone})) {
		finishBlockOverlay = base + Profile::insideBlockOverlayDone.rva;
		if (hook(Profile::insideBlockOverlayDraw, &insideBlockOverlayDetour, continueBlockOverlay))
			Diagnostics::write("Spectator: inside-block overlay suppression installed.");
	}
	bound.store(mask, std::memory_order_release);
	Diagnostics::write("Movement: verified binding mask %06X (full=%06X).", mask, allMoveModules);
	for (unsigned i = 0; i < moveCount; ++i)
		if (!(mask & moveBit(static_cast<MoveModule>(i)))) Diagnostics::write("Movement unavailable: %s.", moveEntries[i].name.data());
}

}  // namespace Horion::Win32::NativeMovement
