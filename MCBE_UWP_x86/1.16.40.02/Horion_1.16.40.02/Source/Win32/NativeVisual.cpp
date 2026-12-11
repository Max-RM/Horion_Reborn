#include "NativeVisual.h"

#include "Diagnostics.h"
#include "HookLifetime.h"
#include "NativeAbi.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <mutex>
#include <type_traits>

namespace BuildHelper::Win32::NativeVisual {
namespace {

struct ActorSpan { int count = 0; const void* const* data = nullptr; };
struct NativeBounds { VisualBounds box; bool empty = false; };
static_assert(sizeof(ActorSpan) == 8 && sizeof(NativeBounds) == 28);
using GetTime = float(__thiscall*)(const void*, int, float);
using CameraSync = void(__thiscall*)(void*, void*);

struct Api {
	const std::uint8_t* base = nullptr;
	PlayingWorld local = nullptr;
	ActorSpan*(__thiscall* entities)(const void*, ActorSpan*, const NativeBounds*, int, int, const void* const*) = nullptr;
	const void*(__thiscall* chunk)(const void*, const std::array<int, 2>*) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* selected)(const void*) = nullptr;
	bool(__thiscall* empty)(const void*) = nullptr;
	Position*(__thiscall* euler)(const void*, Position*) = nullptr;
	GetTime originalTime = nullptr;
	CameraSync originalSync = nullptr;
} api;

enum : unsigned { Actors = 1, Armor = 2, Terrain = 4, Day = 8, Camera = 16 };
std::atomic<unsigned> bindings{0};
std::atomic<bool> stopped{false}, freelook{false}, shake{false}, needProjection{false};
std::atomic<float> day{-1.f};
std::atomic<const void*> levelForDay{nullptr};

struct Key {
	const void* level = nullptr;
	const void* player = nullptr;
	int dimension = 0;
	bool operator==(const Key& b) const { return level == b.level && player == b.player && dimension == b.dimension; }
};
Key keyOf(const BuildContext& w) { return {w.level, w.player, w.dimension}; }

std::mutex snapshotMutex;
std::mutex terrainMutex;
Key sampleKey, cameraKey, viewKey;
Snapshot saved;
CameraFrame currentFrame;
ViewAngles cameraView{};
ULONGLONG cameraTime = 0, viewTime = 0;
std::vector<BlockMark> blockCache;
BlockPosition scanAt{};
unsigned scanIndex = 0, scanMask = 0;
Key scanKey;

bool hasVtable(const void* p, std::uint32_t rva) { return hasNativeVtable(api.base, p, rva); }

template <typename Method>
Method slot(const void* object, unsigned index) {
	if (!object) return nullptr;
	const auto address = field<std::uintptr_t>(object, 0), base = reinterpret_cast<std::uintptr_t>(api.base);
	if (address < base || address - base < Profile::textRva + Profile::textSize ||
	    address - base + (index + 1) * sizeof(void*) > Profile::imageSize) return nullptr;
	const auto target = field<std::uintptr_t>(reinterpret_cast<const void*>(address), index * sizeof(void*));
	const auto rva = target - base;
	return rva >= Profile::textRva && rva - Profile::textRva < Profile::textSize ? reinterpret_cast<Method>(target) : nullptr;
}

std::string_view text(const GameString* s, unsigned max) {
	if (!s || !s->length || s->length > s->capacity || s->length > max || s->capacity < 15) return {};
	const auto* data = s->capacity >= 16 ? s->heapText : s->inlineText;
	return data ? std::string_view(data, s->length) : std::string_view{};
}

std::string itemName(const void* stack) {
	if (!hasVtable(stack, Profile::itemStackVtable) || api.empty(stack)) return {};
	const auto* holder = field<const void*>(stack, Profile::stackItemOffset);
	const auto* item = holder ? field<const std::uint8_t*>(holder, 0) : nullptr;
	if (!item) return {};
	auto name = text(reinterpret_cast<const GameString*>(item + Profile::itemNameOffset), 70);
	if (name.empty()) name = text(reinterpret_cast<const GameString*>(item + Profile::itemTileNameOffset), 70);
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	if (name.substr(0, 5) == "item." || name.substr(0, 5) == "tile.") name.remove_prefix(5);
	if (name.size() > 5 && name.substr(name.size() - 5) == ".name") name.remove_suffix(5);
	std::string label(name.substr(0, 26));
	std::replace(label.begin(), label.end(), '_', ' ');
	return label;
}

std::string armorText(const void* actor, bool held) {
	using GetArmor = const void*(__thiscall*)(const void*, int);
	const auto get = slot<GetArmor>(actor, Profile::actorArmorSlot);
	if (!get || reinterpret_cast<const void*>(get) != api.base + Profile::actorVisualArmor.rva ||
	    !field<const void*>(actor, Profile::actorArmorContainerOffset)) return {};
	std::string result;
	for (int i = 0; i < (held ? 5 : 4); ++i) {
		const auto label = itemName(i == 4 ? api.selected(actor) : get(actor, i));
		if (!label.empty() && result.size() + label.size() + 3 <= 88) {
			if (!result.empty()) result += " | ";
			result += label;
		}
	}
	return result;
}

bool validPoint(Position p) {
	return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
	       std::abs(double(p.x)) <= Profile::worldCoordinateLimit + 4. && std::abs(double(p.z)) <= Profile::worldCoordinateLimit + 4. &&
	       p.y >= -256 && p.y <= 4096;
}

std::vector<ActorMark> nearbyActors(const BuildContext& world, const void* region, bool names, bool armor, const PlayerSettings& player) {
	std::vector<ActorMark> result;
	const auto p = world.feet;
	if (!region || !validPoint(p)) return result;
	const NativeBounds range{{{p.x - 40, p.y - 20, p.z - 40}, {p.x + 40, p.y + 20, p.z + 40}}};
	const void* exclude = world.player;
	ActorSpan found;
	if (api.entities(region, &found, &range, 0, 1, &exclude) != &found || !found.data || found.count <= 0) return result;
	result.reserve(48);
	using Test = bool(__thiscall*)(const void*);
	using Name = const GameString*(__thiscall*)(const void*);
	for (int i = 0; i < std::min(found.count, 256); ++i) {
		const auto* actor = found.data[i];
		if (!actor || actor == world.player || field<const void*>(actor, Profile::actorLevelOffset) != world.level) continue;
		const auto alive = slot<Test>(actor, Profile::actorAliveSlot);
		const auto invisible = slot<Test>(actor, Profile::actorInvisibleSlot);
		if (!alive || !alive(actor) || (invisible && invisible(actor))) continue;
		const auto pos = field<Position>(actor, Profile::playerPositionOffset);
		const auto bounds = field<VisualBounds>(actor, Profile::actorBoundsOffset);
		if (!validPoint(pos) || !validPoint(bounds.lo) || !validPoint(bounds.hi) ||
		    bounds.hi.x <= bounds.lo.x || bounds.hi.y <= bounds.lo.y || bounds.hi.z <= bounds.lo.z) continue;
		ActorMark mark{pos, bounds, hasVtable(actor, Profile::remotePlayerVtable), {}, {}};
		if (names || (player[PlayerModule::EntityFilter] && player.requireName)) {
			const auto getName = slot<Name>(actor, Profile::actorNameSlot);
			if (getName && reinterpret_cast<const void*>(getName) == api.base + Profile::actorVisualName.rva) {
				const auto label = text(getName(actor), 128);
				mark.name = label.substr(0, label.find_first_of("\r\n"));
			}
			if (armor && !mark.name.empty()) mark.armor = armorText(actor, false);
		}
		if (!allowEntityMarker(player, mark.player, !mark.name.empty())) continue;
		result.push_back(std::move(mark));
	}
	const auto dist = [p](const ActorMark& a) { return std::hypot(a.position.x - p.x, a.position.y - p.y, a.position.z - p.z); };
	std::sort(result.begin(), result.end(), [&](const ActorMark& a, const ActorMark& b) { return dist(a) < dist(b); });
	if (result.size() > 48) result.resize(48);
	return result;
}

const void* regionOf(const BuildContext& world) {
	const auto* region = field<const void*>(world.player, Profile::playerRegionOffset);
	return hasVtable(region, Profile::blockSourceVtable) ? region : nullptr;
}

void scanBlocks(const BuildContext& world, const void* region, unsigned mask) {
	const auto center = floorWorldCell(world.feet);
	const auto key = keyOf(world);
	if (!region || !mask || !center) { blockCache.clear(); scanMask = 0; return; }
	if (!(scanKey == key) || mask != scanMask || std::abs((*center)[0] - scanAt[0]) > 6 ||
	    std::abs((*center)[2] - scanAt[2]) > 6 || std::abs((*center)[1] - scanAt[1]) > 4) {
		scanKey = key; scanMask = mask; scanAt = *center; scanIndex = 0; blockCache.clear();
	}
	constexpr unsigned side = 33, depth = 19, cells = side * side * depth;
	const auto offset = [](unsigned n) { return n & 1 ? -int(n + 1) / 2 : int(n / 2); };
	for (unsigned n = 0; n < 400; ++n) {
		const unsigned i = scanIndex++ % cells;
		const BlockPosition cell{scanAt[0] + offset(i % side), scanAt[1] + offset(i / (side * side)), scanAt[2] + offset(i / side % side)};
		if (!validWorldCell(cell) || cell[1] >= field<std::int16_t>(region, Profile::blockSourceHeightOffset)) continue;
		const auto existing = std::find_if(blockCache.begin(), blockCache.end(), [&](const BlockMark& b) { return b.position == cell; });
		const std::array<int, 2> chunk{cell[0] >> 4, cell[2] >> 4};
		const auto* block = api.chunk(region, &chunk) ? api.block(region, &cell) : nullptr;
		const auto* ref = hasVtable(block, Profile::blockVtable) ? field<const void*>(block, Profile::blockLegacyOffset) : nullptr;
		const auto* legacy = ref ? field<const std::uint8_t*>(ref, 0) : nullptr;
		const auto kind = legacy ? classifyVisualBlock(text(reinterpret_cast<const GameString*>(legacy + Profile::blockVisualNameOffset), 70))
		                         : BlockMarkKind::None;
		if (!(kind == BlockMarkKind::Container ? mask & 1 : kind == BlockMarkKind::Ore && (mask & 2))) {
			if (existing != blockCache.end()) blockCache.erase(existing);
		} else if (existing != blockCache.end()) {
			existing->kind = kind;
		} else if (blockCache.size() < 96) {
			blockCache.push_back({cell, kind});
		}
	}
}

float __fastcall onTime(const void* dimension, void*, int tick, float fraction) {
	const auto value = day.load(std::memory_order_relaxed);
	const auto* level = levelForDay.load(std::memory_order_acquire);
	if (!stopped.load(std::memory_order_relaxed) && value >= 0 && level && hasVtable(dimension, Profile::overworldDimensionVtable) &&
	    field<const void*>(dimension, Profile::dimensionLevelOffset) == level) return value;
	return api.originalTime(dimension, tick, fraction);
}

void setLevelRoll(void* camera, float pitch, float yaw) {
	// Inverse of the native Euler convention with roll = 0.
	const float sx = std::sin(-pitch / 2), cx = std::cos(pitch / 2);
	const float sy = std::sin(-yaw / 2), cy = std::cos(yaw / 2);
	const float quaternion[]{sx * cy, cx * sy, -sx * sy, cx * cy};
	std::memcpy(static_cast<std::uint8_t*>(camera) + Profile::cameraQuaternionOffset, quaternion, sizeof(quaternion));
}

void __fastcall onCameraSync(void* player, void*, void* camera) {
	thread_local Key detachedHeading;
	const bool look = freelook.load(std::memory_order_relaxed), steady = shake.load(std::memory_order_relaxed);
	if (!stopped.load(std::memory_order_relaxed) && (look || steady || detachedHeading.player) && camera &&
	    field<std::uint8_t>(camera, Profile::cameraSyncEnabledOffset)) {
		const auto world = api.local(player);
		if (world.player) {
			const auto key = keyOf(world);
			const bool front = field<std::uint8_t>(camera, Profile::cameraFrontOffset) != 0;
			const auto pitchBias = field<float>(camera, Profile::cameraPitchBiasOffset);
			const auto yawBias = field<float>(camera, Profile::cameraYawBiasOffset);
			constexpr float degrees = 57.2957795f;
			if (!look && detachedHeading.player) {
				const auto heading = field<ViewAngles>(world.player, Profile::playerPitchYawOffset);
				if (detachedHeading == key && std::isfinite(heading.pitch) && std::isfinite(heading.yaw) &&
				    std::isfinite(pitchBias) && std::isfinite(yawBias)) {
					const float pitch = ((front ? -heading.pitch : heading.pitch) - pitchBias) / degrees;
					const float yaw = std::remainder(heading.yaw - yawBias, 360.f) / degrees;
					setLevelRoll(camera, std::clamp(pitch, -1.5707963f, 1.5707963f), yaw);
				}
				detachedHeading = {};
			}
			Position angles{};
			api.euler(camera, &angles);
			if (std::isfinite(angles.x) && std::isfinite(angles.y) && std::isfinite(angles.z)) {
				if (steady) setLevelRoll(camera, angles.x, angles.y);
				if (look) {
					const float pitch = angles.x * degrees + pitchBias;
					const float yaw = angles.y * degrees + yawBias;
					const std::lock_guard<std::mutex> lock(snapshotMutex);
					cameraView = {front ? -pitch : pitch, front ? yaw + 180.f : yaw};
					viewKey = detachedHeading = key; viewTime = GetTickCount64();
					return; // The game may rotate the camera, not the player's heading.
				}
			}
		}
	}
	api.originalSync(player, camera);
}

}  // namespace

