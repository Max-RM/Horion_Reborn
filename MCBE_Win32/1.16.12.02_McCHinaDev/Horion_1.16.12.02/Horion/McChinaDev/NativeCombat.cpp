#include "NativeCombat.h"

#include "NativeCamera.h"
#include "NativeConstruction.h"
#include "NativeMisc.h"
#include "../Common/PlayerTools.h"
#include "../Common/Visual.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <mutex>
#include <type_traits>

namespace Horion::McChinaDev::NativeCombat {
namespace {

using namespace Win32;
using Attack = bool(__thiscall*)(void*, const void*);
using Build = bool(__thiscall*)(void*, const BlockPosition*, std::uint8_t);
using Name = const GameString*(__thiscall*)(const void*);
using Test = bool(__thiscall*)(const void*);

struct CombatApi {
	const std::uint8_t* base = nullptr;
	NativeBuildReach::RegionClip clip = nullptr;
	Native::QueryActors actors = nullptr;
	void*(__thiscall* entityHit)(void*, const Position*, const Position*, const void*, const Position*) = nullptr;
	const void*(__thiscall* selected)(const void*) = nullptr;
	const void*(__thiscall* stackAt)(const void*, int) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* chunk)(const void*, const std::array<int, 2>*) = nullptr;
	void(__cdecl* hotbar)(void*, int) = nullptr;
	void(__thiscall* jump)(void*) = nullptr;
	void(__thiscall* swing)(void*) = nullptr;
	int(__thiscall* useTime)(const void*) = nullptr;
	Test alive = nullptr, grounded = nullptr, inWater = nullptr;
	Test empty = nullptr;
	Name name = nullptr;
	bool crystalActor = false;
} api;

constexpr auto pickTuners = combatBit(CombatModule::Hitbox) | combatBit(CombatModule::Reach);
constexpr auto cursorModules = pickTuners | combatBit(CombatModule::AutoClicker) | combatBit(CombatModule::TriggerBot) |
                               combatBit(CombatModule::CrystalAura);
constexpr auto attackFilters = combatBit(CombatModule::Teams) | combatBit(CombatModule::Criticals);
constexpr auto selectionOnly = pickTuners | combatBit(CombatModule::Teams);
constexpr float meleeLimit = 7.f;

std::uint32_t bound = 0;
std::atomic<std::uint32_t> selected{0};
std::atomic<bool> stopping{false};
std::mutex mutex;
CombatSettings configured;

struct HostScope {
	BuildContext world{};
	const void* level = nullptr;
	std::uint64_t id = 0;
	ULONGLONG verifiedUntil = 0;
} host;

struct Session {
	BuildContext world{};
	const void* client = nullptr;
	std::uint64_t playerId = 0;
	ULONGLONG pickedAt = 0, nextAttack = 0, nextUse = 0, nextCrystal = 0, lastMelee = 0, jumpUntil = 0;
	std::uint64_t lastMob = 0, lockedMob = 0, jumpMob = 0;
};
static_assert(std::is_trivially_destructible_v<Session>);
thread_local Session session;

struct BowMarker {
	BuildContext world;
	const void* client;
	Position point;
	ULONGLONG expires;
};
std::optional<BowMarker> bowMarker;

std::uint32_t active() {
	return stopping.load(std::memory_order_acquire) ? 0 : selected.load(std::memory_order_acquire);
}

bool hasTable(const void* object, std::uint32_t table) { return hasNativeVtable(api.base, object, table); }
bool finite(Position p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
bool finite(ViewAngles v) { return std::isfinite(v.pitch) && std::isfinite(v.yaw); }
float distance(Position a, Position b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
bool validId(std::uint64_t id) { return id && id != UINT64_MAX; }

const void* localRegion(const void* client, const BuildContext& world, ULONGLONG now) {
	using namespace Profile;
	if (!world.level || !client || Native::localPlayerClient(api.base, world.player) != client ||
	    !(Native::localWorld(api.base, client) == Native::LocalWorld{world.localServer, world.player}) ||
	    field<const void*>(world.player, actorLevelOffset) != world.level || !api.alive(world.player)) return nullptr;
	const auto* region = Native::actorRegion(api.base, world.player);
	const auto* dimension = Native::regionDimension(api.base, region);
	if (!dimension || field<const void*>(dimension, dimensionLevelOffset) != world.level || field<int>(dimension, dimensionIdOffset) != world.dimension)
		return nullptr;
	const auto* server = Native::hostedLevel(api.base, world.localServer);
	const auto id = field<std::uint64_t>(world.player, actorUniqueIdOffset);
	if (!server || server == world.level || !validId(id)) return nullptr;
	if (!NativeConstruction::sameWorld(session.world, world) || session.client != client || session.playerId != id)
		session = {world, client, id};
	const std::lock_guard lock(mutex);
	if (!NativeConstruction::sameWorld(host.world, world) || host.level != server || host.id != id) host = {world, server, id};
	return now < host.verifiedUntil ? region : nullptr;
}

void* gameMode(const void* player) {
	auto* mode = field<void*>(player, Profile::playerGameModeOffset);
	return (hasTable(mode, Profile::gameModeVtable) || hasTable(mode, Profile::survivalModeVtable)) &&
	       field<const void*>(mode, Profile::gameModePlayerOffset) == player ? mode : nullptr;
}

template <typename Method>
Method modeMethod(const void* mode, unsigned slot) {
	return field<Method>(field<const void*>(mode, 0), slot * sizeof(void*));
}

const void* itemType(const void* stack) {
	if (!hasTable(stack, Profile::itemStackVtable) || api.empty(stack)) return nullptr;
	const auto* holder = field<const void*>(stack, Profile::stackItemOffset);
	return holder ? field<const void*>(holder, 0) : nullptr;
}

std::string_view itemName(const void* item) {
	if (!item) return {};
	auto name = Native::stringView(reinterpret_cast<const GameString*>(static_cast<const std::uint8_t*>(item) + Profile::itemFullNameOffset), 80);
	if (name.substr(0, 5) == "item.") name.remove_prefix(5);
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	if (name.size() >= 5 && name.substr(name.size() - 5) == ".name") name.remove_suffix(5);
	return name;
}

bool weapon(std::string_view name) {
	return (name.size() >= 6 && name.substr(name.size() - 6) == "_sword") ||
	       (name.size() >= 4 && name.substr(name.size() - 4) == "_axe") || name == "trident";
}

bool selectWeapon(void* client, const void* supplies) {
	if (!supplies || !api.hotbar) return false;
	const auto* inventory = field<const void*>(supplies, Profile::backingInventoryOffset);
	if (!hasTable(inventory, Profile::inventoryVtable)) return false;
	const int current = field<int>(supplies, Profile::selectedSlotOffset);
	if (current < 0 || current >= 9) return false;
	int best = current, rank = 0;
	for (int slot = 0; slot < 9; ++slot) {
		PlayerItem item;
		classifyPlayerItem(item, itemName(itemType(api.stackAt(inventory, slot))), false);
		if (item.weaponRank > rank || (slot == current && item.weaponRank == rank)) {
			best = slot;
			rank = item.weaponRank;
		}
	}
	if (best == current || !active()) return false;
	api.hotbar(client, best + 1);
	return true;
}

// This is the unextended solid-block ray, including while Build Reach is on.
bool visible(const void* region, const Position& start, const Position& end) {
	if (!finite(start) || !finite(end)) return false;
	if (distance(start, end) < .001f) return true;
	alignas(4) std::array<std::uint8_t, Profile::hitResultSize> hit{};
	if (api.clip(region, hit.data(), &start, &end, false, false, 200, false, false, false) != hit.data()) return false;
	const auto type = field<int>(hit.data(), Profile::hitTypeOffset);
	return type == 2 || type == 3;
}

struct Target {
	const void* actor;
	std::uint64_t id;
	VisualBounds bounds;
	Position center;
	float distance;
	bool crystal;
};

bool sameDimension(const BuildContext& world, const void* region, const void* actor) {
	if (!actor || actor == world.player || field<const void*>(actor, Profile::actorLevelOffset) != world.level) return false;
	const auto* dimension = Native::regionDimension(api.base, region);
	return dimension && Native::regionDimension(api.base, Native::actorRegion(api.base, actor)) == dimension;
}

std::optional<Target> readTarget(const BuildContext& world, const void* region, Position eye, const void* actor) {
	using Type = int(__thiscall*)(const void*);
	const auto typeOf = Native::actorMethod<Type>(api.base, actor, Profile::actorTypeSlot);
	const auto alive = Native::actorMethod<Test>(api.base, actor, Profile::actorAliveSlot);
	if (!typeOf || !alive || !sameDimension(world, region, actor) || !alive(actor)) return {};
	const auto type = typeOf(actor);
	const bool crystal = api.crystalActor && hasTable(actor, Profile::crystalActorVtable);
	if (!crystal && (!(type & 0x100) || (type & 0xff) == 63)) return {};
	const auto id = field<std::uint64_t>(actor, Profile::actorUniqueIdOffset);
	const auto bounds = field<VisualBounds>(actor, Profile::actorBoundsOffset);
	if (!validId(id) || !finite(bounds.lo) || !finite(bounds.hi) || bounds.hi.x <= bounds.lo.x ||
	    bounds.hi.y <= bounds.lo.y || bounds.hi.z <= bounds.lo.z) return {};
	const Position center{(bounds.lo.x + bounds.hi.x) * .5f, (bounds.lo.y + bounds.hi.y) * .5f, (bounds.lo.z + bounds.hi.z) * .5f};
	return Target{actor, id, bounds, center, distance(eye, center), crystal};
}

std::vector<Target> nearby(const BuildContext& world, const void* region, Position eye, float range) {
	const Native::ActorQueryBox box{{eye.x - range, eye.y - range, eye.z - range}, {eye.x + range, eye.y + range, eye.z + range}};
	Native::ActorSpan span;
	if (api.actors(region, &span, world.player, &box, true) != &span || !span.data) return {};
	std::vector<Target> result;
	for (int i = 0; i < std::min(span.count, 256); ++i) {
		if (auto actor = readTarget(world, region, eye, span.data[i]); actor && actor->distance <= range) result.push_back(*actor);
	}
	std::sort(result.begin(), result.end(), [](const Target& a, const Target& b) { return a.distance < b.distance; });
	return result;
}

const std::uint8_t* solidHit(const BuildContext& world) {
	return static_cast<const std::uint8_t*>(world.level) + Profile::levelSolidHitOffset;
}

bool useBlock(void* mode, const void* region, const void* hit, Position eye, float range, bool crystal) {
	using namespace Profile;
	if (!hit || field<int>(hit, hitTypeOffset) != 0) return false;
	const auto cell = field<BlockPosition>(hit, hitBlockOffset);
	const auto face = field<std::uint8_t>(hit, hitFaceOffset);
	const auto point = field<Position>(hit, hitPointOffset);
	if (face >= 6 || (crystal && face != 1) || !validWorldCell(cell) || !finite(point) || distance(eye, point) > range ||
	    cell[1] >= field<std::int16_t>(region, regionHeightOffset)) return false;
	const std::array<int, 2> chunk{cell[0] >> 4, cell[2] >> 4};
	if (!api.chunk(region, &chunk)) return false;
	if (crystal) {
		const auto* block = api.block(region, &cell);
		const auto* holder = hasTable(block, blockVtable) ? field<const void*>(block, blockLegacyOffset) : nullptr;
		const auto* legacy = holder ? field<const std::uint8_t*>(holder, 0) : nullptr;
		if (!legacy) return false;
		const auto name = Native::stringView(reinterpret_cast<const GameString*>(legacy + blockLegacyNameOffset), 80);
		if (name != "obsidian" && name != "bedrock") return false;
	}
	if (!active()) return false;
	modeMethod<Build>(mode, gameModeBuildSlot)(mode, &cell, face);
	return true;
}

void repeatAttack(void* mode, void* player, const Target& target) {
	if (active() && modeMethod<Attack>(mode, Profile::gameModeAttackSlot)(mode, target.actor) && api.swing) api.swing(player);
}

bool descending(const void* player) {
	return !api.grounded(player) && field<Position>(player, Profile::actorMotionOffset).y < -.02f;
}

std::optional<Position> aimAt(void* client, const BuildContext& world, const void* region, Position eye, ViewAngles view,
                             const std::vector<Target>& targets, const CombatSettings& settings, int bowTicks) {
	const bool bow = bowTicks > 0;
	const Target* best = nullptr;
	float bestAngle = std::numeric_limits<float>::max();
	for (const auto& mob : targets) {
		if (mob.crystal || (!bow && mob.distance > settings.aimRange)) continue;
		const auto wanted = anglesTo(eye, mob.center);
		if (!wanted) continue;
		const float yaw = std::abs(std::remainder(wanted->yaw - view.yaw, 360.f));
		const float pitch = std::abs(wanted->pitch - view.pitch);
		if (yaw > (bow ? 80.f : settings.horizontalCone * .5f) || pitch > (bow ? 55.f : settings.verticalCone * .5f)) continue;
		const bool locked = settings.aimLock && session.lockedMob == mob.id;
		if ((!locked && yaw + pitch >= bestAngle) || !visible(region, eye, mob.center)) continue;
		best = &mob;
		bestAngle = yaw + pitch;
		if (locked) break;
	}
	session.lockedMob = best && settings.aimLock ? best->id : 0;
	if (!best) return {};
	auto point = best->center;
	if (bow && settings.predict) {
		const auto velocity = field<Position>(best->actor, Profile::actorMotionOffset);
		if (finite(velocity) && distance(velocity, {}) < 2.f) {
			const auto lead = std::min(best->distance / 3.f, 12.f);
			point = {point.x + velocity.x * lead, point.y + velocity.y * lead, point.z + velocity.z * lead};
		}
	}
	const auto charge = std::clamp((Profile::bowUseDuration - bowTicks) / 20.f, .1f, 1.f);
	const auto angle = bow ? bowAngle(eye, point, charge * (charge + 2.f)) : anglesTo(eye, point);
	if (!angle || !active()) return {};
	const float verticalSpeed = settings.aimVertical ? settings.verticalSpeed * .12f : 0.f;
	const auto next = stepAim(view, *angle, bow ? 8.f : settings.horizontalSpeed * .12f, bow ? 8.f : verticalSpeed);
	if (!NativeCamera::turnTo(client, world, next)) return {};
	return bow && settings.visualize ? std::optional<Position>{point} : std::nullopt;
}

ULONGLONG delay(int ticks) { return 50 * std::clamp(ticks, 1, 20); }

}  // namespace

std::uint32_t install(const std::uint8_t* base, bool hostTick, bool attackHook, bool cameraHeading) {
	using namespace Profile;
	api.base = base;
	const auto checked = [base](std::initializer_list<Signature> signatures) {
		return std::all_of(signatures.begin(), signatures.end(), [base](const auto& s) { return Native::matches(base, s); });
	};
	const auto slot = [base](std::uint32_t table, unsigned index, const Signature& s) { return Native::matchesVirtual(base, table, index, s); };
	const auto local = [&](unsigned index, const Signature& s) { return slot(localPlayerVtable, index, s); };
	const auto bind = [base](auto& method, const Signature& s) { method = reinterpret_cast<std::remove_reference_t<decltype(method)>>(base + s.rva); };
	if (!hostTick || !checked({getMinecraftLevel, serverLevelOwner, localPlayerClientStore, actorUniqueIdAccess,
	                           getActorRegion, regionDimensionLoad, dimensionLevelLoad, getDimensionId}) ||
	    !local(actorAliveSlot, mobAlive)) return 0;
	bind(api.alive, mobAlive);
	if (attackHook && local(actorNameSlot, visualActorName) && slot(remotePlayerVtable, actorNameSlot, visualActorName)) {
		bind(api.name, visualActorName);
		bound |= combatBit(CombatModule::Teams);
	}
	api.clip = NativeBuildReach::originalClip();
	const bool cursor = api.clip != nullptr;
	if (!api.clip && checked({regionClip})) bind(api.clip, regionClip);
	if (!api.clip || !checked({visualActorSpan, visualActorSpanCall, visualActorBounds}) || !slot(actorVtable, actorTypeSlot, actorType) ||
	    !slot(mobVtable, actorAliveSlot, mobAlive)) return bound;
	bind(api.actors, visualActorSpan);
	api.crystalActor = checked({crystalActorConstructor}) && slot(crystalActorVtable, actorTypeSlot, actorType);
	if (cursor && checked({combatEntityPick, makeEntityHit, getSolidHit, finalPickLimit})) {
		bind(api.entityHit, makeEntityHit);
		bound |= pickTuners;
	}
	if (checked({playerSelectedItem, inventorySelectedItem, isItemStackEmpty, visualItemName})) {
		bind(api.selected, playerSelectedItem);
		bind(api.empty, isItemStackEmpty);
		if (checked({selectHotbar, selectHotbarCall, selectHotbarStore}) && slot(inventoryVtable, inventoryItemSlot, getInventoryItem)) {
			bind(api.hotbar, selectHotbar);
			bind(api.stackAt, getInventoryItem);
		}
	}
	if (cameraHeading && api.selected && local(actorRotationSlot, setActorRotation)) {
		bound |= combatBit(CombatModule::Aimbot);
		if (checked({bowItemConstructor, bowUseDurationStore, actorMotionStore}) && local(playerItemUseSlot, playerItemUseTime)) {
			bind(api.useTime, playerItemUseTime);
			bound |= combatBit(CombatModule::BowAimbot);
		}
	}
	const bool attack = attackHook || (checked({gameModeOwner, playerGameModeStore}) && slot(gameModeVtable, gameModeAttackSlot, gameModeAttack) &&
	                                   slot(survivalModeVtable, gameModeAttackSlot, survivalAttack));
	if (!attack) return bound;
	if (local(localPlayerSwingSlot, localPlayerSwing)) bind(api.swing, localPlayerSwing);
	bound |= combatBit(CombatModule::Killaura);
	if (cursor) bound |= combatBit(CombatModule::TriggerBot);
	if (attackHook && local(actorGroundSlot, actorOnGround) && local(actorWaterSlot, actorInWater) && local(playerGroundJumpSlot, localJumpFromGround) &&
	    checked({localJumpCall, playerJumpDispatch, mobJumpMotion})) {
		bind(api.grounded, actorOnGround);
		bind(api.inWater, actorInWater);
		bind(api.jump, localJumpFromGround);
		bound |= combatBit(CombatModule::Criticals);
	}
	if (cursor && api.selected && checked({regionLoadedChunk, regionChunkCall}) &&
	    slot(gameModeVtable, gameModeBuildSlot, gameModeBuild) && slot(survivalModeVtable, gameModeBuildSlot, survivalBuild)) {
		bind(api.chunk, regionLoadedChunk);
		if (api.swing) bound |= combatBit(CombatModule::AutoClicker);
		if (api.crystalActor && checked({crystalItemConstructor, blockLegacyNameStore}) && slot(regionVtable, getBlockSlot, getRegionBlock)) {
			bind(api.block, getRegionBlock);
			bound |= combatBit(CombatModule::CrystalAura);
		}
	}
	return bound;
}

void configure(const CombatSettings& settings) {
	const std::lock_guard lock(mutex);
	configured = settings;
	selected.store(settings.mask() & bound, std::memory_order_release);
}

void observeHost(const void* player) noexcept {
	using namespace Profile;
	if (!active() || !hasTable(player, serverPlayerVtable)) return;
	const std::lock_guard lock(mutex);
	if (!host.level || field<const void*>(player, actorLevelOffset) != host.level ||
	    field<std::uint64_t>(player, actorUniqueIdOffset) != host.id) return;
	const auto* dimension = Native::regionDimension(api.base, Native::actorRegion(api.base, player));
	const bool matched = dimension && field<const void*>(dimension, dimensionLevelOffset) == host.level &&
	                     field<int>(dimension, dimensionIdOffset) == host.world.dimension;
	host.verifiedUntil = matched ? GetTickCount64() + 1500 : 0;
}

bool interceptsAttack() { return (active() & attackFilters) != 0; }
bool wantsPick() { return (active() & cursorModules) != 0; }

void pick(const void* client, const BuildContext& world, const NativeBuildReach::CursorRay* ray) {
	using namespace Profile;
	const auto flags = active() & cursorModules;
	if (!flags) return;
	session.pickedAt = 0;
	if (!ray || !finite(ray->start) || !finite(ray->end)) return;
	const auto now = GetTickCount64();
	const auto* region = localRegion(client, world, now);
	if (!region || ray->region != region) return;
	const float length = distance(ray->start, ray->end);
	if (!std::isfinite(length) || length < .001f) return;
	session.pickedAt = now;
	const bool reach = flags & combatBit(CombatModule::Reach);
	const bool hitbox = flags & combatBit(CombatModule::Hitbox);
	if (!reach && !hitbox) return;
	const auto* hit = solidHit(world);
	const int kind = field<int>(hit, hitTypeOffset);
	if (kind != 0 && kind != 2 && kind != 3) return;
	CombatSettings settings;
	{
		const std::lock_guard lock(mutex);
		settings = configured;
	}
	const Position direction{(ray->end.x - ray->start.x) / length, (ray->end.y - ray->start.y) / length, (ray->end.z - ray->start.z) / length};
	const float range = reach ? std::clamp(settings.reach, 3.f, meleeLimit) : std::min(length, 4.f);
	const float blockDistance = kind == 0 ? distance(ray->start, field<Position>(hit, hitPointOffset)) : range;
	if (!std::isfinite(blockDistance)) return;
	float closest = std::min(range, blockDistance);
	const void* chosen = nullptr;
	Position contact{};
	for (const auto& target : nearby(world, region, ray->start, range + 6.f)) {
		if (target.crystal) continue;
		auto box = target.bounds;
		if (hitbox) {
			const auto half = std::clamp(settings.boxWidth, .6f, 10.f) * .5f;
			box = {{target.center.x - half, box.lo.y, target.center.z - half},
			       {target.center.x + half, box.lo.y + std::clamp(settings.boxHeight, 1.8f, 10.f), target.center.z + half}};
		}
		const auto intersection = rayHitBox(ray->start, direction, box.lo, box.hi, closest);
		if (!intersection || *intersection >= closest || !visible(region, ray->start, target.center)) continue;
		const Position point{ray->start.x + direction.x * *intersection, ray->start.y + direction.y * *intersection,
		                     ray->start.z + direction.z * *intersection};
		if (!visible(region, ray->start, point)) continue;
		closest = *intersection;
		chosen = target.actor;
		contact = point;
	}
	if (!chosen || !(active() & pickTuners)) return;
	const Position end{ray->start.x + direction.x * range, ray->start.y + direction.y * range, ray->start.z + direction.z * range};
	api.entityHit(const_cast<std::uint8_t*>(hit), &ray->start, &end, chosen, &contact);
}

bool deferOrDeny(const BuildContext& world, const void* actor) {
	const auto flags = active() & attackFilters;
	if (!flags || !world.level || !actor) return false;
	const auto now = GetTickCount64();
	const auto* client = Native::localPlayerClient(api.base, world.player);
	if (!client || NativeMisc::surveying(client)) return false;
	const auto* region = localRegion(client, world, now);
	if (!region) return false;
	if ((flags & combatBit(CombatModule::Teams)) && hasTable(actor, Profile::remotePlayerVtable) && sameDimension(world, region, actor)) {
		bool sameColor;
		{
			const std::lock_guard lock(mutex);
			sameColor = configured.sameColor;
		}
		if (sameColor) {
			const auto own = teamColor(Native::stringView(api.name(world.player), 128));
			if (own && own == teamColor(Native::stringView(api.name(actor), 128))) return true;
		}
	}
	if (!(flags & combatBit(CombatModule::Criticals))) return false;
	const auto eye = Native::actorPosition(world.player);
	const auto target = eye ? readTarget(world, region, *eye, actor) : std::nullopt;
	if (!target || target->crystal || target->distance > meleeLimit) return false;
	if (session.jumpMob && now < session.jumpUntil) {
		if (target->id != session.jumpMob) return false;
		if (!descending(world.player)) return true;
		session.jumpMob = 0;
		return false;
	}
	if (!api.grounded(world.player) || api.inWater(world.player) || !visible(region, *eye, target->center) || !active()) return false;
	api.jump(const_cast<void*>(world.player));
	if (!(field<Position>(world.player, Profile::actorMotionOffset).y > .05f)) return false;
	session.jumpMob = target->id;
	session.jumpUntil = now + 850;
	return true;
}

void tick(void* client, const BuildContext& world, bool playing, bool left, bool right, bool blockUseAllowed) {
	const auto flags = active();
	if (!playing || !flags) return pause(client);
	const auto now = GetTickCount64();
	const auto* region = localRegion(client, world, now);
	if (!region || !(flags & ~selectionOnly)) return;
	auto* player = const_cast<void*>(world.player);
	const auto eye = Native::actorPosition(player);
	const auto view = field<ViewAngles>(player, Profile::actorPitchOffset);
	if (!eye || !finite(view)) return;
	const auto on = [flags](CombatModule module) { return (flags & combatBit(module)) != 0; };
	CombatSettings settings;
	{
		const std::lock_guard lock(mutex);
		settings = configured;
	}
	const auto* supplies = field<const void*>(player, Profile::playerInventoryOffset);
	const bool hasSupplies = api.selected && hasTable(supplies, Profile::inventoryProxyVtable);
	const auto* held = hasSupplies ? itemType(api.selected(player)) : nullptr;
	const auto name = itemName(held);
	const bool withWeapon = weapon(name);
	const int bowTicks = on(CombatModule::BowAimbot) && right && hasTable(held, Profile::bowItemVtable) ? api.useTime(player) : 0;
	const bool bow = bowTicks > 0 && bowTicks <= Profile::bowUseDuration;
	const bool aim = on(CombatModule::Aimbot) && (!settings.requireClick || left) && (!settings.requireWeapon || withWeapon);
	const bool autoClick = on(CombatModule::AutoClicker) && (!settings.weapons || withWeapon);
	const bool clicking = autoClick && (!settings.hold || left);
	const bool melee = on(CombatModule::Killaura);
	const bool crystal = on(CombatModule::CrystalAura);
	const auto* hit = session.pickedAt && now - session.pickedAt <= 250 ? solidHit(world) : nullptr;
	const auto* picked = (on(CombatModule::TriggerBot) || clicking) && hit && field<int>(hit, Profile::hitTypeOffset) == 1 ?
	                     field<const void*>(hit, Profile::hitActorOffset) : nullptr;
	const auto targets = (bow || aim || melee || crystal || session.jumpMob || picked) ? nearby(world, region, *eye, bow ? 64.f : 10.f) : std::vector<Target>{};
	std::optional<Position> point;
	if (bow || aim) point = aimAt(client, world, region, *eye, view, targets, settings, bow ? bowTicks : 0);
	else session.lockedMob = 0;
	if (on(CombatModule::BowAimbot)) {
		const std::lock_guard lock(mutex);
		bowMarker = point ? std::optional<BowMarker>{{world, client, *point, now + 250}} : std::nullopt;
	}
	auto* mode = gameMode(player);
	if (!mode || bow) return;
	const auto visibleTarget = [&](const Target& mob) { return visible(region, *eye, mob.center); };
	if (session.jumpMob) {
		if (!on(CombatModule::Criticals) || now >= session.jumpUntil) session.jumpMob = 0;
		else {
			if (!descending(player)) return;
			const auto id = session.jumpMob;
			session.jumpMob = 0;
			for (const auto& mob : targets) {
				if (mob.id == id && !mob.crystal && mob.distance <= meleeLimit && visibleTarget(mob)) {
					session.nextAttack = now + 50;
					repeatAttack(mode, player, mob);
					break;
				}
			}
			return;
		}
	}
	if (blockUseAllowed && autoClick && settings.rightClick && (!settings.hold || right) && now >= session.nextUse) {
		session.nextUse = now + delay(settings.autoDelay);
		if (useBlock(mode, region, hit, *eye, 5.f, false)) return;
	}
	if (crystal && now >= session.nextCrystal) {
		session.nextCrystal = now + 250;
		for (const auto& mob : targets) {
			if (mob.crystal && mob.distance <= settings.crystalRange && visibleTarget(mob)) {
				repeatAttack(mode, player, mob);
				return;
			}
		}
		if (blockUseAllowed && settings.autoPlaceCrystal && hasTable(held, Profile::crystalItemVtable) &&
		    useBlock(mode, region, hit, *eye, std::min(5.f, float(settings.crystalRange)), true)) return;
	}
	if (now < session.nextAttack) return;
	if (picked) {
		// The cursor may still refer to an actor removed after the render callback.
		const auto mob = std::find_if(targets.begin(), targets.end(), [picked](const Target& target) { return target.actor == picked; });
		if (mob != targets.end() && !mob->crystal && mob->distance <= meleeLimit && visibleTarget(*mob)) {
			session.nextAttack = now + delay(clicking ? settings.autoDelay : settings.clickDelay);
			repeatAttack(mode, player, *mob);
			return;
		}
	}
	const Target* chosen = nullptr;
	if (melee) {
		for (const auto& mob : targets) {
			if (mob.crystal || mob.distance > settings.meleeRange ||
			    (settings.hurtTime && mob.id == session.lastMob && now - session.lastMelee < 500) || !visibleTarget(mob)) continue;
			if (!chosen) chosen = &mob;
			if (!settings.multiTarget || mob.id != session.lastMob) { chosen = &mob; break; }
		}
	}
	if (chosen) {
		if (settings.autoWeapon && hasSupplies && selectWeapon(client, supplies)) return;
		session.lastMob = chosen->id;
		session.lastMelee = now;
		session.nextAttack = now + delay(settings.meleeDelay);
		repeatAttack(mode, player, *chosen);
	} else if (clicking && active()) {
		session.nextAttack = now + delay(settings.autoDelay);
		api.swing(player);
	}
}

void pause(const void* client) {
	if (session.client != client) return;
	session = {};
	const std::lock_guard lock(mutex);
	if (bowMarker && bowMarker->client == client) bowMarker.reset();
}

std::optional<Position> marker(const BuildContext& world, std::uint64_t now) {
	if (!(active() & combatBit(CombatModule::BowAimbot))) return {};
	const std::lock_guard lock(mutex);
	return bowMarker && bowMarker->expires > now && NativeConstruction::sameWorld(bowMarker->world, world) ?
	       std::optional<Position>{bowMarker->point} : std::nullopt;
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

}  // namespace Horion::McChinaDev::NativeCombat
