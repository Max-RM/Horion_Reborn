#include "NativeCombat.h"

#include "Diagnostics.h"
#include "NativeAbi.h"
#include "WorldTools.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <type_traits>

namespace Horion::Win32::NativeCombat {
namespace {

struct Box { Position lo, hi; };
struct NativeBox { Box bounds; bool empty = false; };
struct Span { int count = 0; const void* const* actors = nullptr; };
struct Target { const void* actor; std::uint64_t id; Position center; Box bounds; float distance; bool crystal; };
using Attack = bool(__thiscall*)(void*, const void*);
using Build = bool(__thiscall*)(void*, const BlockPosition*, std::uint8_t);
using Name = const GameString*(__thiscall*)(const void*);
struct Api {
	const std::uint8_t* base = nullptr;
	PlayingWorld local = nullptr;
	Span*(__thiscall* entities)(const void*, Span*, const NativeBox*, int, int, const void* const*) = nullptr;
	RegionClip clip = nullptr;
	void*(__thiscall* entityHit)(void*, const Position*, const Position*, const void*, const Position*) = nullptr;
	void(__thiscall* rotate)(void*, const ViewAngles*) = nullptr;
	const void*(__thiscall* selected)(const void*) = nullptr;
	const void*(__thiscall* stackAt)(const void*, int) = nullptr;
	bool(__thiscall* empty)(const void*) = nullptr;
	bool(__thiscall* alive)(const void*) = nullptr;
	int(__thiscall* useTime)(const void*) = nullptr;
	void(__fastcall* hotbar)(void*, int) = nullptr;
	void(__thiscall* jump)(void*) = nullptr;
	void(__thiscall* swing)(void*) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* chunk)(const void*, const std::array<int, 2>*) = nullptr;
	Name name = nullptr;
} api;

std::atomic<std::uint32_t> bound{0}, enabled{0};
std::atomic<bool> stopping{false};
std::mutex mutex;
CombatSettings configured;
struct Key { const void* level = nullptr; const void* player = nullptr; const void* host = nullptr; int dimension = 0; };
Key key(const BuildContext& w) { return {w.level, w.player, w.localServer, w.dimension}; }
bool same(Key a, Key b) { return a.level == b.level && a.player == b.player && a.host == b.host && a.dimension == b.dimension; }
struct Memory {
	Key world;
	ULONGLONG nextAttack = 0, nextCrystal = 0, nextUse = 0, lastMelee = 0, jumpUntil = 0;
	std::uint64_t lastMob = 0, lockedMob = 0, jumpMob = 0;
};
thread_local Memory memory;
static_assert(std::is_trivially_destructible_v<Memory>);
Key markerWorld;
std::optional<Position> targetMarker;
ULONGLONG markerTime = 0;

bool table(const void* p, unsigned rva) { return hasNativeVtable(api.base, p, rva); }
bool active(CombatModule id) { return enabled.load(std::memory_order_acquire) & combatBit(id); }
bool finite(Position p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
float distance(Position a, Position b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

template <typename T>
T method(const void* object, unsigned slot) {
	if (!object) return nullptr;
	const auto image = reinterpret_cast<std::uintptr_t>(api.base);
	const auto vtable = field<std::uintptr_t>(object, 0) - image;
	if (vtable < Profile::textRva + Profile::textSize || vtable > Profile::nativeDataEnd - (slot + 1) * sizeof(void*)) return nullptr;
	const auto target = field<std::uintptr_t>(api.base + vtable, slot * sizeof(void*));
	const auto rva = target - image;
	return rva >= Profile::textRva && rva - Profile::textRva < Profile::textSize ? reinterpret_cast<T>(target) : nullptr;
}

void* gameMode(const void* player) {
	auto* mode = field<void*>(player, Profile::playerGameModeOffset);
	if ((!table(mode, Profile::gameModeVtable) && !table(mode, Profile::survivalModeVtable)) ||
	    field<const void*>(mode, Profile::gameModePlayerOffset) != player) return nullptr;
	return mode;
}

const void* region(const BuildContext& w) {
	if (!w.level || !w.localServer || !table(w.player, Profile::localPlayerVtable) ||
	    field<const void*>(w.player, Profile::actorLevelOffset) != w.level || !api.alive(w.player)) return nullptr;
	const auto* value = field<const void*>(w.player, Profile::playerRegionOffset);
	return table(value, Profile::blockSourceVtable) ? value : nullptr;
}

std::string_view text(const GameString* s) {
	if (!s || !s->length || s->length > 128 || s->length > s->capacity || s->capacity < 15) return {};
	const auto* data = s->capacity < 16 ? s->inlineText : s->heapText;
	return data ? std::string_view(data, s->length) : std::string_view{};
}

std::string_view item(const void* stack) {
	if (!table(stack, Profile::itemStackVtable) || api.empty(stack)) return {};
	const auto* ref = field<const void*>(stack, Profile::stackItemOffset);
	const auto* p = ref ? field<const std::uint8_t*>(ref, 0) : nullptr;
	if (!p) return {};
	auto name = text(reinterpret_cast<const GameString*>(p + Profile::itemNameOffset));
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	return name;
}

bool weapon(std::string_view name) {
	return (name.size() >= 6 && name.substr(name.size() - 6) == "_sword") ||
	       (name.size() >= 4 && name.substr(name.size() - 4) == "_axe") || name == "trident";
}

const void* supplies(const BuildContext& w) {
	const auto* p = field<const void*>(w.player, Profile::playerInventoryOffset);
	return table(p, Profile::playerInventoryVtable) ? p : nullptr;
}

bool selectWeapon(const BuildContext& w, const void* slots) {
	if (!api.hotbar || !api.stackAt || !slots) return false;
	const auto* inv = field<const void*>(slots, Profile::backingInventoryOffset);
	auto* client = field<void*>(w.player, Profile::playerClientOffset);
	if (!table(inv, Profile::inventoryVtable) || !table(client, Profile::clientInstanceVtable) ||
	    field<const void*>(client, Profile::clientPlayerOffset) != w.player) return false;
	constexpr std::string_view swords[]{"golden_sword", "wooden_sword", "stone_sword", "iron_sword", "diamond_sword", "netherite_sword"};
	int best = -1, rank = -1;
	for (int i = 0; i < 9; ++i) {
		const auto name = item(api.stackAt(inv, i));
		const auto found = std::find(std::begin(swords), std::end(swords), name);
		if (found != std::end(swords) && found - std::begin(swords) > rank) {
			rank = static_cast<int>(found - std::begin(swords)); best = i;
		}
	}
	if (best < 0 || field<int>(slots, Profile::selectedSlotOffset) == best) return false;
	api.hotbar(client, best + 1);
	return true; // Wait for the game's held-stack update before attacking.
}

bool visible(const void* worldRegion, Position start, Position end) {
	if (!finite(start) || !finite(end)) return false;
	alignas(8) std::array<std::uint8_t, Profile::hitResultSize> hit{};
	if (api.clip(worldRegion, hit.data(), &start, &end, 0, 0, 200, 0, 0) != hit.data()) return false;
	const auto type = field<int>(hit.data(), Profile::hitTypeOffset - Profile::levelBlockHitOffset);
	return type == 3 || type == 2;
}

std::optional<Target> readTarget(const BuildContext& w, Position eye, const void* actor) {
	if (!actor || actor == w.player || table(actor, Profile::remotePlayerVtable) || table(actor, Profile::serverPlayerVtable))
		return std::nullopt;
	using Type = int(__thiscall*)(const void*);
	using Alive = bool(__thiscall*)(const void*);
	const auto typeOf = method<Type>(actor, Profile::actorTypeSlot);
	const auto alive = method<Alive>(actor, Profile::actorAliveSlot);
	if (!typeOf || !alive || field<const void*>(actor, Profile::actorLevelOffset) != w.level || !alive(actor)) return std::nullopt;
	const auto type = typeOf(actor);
	const bool crystal = type == 71;
	if (!crystal && (!(type & 0x100) || (type & 0xff) == 63)) return std::nullopt;
	const auto box = field<Box>(actor, Profile::actorBoundsOffset);
	if (!finite(box.lo) || !finite(box.hi) || box.hi.x <= box.lo.x || box.hi.y <= box.lo.y || box.hi.z <= box.lo.z)
		return std::nullopt;
	const Position center{(box.lo.x + box.hi.x) * .5f, (box.lo.y + box.hi.y) * .5f, (box.lo.z + box.hi.z) * .5f};
	const auto id = field<std::uint64_t>(actor, Profile::actorUniqueIdOffset);
	return Target{actor, id, center, box, distance(eye, center), crystal};
}

std::vector<Target> targets(const BuildContext& w, const void* worldRegion, Position eye, float range) {
	std::vector<Target> found;
	if (!finite(eye) || !worldRegion) return found;
	const NativeBox box{{{eye.x - range, eye.y - range, eye.z - range}, {eye.x + range, eye.y + range, eye.z + range}}};
	Span span;
	const void* exclude = w.player;
	if (api.entities(worldRegion, &span, &box, 0, 1, &exclude) != &span || !span.actors) return found;
	for (int i = 0; i < std::min(span.count, 192); ++i) {
		if (auto target = readTarget(w, eye, span.actors[i]); target && target->distance <= range) found.push_back(*target);
	}
	std::sort(found.begin(), found.end(), [](const Target& a, const Target& b) { return a.distance < b.distance; });
	return found;
}

bool useBlock(void* mode, const BuildContext& w, Position eye, float range, const void* worldRegion, bool crystalOnly) {
	if (!mode || field<int>(w.level, Profile::hitTypeOffset) != 0) return false;
	const auto cell = field<BlockPosition>(w.level, Profile::hitBlockOffset);
	const auto face = field<std::uint8_t>(w.level, Profile::hitFaceOffset);
	if (!validWorldCell(cell) || face >= 6 || !(distance(eye, {cell[0] + .5f, cell[1] + .5f, cell[2] + .5f}) <= range)) return false;
	if (crystalOnly) {
		const std::array<int, 2> chunk{cell[0] >> 4, cell[2] >> 4};
		if (face != 1 || !api.chunk(worldRegion, &chunk)) return false;
		const auto* block = api.block(worldRegion, &cell);
		const auto* holder = table(block, Profile::blockVtable) ? field<const void*>(block, Profile::blockLegacyOffset) : nullptr;
		const auto* legacy = holder ? field<const std::uint8_t*>(holder, 0) : nullptr;
		if (!legacy) return false;
		auto name = text(reinterpret_cast<const GameString*>(legacy + Profile::blockVisualNameOffset));
		if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
		if (name != "obsidian" && name != "bedrock") return false;
	}
	const auto place = method<Build>(mode, Profile::gameModeBuildSlot);
	return place && place(mode, &cell, face);
}

void setMarker(const BuildContext& w, std::optional<Position> target) {
	const std::lock_guard<std::mutex> lock(mutex);
	markerWorld = key(w); targetMarker = target; markerTime = GetTickCount64();
}

}  // namespace

std::uint32_t available() { return bound.load(std::memory_order_acquire); }

void configure(const CombatSettings& settings) {
	const std::lock_guard<std::mutex> lock(mutex);
	configured = settings;
	enabled.store(settings.mask() & available(), std::memory_order_release);
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

bool wantsPick() {
	return !stopping.load(std::memory_order_acquire) && (active(CombatModule::Hitbox) || active(CombatModule::Reach));
}

void pick(const BuildContext& w) {
	const auto* worldRegion = region(w);
	if (!worldRegion || !wantsPick() || field<int>(w.level, Profile::hitTypeOffset) == 1) return;
	CombatSettings s;
	{ const std::lock_guard<std::mutex> lock(mutex); s = configured; }
	const auto eye = field<Position>(w.player, Profile::playerPositionOffset);
	const auto direction = lookDirection(field<ViewAngles>(w.player, Profile::playerPitchYawOffset));
	const auto range = active(CombatModule::Reach) ? std::clamp(s.reach, 3.f, 7.f) : 4.f;
	const void* chosen = nullptr;
	Position contact{};
	float closest = range;
	for (const auto& mob : targets(w, worldRegion, eye, range + 3.f)) {
		if (mob.crystal) continue;
		auto box = mob.bounds;
		if (active(CombatModule::Hitbox)) {
			const auto half = .5f * std::clamp(s.boxWidth, .6f, 10.f);
			box = {{mob.center.x - half, box.lo.y, mob.center.z - half},
			       {mob.center.x + half, box.lo.y + std::clamp(s.boxHeight, 1.8f, 10.f), mob.center.z + half}};
		}
		if (const auto hit = rayHitBox(eye, direction, box.lo, box.hi, closest); hit && *hit < closest && visible(worldRegion, eye, mob.center)) {
			closest = *hit; chosen = mob.actor;
			contact = {eye.x + direction.x * *hit, eye.y + direction.y * *hit, eye.z + direction.z * *hit};
		}
	}
	if (!chosen || !visible(worldRegion, eye, contact)) return;
	if (field<int>(w.level, Profile::hitTypeOffset) == 0 &&
	    distance(eye, field<Position>(w.level, Profile::levelBlockHitOffset + Profile::hitPointInResultOffset)) <= closest) return;
	auto* hit = const_cast<std::uint8_t*>(static_cast<const std::uint8_t*>(w.level)) + Profile::levelBlockHitOffset;
	api.entityHit(hit, &eye, &direction, chosen, &contact);
}

bool deferOrDeny(const void* player, const void* target) noexcept {
	if (stopping.load(std::memory_order_acquire) || (!active(CombatModule::Teams) && !active(CombatModule::Criticals))) return false;
	try {
		const auto w = api.local(player);
		if (!w.level || w.player != player || !target || !method<Name>(target, Profile::actorNameSlot) ||
		    field<const void*>(target, Profile::actorLevelOffset) != w.level) return false;
		if (active(CombatModule::Teams) && table(target, Profile::remotePlayerVtable)) {
			bool sameColor;
			{ const std::lock_guard<std::mutex> lock(mutex); sameColor = configured.sameColor; }
			if (sameColor) {
				const auto own = teamColor(text(api.name(player)));
				if (own && own == teamColor(text(api.name(target)))) return true;
			}
		}
		if (active(CombatModule::Criticals) && api.alive(player) && field<std::uint8_t>(player, Profile::actorOnGroundOffset)) {
			const auto mob = readTarget(w, field<Position>(player, Profile::playerPositionOffset), target);
			if (!mob || mob->crystal || mob->distance > 7.f || !mob->id || mob->id == UINT64_MAX) return false;
			if (!same(memory.world, key(w))) { memory = {}; memory.world = key(w); }
			if (memory.jumpMob && GetTickCount64() < memory.jumpUntil) return true;
			api.jump(const_cast<void*>(player));
			if (!(field<Position>(player, Profile::playerMotionOffset).y > .05f)) return false;
			memory.jumpMob = mob->id;
			memory.jumpUntil = GetTickCount64() + 850;
			return true;
		}
	} catch (...) {}
	return false;
}

void tick(const BuildContext& w, bool playing, bool left, bool right, const CombatSettings& s) {
	if (!playing || !same(memory.world, key(w))) { memory = {}; memory.world = key(w); }
	constexpr auto selectionOnly = combatBit(CombatModule::Teams) | combatBit(CombatModule::Hitbox) | combatBit(CombatModule::Reach);
	if (!playing || stopping.load(std::memory_order_relaxed) || !(s.mask() & available() & ~selectionOnly)) return;
	const auto* worldRegion = region(w);
	if (!worldRegion) return;
	const auto eye = field<Position>(w.player, Profile::playerPositionOffset);
	const auto view = field<ViewAngles>(w.player, Profile::playerPitchYawOffset);
	if (!finite(eye) || !std::isfinite(view.pitch) || !std::isfinite(view.yaw)) return;
	const auto* slots = supplies(w);
	const auto held = slots ? item(api.selected(w.player)) : std::string_view{};
	const auto now = GetTickCount64();
	const auto bowTicks = active(CombatModule::BowAimbot) && right && held == "bow" ? api.useTime(w.player) : 0;
	const bool bow = bowTicks > 0 && bowTicks <= 72000;
	const bool aim = active(CombatModule::Aimbot) && (!s.requireClick || left) && (!s.requireWeapon || weapon(held));
	const bool crystal = active(CombatModule::CrystalAura);
	const bool melee = active(CombatModule::Killaura);
	const bool clicking = active(CombatModule::AutoClicker) && (!s.hold || left) && (!s.weapons || weapon(held));
	const bool clickAssist = active(CombatModule::TriggerBot);
	const auto* picked = (clicking || clickAssist) && field<int>(w.level, Profile::hitTypeOffset) == 1
	    ? field<const void*>(w.level, Profile::hitActorOffset) : nullptr;
	const auto scan = (bow || aim || melee || crystal || memory.jumpMob || picked)
	    ? targets(w, worldRegion, eye, bow ? 64.f : 10.f) : std::vector<Target>{};
	std::optional<Position> marker;
	if (bow || aim) {
		const Target* best = nullptr;
		float bestAngle = std::numeric_limits<float>::max();
		for (const auto& mob : scan) {
			if (mob.crystal || (!bow && mob.distance > s.aimRange)) continue;
			const auto wanted = anglesTo(eye, mob.center);
			if (!wanted) continue;
			const auto dx = std::abs(std::remainder(wanted->yaw - view.yaw, 360.f)), dy = std::abs(wanted->pitch - view.pitch);
			if (dx > (bow ? 80.f : s.horizontalCone * .5f) || dy > (bow ? 55.f : s.verticalCone * .5f)) continue;
			const auto delta = dx + dy;
			if (!(s.aimLock && memory.lockedMob == mob.id) && delta >= bestAngle) continue;
			if (!visible(worldRegion, eye, mob.center)) continue;
			best = &mob; bestAngle = delta;
			if (s.aimLock && memory.lockedMob == mob.id) break;
		}
		memory.lockedMob = best && s.aimLock ? best->id : 0;
		if (best) {
			auto point = best->center;
			if (bow && s.predict) {
				const auto velocity = field<Position>(best->actor, Profile::playerMotionOffset);
				if (finite(velocity) && distance(velocity, {}) < 2.f) {
					const auto lead = std::min(best->distance / 3.f, 12.f);
					point = {point.x + velocity.x * lead, point.y + velocity.y * lead, point.z + velocity.z * lead};
				}
			}
			const auto charge = std::clamp((72000 - bowTicks) / 20.f, .1f, 1.f);
			const auto angle = bow ? bowAngle(eye, point, 3.f * (charge * charge + 2.f * charge) / 3.f) : anglesTo(eye, point);
			if (angle) {
				const auto next = stepAim(view, *angle, bow ? 8.f : s.horizontalSpeed * .12f,
				                          bow ? 8.f : s.aimVertical ? s.verticalSpeed * .12f : 0.f);
				api.rotate(const_cast<void*>(w.player), &next);
				if (bow && s.visualize) marker = point;
			}
		}
	} else memory.lockedMob = 0;
	if (active(CombatModule::BowAimbot)) setMarker(w, marker);

	auto* mode = gameMode(w.player);
	if (!mode || bow) return;
	const auto attack = method<Attack>(mode, Profile::gameModeAttackSlot);
	if (!attack) return;
	const auto swing = [&] { if (api.swing) api.swing(const_cast<void*>(w.player)); };
	const auto attackMob = [&](const Target& mob) { if (attack(mode, mob.actor)) swing(); };
	if (active(CombatModule::AutoClicker) && s.rightClick && (!s.hold || right) && (!s.weapons || weapon(held)) && now >= memory.nextUse) {
		memory.nextUse = now + 50 * std::max(1, s.autoDelay);
		useBlock(mode, w, eye, 5.f, worldRegion, false);
	}
	if (memory.jumpMob) {
		if (!active(CombatModule::Criticals) || now >= memory.jumpUntil) memory.jumpMob = 0;
		else if (!field<std::uint8_t>(w.player, Profile::actorOnGroundOffset) && field<Position>(w.player, Profile::playerMotionOffset).y < -.02f) {
			const auto id = memory.jumpMob; memory.jumpMob = 0;
			for (const auto& mob : scan) if (!mob.crystal && mob.id == id && mob.distance <= 7.f && visible(worldRegion, eye, mob.center)) {
				attackMob(mob); memory.nextAttack = now + 50; break;
			}
			return;
		} else return;
	}
	if (crystal && now >= memory.nextCrystal) {
		memory.nextCrystal = now + 250;
		for (const auto& mob : scan) if (mob.crystal && mob.distance <= s.crystalRange && visible(worldRegion, eye, mob.center)) {
			attackMob(mob); return;
		}
		if (s.autoPlaceCrystal && held == "end_crystal" && useBlock(mode, w, eye, std::min(5.f, float(s.crystalRange)), worldRegion, true)) return;
	}
	if (now < memory.nextAttack) return;
	if (picked) {
		// The cursor was computed in an earlier callback. Only use an actor still in the region's current span.
		const auto target = std::find_if(scan.begin(), scan.end(), [picked](const Target& mob) { return mob.actor == picked; });
		if (target != scan.end() && !target->crystal && target->distance <= 7.f && visible(worldRegion, eye, target->center)) {
			memory.nextAttack = now + 50 * std::max(1, clicking ? s.autoDelay : s.clickDelay);
			attackMob(*target);
			return;
		}
	}
	const Target* chosen = nullptr;
	if (melee) {
		for (const auto& mob : scan) {
			if (mob.crystal || mob.distance > s.meleeRange || (s.hurtTime && mob.id == memory.lastMob && now - memory.lastMelee < 500) ||
			    !visible(worldRegion, eye, mob.center)) continue;
			if (!chosen) chosen = &mob;
			if (!s.multiTarget || mob.id != memory.lastMob) { chosen = &mob; break; }
		}
	}
	if (chosen) {
		if (s.autoWeapon && selectWeapon(w, slots)) return;
		memory.lastMob = chosen->id; memory.lastMelee = now;
		memory.nextAttack = now + 50 * std::max(1, s.meleeDelay);
		attackMob(*chosen);
	} else if (clicking) {
		memory.nextAttack = now + 50 * std::max(1, s.autoDelay);
		swing();
	}
}

std::optional<Position> marker(const BuildContext& w) {
	if (!active(CombatModule::BowAimbot)) return std::nullopt;
	const std::lock_guard<std::mutex> lock(mutex);
	return same(markerWorld, key(w)) && GetTickCount64() - markerTime < 250 ? targetMarker : std::nullopt;
}

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld world,
             bool picking, RegionClip originalClip, bool attackHook) {
	api.base = base; api.local = world;
	const auto check = [&](std::initializer_list<Profile::Signature> signatures) {
		for (const auto& s : signatures) if (!matches(base, s)) { Diagnostics::write("Combat binding mismatch at RVA %08X.", s.rva); return false; }
		return true;
	};
	const auto bind = [base](auto& fn, Profile::Signature s) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(base + s.rva); };
	const auto slot = [&](unsigned v, unsigned i, Profile::Signature s) { return field<const void*>(base + v, i * sizeof(void*)) == base + s.rva; };
	std::uint32_t flags = 0;
	if (attackHook && check({Profile::actorVisualName}) && slot(Profile::localPlayerVtable, Profile::actorNameSlot, Profile::actorVisualName)) {
		bind(api.name, Profile::actorVisualName); flags |= combatBit(CombatModule::Teams);
	}
	// Build Reach and NoFriends already validated these entries before detouring them.
	if (picking && (originalClip || check({Profile::regionClip})) && (attackHook || check({Profile::gameModeAttack})) &&
	    check({Profile::regionActorSpan, Profile::pickActorSpanCall, Profile::webActorTypeCall,
	           Profile::gameModeOwner, Profile::playerGameModeSlotStore, Profile::survivalAttack,
	           Profile::playerSelectedItem, Profile::isItemStackEmpty, Profile::mobVisualAlive}) &&
	    slot(Profile::localPlayerVtable, Profile::actorAliveSlot, Profile::mobVisualAlive) &&
	    slot(Profile::gameModeVtable, Profile::gameModeAttackSlot, Profile::gameModeAttack) &&
	    slot(Profile::survivalModeVtable, Profile::gameModeAttackSlot, Profile::survivalAttack)) {
		bind(api.entities, Profile::regionActorSpan);
		if (originalClip) api.clip = originalClip;
		else bind(api.clip, Profile::regionClip);
		bind(api.selected, Profile::playerSelectedItem); bind(api.empty, Profile::isItemStackEmpty);
		bind(api.alive, Profile::mobVisualAlive);
		if (check({Profile::localPlayerSwing}) && slot(Profile::localPlayerVtable, Profile::localPlayerSwingSlot, Profile::localPlayerSwing))
			bind(api.swing, Profile::localPlayerSwing);
		flags |= combatBit(CombatModule::Killaura) | combatBit(CombatModule::TriggerBot);
		if (check({Profile::makeEntityHit})) {
			bind(api.entityHit, Profile::makeEntityHit); flags |= combatBit(CombatModule::Hitbox) | combatBit(CombatModule::Reach);
		}
		if (attackHook && check({Profile::localJumpFromGround, Profile::actorOnGroundWrite}) &&
		    slot(Profile::localPlayerVtable, Profile::playerGroundJumpSlot, Profile::localJumpFromGround)) {
			bind(api.jump, Profile::localJumpFromGround); flags |= combatBit(CombatModule::Criticals);
		}
		if (check({Profile::selectHotbar, Profile::selectHotbarStore, Profile::getInventoryItem}) &&
		    slot(Profile::inventoryVtable, Profile::getInventoryItemSlot, Profile::getInventoryItem)) {
			bind(api.hotbar, Profile::selectHotbar); bind(api.stackAt, Profile::getInventoryItem);
		}
		if (check({Profile::setPlayerView})) {
			bind(api.rotate, Profile::setPlayerView); flags |= combatBit(CombatModule::Aimbot);
			if (check({Profile::playerItemUseTime}) && slot(Profile::localPlayerVtable, Profile::playerItemUseSlot, Profile::playerItemUseTime)) {
				bind(api.useTime, Profile::playerItemUseTime); flags |= combatBit(CombatModule::BowAimbot);
			}
		}
		if (check({Profile::gameModeBuild, Profile::survivalBuild}) && slot(Profile::gameModeVtable, Profile::gameModeBuildSlot, Profile::gameModeBuild) &&
		    slot(Profile::survivalModeVtable, Profile::gameModeBuildSlot, Profile::survivalBuild)) {
			flags |= combatBit(CombatModule::AutoClicker);
			if (check({Profile::regionGetBlock, Profile::regionLoadedChunk, Profile::blockVisualNameStore})) {
				bind(api.block, Profile::regionGetBlock); bind(api.chunk, Profile::regionLoadedChunk); flags |= combatBit(CombatModule::CrystalAura);
			}
		}
	}
	bound.store(flags, std::memory_order_release);
	Diagnostics::write("Combat: verified binding mask %03X.", flags);
}

}  // namespace Horion::Win32::NativeCombat