Features available() {
	const auto flags = bindings.load(std::memory_order_acquire);
	return {bool(flags & Actors), bool(flags & Armor), bool(flags & Terrain), bool(flags & Day), bool(flags & Camera)};
}

void configure(const VisualSettings& s) {
	needProjection.store(s.entityOutline || s.pathLine || s.namePlates || s.chestOutline || s.oreHighlight || s.waypoints, std::memory_order_relaxed);
	day.store(s.timeChanger ? std::clamp(s.dayFraction, .1f, 1.f) : -1.f, std::memory_order_relaxed);
	freelook.store(s.freelook, std::memory_order_relaxed);
	shake.store(s.shakeControl, std::memory_order_relaxed);
}

void trackLevel(const void* level) { levelForDay.store(level, std::memory_order_release); }

void observeFov(const void* client, const BuildContext& world, float fov) {
	if (!needProjection.load(std::memory_order_relaxed) || !world.level || !world.player || !(fov > 1.f && fov < 179.f)) return;
	if (!hasVtable(client, Profile::clientInstanceVtable)) return;
	const auto renderer = slot<const std::uint8_t*(__thiscall*)(const void*)>(client, Profile::clientLevelRendererSlot);
	const auto* outer = renderer ? renderer(client) : nullptr;
	const auto* playerRenderer = outer ? outer + Profile::levelRendererPlayerOffset : nullptr;
	CameraFrame frame{field<Position>(world.player, Profile::playerPositionOffset),
	                  field<ViewAngles>(world.player, Profile::playerPitchYawOffset), fov};
	if (hasVtable(playerRenderer, Profile::levelRendererPlayerVtable)) {
		const auto origin = field<Position>(playerRenderer, Profile::rendererCameraOriginOffset);
		if (validPoint(origin) && std::hypot(origin.x - frame.origin.x, origin.y - frame.origin.y, origin.z - frame.origin.z) < 24.f)
			frame.origin = origin;
	}
	if (!validPoint(frame.origin)) return;
	const auto now = GetTickCount64();
	const std::lock_guard<std::mutex> lock(snapshotMutex);
	const auto key = keyOf(world);
	if (freelook.load(std::memory_order_relaxed) && key == viewKey && now - viewTime < 250) frame.view = cameraView;
	currentFrame = frame; cameraKey = key; cameraTime = now;
}

void tick(const BuildContext& world, const VisualSettings& s, const HudSettings& hud, const PlayerSettings& player) {
	if (stopped.load(std::memory_order_relaxed)) return;
	const auto features = available();
	const bool wantActors = features.actors && (s.entityOutline || s.pathLine || s.namePlates || s.minimap);
	const bool wantArmor = features.armor && hud.enabled && hud.armor;
	const unsigned terrain = features.terrain ? (s.chestOutline ? 1u : 0u) | (s.oreHighlight ? 2u : 0u) : 0;
	Snapshot next;
	if (world.player && world.level && world.localServer && (wantActors || terrain || wantArmor)) {
		const auto* region = regionOf(world);
		if (wantActors) next.actors = nearbyActors(world, region, s.namePlates, s.displayArmor && features.armor, player);
		if (wantArmor) next.armor = armorText(world.player, true);
		const std::lock_guard<std::mutex> lock(terrainMutex);
		scanBlocks(world, region, terrain);
		if (terrain) next.blocks = blockCache;
	} else {
		const std::lock_guard<std::mutex> lock(terrainMutex);
		if (scanMask) { blockCache.clear(); scanMask = 0; }
	}
	const std::lock_guard<std::mutex> lock(snapshotMutex);
	sampleKey = keyOf(world); saved = std::move(next);
}

Snapshot snapshot(const BuildContext& world) {
	const auto key = keyOf(world);
	const std::lock_guard<std::mutex> lock(snapshotMutex);
	Snapshot view = sampleKey == key ? saved : Snapshot{};
	if (cameraKey == key && GetTickCount64() - cameraTime < 350) view.camera = currentFrame;
	return view;
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld context) {
	api.base = base;
	api.local = context;
	const auto check = [&](std::initializer_list<Profile::Signature> sigs) {
		for (const auto& s : sigs) if (!matches(base, s)) {
			Diagnostics::write("Visual signature mismatch at RVA %08X.", s.rva); return false;
		}
		return true;
	};
	const auto target = [base](Profile::Signature s) { return const_cast<std::uint8_t*>(base + s.rva); };
	const auto bind = [&](auto& fn, Profile::Signature s) {
		fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(target(s));
	};
	const auto matchesSlot = [&](unsigned table, unsigned index, Profile::Signature s) {
		return field<const void*>(base + table, index * sizeof(void*)) == base + s.rva;
	};
	const auto hook = [&](Profile::Signature s, auto detour, auto& fn) {
		void* original = nullptr;
		if (HookLifetime::create(target(s), reinterpret_cast<void*>(detour), &original) != MH_OK) return false;
		fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(original);
		return MH_EnableHook(target(s)) == MH_OK;
	};
	unsigned flags = 0;
	if (check({Profile::regionActorSpan, Profile::pickActorSpanCall, Profile::actorVisualBounds, Profile::actorVisualName,
	           Profile::mobVisualAlive, Profile::actorVisualInvisible}) &&
	    matchesSlot(Profile::actorVtable, Profile::actorNameSlot, Profile::actorVisualName) &&
	    matchesSlot(Profile::localPlayerVtable, Profile::actorAliveSlot, Profile::mobVisualAlive)) {
		bind(api.entities, Profile::regionActorSpan); flags |= Actors;
	}
	if (check({Profile::actorVisualArmor, Profile::playerSelectedItem, Profile::isItemStackEmpty}) &&
	    matchesSlot(Profile::localPlayerVtable, Profile::actorArmorSlot, Profile::actorVisualArmor)) {
		bind(api.selected, Profile::playerSelectedItem); bind(api.empty, Profile::isItemStackEmpty); flags |= Armor;
	}
	if (check({Profile::regionLoadedChunk, Profile::regionGetBlock, Profile::blockVisualNameStore})) {
		bind(api.chunk, Profile::regionLoadedChunk); bind(api.block, Profile::regionGetBlock); flags |= Terrain;
	}
	if (check({Profile::dimensionClockLevelLoad, Profile::overworldTime}) &&
	    matchesSlot(Profile::overworldDimensionVtable, Profile::overworldTimeSlot, Profile::overworldTime) &&
	    hook(Profile::overworldTime, &onTime, api.originalTime)) flags |= Day;
	if (check({Profile::localCameraSync, Profile::localCameraSyncCall, Profile::cameraEuler, Profile::cameraActorAngles})) {
		bind(api.euler, Profile::cameraEuler);
		if (hook(Profile::localCameraSync, &onCameraSync, api.originalSync)) flags |= Camera;
	}
	bindings.store(flags, std::memory_order_release);
	Diagnostics::write("Visual bindings: actors=%d armor=%d terrain=%d client time=%d camera=%d.", int(bool(flags & Actors)),
	                   int(bool(flags & Armor)), int(bool(flags & Terrain)), int(bool(flags & Day)), int(bool(flags & Camera)));
}

}  // namespace BuildHelper::Win32::NativeVisual
