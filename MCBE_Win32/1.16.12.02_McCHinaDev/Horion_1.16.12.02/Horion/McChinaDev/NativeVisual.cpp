#include "NativeVisual.h"

#include "NativeConstruction.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace Horion::McChinaDev::NativeVisual {
namespace {

using namespace Win32;

struct Api {
	const std::uint8_t* base = nullptr;
	Native::QueryActors actors = nullptr;
	const void*(__thiscall* chunk)(const void*, const std::array<int, 2>*) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* armor)(const void*, int) = nullptr;
	const void*(__thiscall* selected)(const void*) = nullptr;
	bool(__thiscall* empty)(const void*) = nullptr;
} api;

Features bound;
struct Cache {
	BuildContext world{};
	Scene scene;
	std::uint64_t nextSample = 0;
	unsigned terrainMask = 0, scanIndex = 0;
	BlockPosition scanAt{};
} cache;

bool hasTable(const void* object, std::uint32_t table) { return hasNativeVtable(api.base, object, table); }

bool validPoint(Position point) {
	constexpr double worldLimit = 30000004.;
	return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) && point.y >= -256.f && point.y <= 4096.f &&
	       std::abs(double(point.x)) <= worldLimit && std::abs(double(point.z)) <= worldLimit;
}

std::string itemLabel(const void* stack) {
	if (!hasTable(stack, Profile::itemStackVtable) || api.empty(stack)) return {};
	const auto* holder = field<const void*>(stack, Profile::stackItemOffset);
	const auto* item = holder ? field<const std::uint8_t*>(holder, 0) : nullptr;
	if (!item) return {};
	auto name = Native::stringView(reinterpret_cast<const GameString*>(item + Profile::itemFullNameOffset), 70);
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	if (name.substr(0, 5) == "item." || name.substr(0, 5) == "tile.") name.remove_prefix(5);
	if (name.size() > 5 && name.substr(name.size() - 5) == ".name") name.remove_suffix(5);
	std::string label(name.substr(0, 26));
	std::replace(label.begin(), label.end(), '_', ' ');
	return label;
}

std::string equipment(const void* actor, bool held) {
	std::string result;
	const auto add = [&](const void* stack) {
		const auto name = itemLabel(stack);
		if (name.empty() || result.size() + name.size() + 3 > 88) return;
		if (!result.empty()) result += " | ";
		result += name;
	};
	if (field<const void*>(actor, Profile::actorArmorOffset))
		for (int slot = 0; slot < 4; ++slot) add(api.armor(actor, slot));
	if (held && hasTable(field<const void*>(actor, Profile::playerInventoryOffset), Profile::inventoryProxyVtable)) add(api.selected(actor));
	return result;
}

std::vector<ActorMark> nearbyActors(const BuildContext& world, const void* region, const Construction& tools) {
	const auto p = world.feet;
	const Native::ActorQueryBox range{{p.x - 40, p.y - 20, p.z - 40}, {p.x + 40, p.y + 20, p.z + 40}};
	Native::ActorSpan found;
	if (api.actors(region, &found, world.player, &range, true) != &found || !found.data || found.count <= 0) return {};
	const auto& player = tools.playerTools;
	const bool names = tools.visual.namePlates || (player[PlayerModule::AntiBot] && player.requireName);
	using Test = bool(__thiscall*)(const void*);
	using Name = const GameString*(__thiscall*)(const void*);
	std::vector<ActorMark> marks;
	marks.reserve(48);
	for (int i = 0; i < std::min(found.count, 256); ++i) {
		const auto* actor = found.data[i];
		if (!actor || actor == world.player || field<const void*>(actor, Profile::actorLevelOffset) != world.level) continue;
		const auto alive = Native::actorMethod<Test>(api.base, actor, Profile::actorAliveSlot);
		const auto invisible = Native::actorMethod<Test>(api.base, actor, Profile::actorInvisibleSlot);
		if (!alive || !invisible || !alive(actor) || invisible(actor)) continue;
		const auto position = field<Position>(actor, Profile::actorPositionOffset);
		const auto bounds = field<VisualBounds>(actor, Profile::actorBoundsOffset);
		if (!validPoint(position) || !validPoint(bounds.lo) || !validPoint(bounds.hi) ||
		    bounds.hi.x <= bounds.lo.x || bounds.hi.y <= bounds.lo.y || bounds.hi.z <= bounds.lo.z) continue;
		ActorMark mark{position, bounds, hasTable(actor, Profile::remotePlayerVtable), {}, {}};
		if (names) {
			if (const auto name = Native::actorMethod<Name>(api.base, actor, Profile::actorNameSlot)) {
				const auto text = Native::stringView(name(actor), 128);
				mark.name = text.substr(0, text.find_first_of("\r\n"));
			}
		}
		if (!allowEntityMarker(player, mark.player, !mark.name.empty())) continue;
		if (bound.armor && tools.visual.displayArmor && !mark.name.empty()) mark.armor = equipment(actor, false);
		marks.push_back(std::move(mark));
	}
	const auto distance = [p](const ActorMark& mark) {
		const auto& pos = mark.position;
		return std::hypot(pos.x - p.x, pos.y - p.y, pos.z - p.z);
	};
	std::sort(marks.begin(), marks.end(), [&](const ActorMark& a, const ActorMark& b) { return distance(a) < distance(b); });
	if (marks.size() > 48) marks.resize(48);
	return marks;
}

BlockMarkKind blockKind(const void* region, const BlockPosition& cell) {
	if (!validWorldCell(cell) || cell[1] >= field<std::int16_t>(region, Profile::regionHeightOffset)) return BlockMarkKind::None;
	const std::array<int, 2> chunk{cell[0] >> 4, cell[2] >> 4};
	const auto* block = api.chunk(region, &chunk) ? api.block(region, &cell) : nullptr;
	const auto* holder = hasTable(block, Profile::blockVtable) ? field<const void*>(block, Profile::blockLegacyOffset) : nullptr;
	const auto* legacy = holder ? field<const std::uint8_t*>(holder, 0) : nullptr;
	return legacy ? classifyVisualBlock(Native::stringView(reinterpret_cast<const GameString*>(legacy + Profile::blockLegacyNameOffset), 80))
	              : BlockMarkKind::None;
}

void scanBlocks(const void* region, const BlockPosition& center, unsigned mask) {
	auto& marks = cache.scene.blocks;
	if (mask != cache.terrainMask || std::abs(center[0] - cache.scanAt[0]) > 6 ||
	    std::abs(center[1] - cache.scanAt[1]) > 4 || std::abs(center[2] - cache.scanAt[2]) > 6) {
		cache.terrainMask = mask;
		cache.scanAt = center;
		cache.scanIndex = 0;
		marks.clear();
	}
	if (!mask) return;
	constexpr unsigned side = 33, layers = 19, cells = side * side * layers;
	const auto offset = [](unsigned n) { return n & 1 ? -int(n + 1) / 2 : int(n / 2); };
	for (unsigned n = 0; n < 400; ++n) {
		const auto i = cache.scanIndex++ % cells;
		const BlockPosition cell{cache.scanAt[0] + offset(i % side), cache.scanAt[1] + offset(i / (side * side)),
		                         cache.scanAt[2] + offset(i / side % side)};
		const auto kind = blockKind(region, cell);
		const bool visible = kind == BlockMarkKind::Container ? (mask & 1) != 0 : kind == BlockMarkKind::Ore && (mask & 2);
		const auto existing = std::find_if(marks.begin(), marks.end(), [&](const BlockMark& mark) { return mark.position == cell; });
		if (existing != marks.end()) {
			if (visible) existing->kind = kind;
			else marks.erase(existing);
		} else if (visible && marks.size() < 96) {
			marks.push_back({cell, kind});
		}
	}
}

}  // namespace

Features install(const std::uint8_t* base) {
	using namespace Profile;
	api.base = base;
	const auto checked = [base](std::initializer_list<Signature> signatures) {
		return std::all_of(signatures.begin(), signatures.end(), [base](const auto& signature) { return Native::matches(base, signature); });
	};
	const auto slot = [base](std::uint32_t table, unsigned index, const Signature& method) { return Native::matchesVirtual(base, table, index, method); };
	const auto bind = [base](auto& method, const Signature& signature) { method = reinterpret_cast<std::remove_reference_t<decltype(method)>>(base + signature.rva); };
	bound.projection = slot(clientInstanceVtable, clientRendererSlot, getClientRenderer) &&
	    checked({getPlayerRenderer, rendererClientStore, dimensionLevelLoad, visualSetupCall, visualPerspectiveCall, visualCameraStore});
	bound.actors = checked({visualActorSpan, visualActorSpanCall, getActorRegion}) &&
	    slot(actorVtable, actorBoundsSlot, visualActorBounds) && slot(actorVtable, actorNameSlot, visualActorName) &&
	    slot(actorVtable, actorInvisibleSlot, visualActorInvisible) && slot(localPlayerVtable, actorAliveSlot, mobAlive);
	if (bound.actors) bind(api.actors, visualActorSpan);
	bound.armor = checked({isItemStackEmpty, playerSelectedItem, inventorySelectedItem, visualItemName}) &&
	    slot(actorVtable, armorGetSlot, getArmor) && slot(localPlayerVtable, armorGetSlot, getArmor);
	if (bound.armor) {
		bind(api.armor, getArmor);
		bind(api.selected, playerSelectedItem);
		bind(api.empty, isItemStackEmpty);
	}
	bound.terrain = slot(regionVtable, getBlockSlot, getRegionBlock) && checked({regionLoadedChunk, regionChunkCall, blockLegacyNameStore});
	if (bound.terrain) {
		bind(api.chunk, regionLoadedChunk);
		bind(api.block, getRegionBlock);
	}
	bound.waypointStorage = checked({serverLevelOwner, getMinecraftLevel, visualDbPath}) &&
	    slot(serverLevelVtable, serverLevelStorageSlot, visualServerStorage) && slot(dbStorageVtable, dbStorageSnapshotSlot, visualDbSnapshot);
	return bound;
}

const Scene& sample(const BuildContext& world, const Construction& tools, std::uint64_t now) {
	if (!NativeConstruction::sameWorld(world, cache.world)) {
		cache = {};
		cache.world = world;
	}
	if (!world.level || !world.localServer || !world.player || now < cache.nextSample) return cache.scene;
	cache.nextSample = now + 50;
	const auto& s = tools.visual;
	const auto* region = Native::actorRegion(api.base, world.player);
	const bool actors = bound.actors && region && validPoint(world.feet) && (s.entityOutline || s.pathLine || s.namePlates || s.minimap);
	cache.scene.actors = actors ? nearbyActors(world, region, tools) : std::vector<ActorMark>{};
	cache.scene.armor = bound.armor && tools.hud.enabled && tools.hud.armor ? equipment(world.player, true) : std::string{};
	const auto center = floorWorldCell(world.feet);
	if (bound.terrain && region && center) scanBlocks(region, *center, (s.chestOutline ? 1u : 0u) | (s.oreHighlight ? 2u : 0u));
	else {
		cache.terrainMask = 0;
		cache.scene.blocks.clear();
	}
	return cache.scene;
}

CameraFrame cameraFrame(const void* client, const BuildContext& world) {
	using namespace Profile;
	if (!bound.projection || !world.level || !world.localServer || !hasTable(client, clientInstanceVtable)) return {};
	const auto* outer = field<const std::uint8_t*>(client, clientRendererOffset);
	const auto* renderer = hasTable(outer, levelRendererVtable) ? outer + playerRendererOffset : nullptr;
	if (!hasTable(renderer, playerRendererVtable) || field<const void*>(renderer, rendererClientOffset) != client) return {};
	const auto* dimension = Native::regionDimension(api.base, Native::actorRegion(api.base, world.player));
	if (!dimension || field<const void*>(dimension, dimensionLevelOffset) != world.level ||
	    field<const void*>(renderer, rendererDimensionOffset) != dimension) return {};
	const auto origin = field<Position>(renderer, selectionCameraOffset);
	if (!validPoint(origin) || std::hypot(origin.x - world.feet.x, origin.y - world.feet.y, origin.z - world.feet.z) > 32.f) return {};
	return matrixCamera(origin, field<CameraMatrix>(renderer, rendererViewMatrixOffset), field<CameraMatrix>(renderer, rendererProjectionMatrixOffset));
}

std::string_view worldSaveKey(const BuildContext& world) {
	if (!bound.waypointStorage || !world.level) return {};
	const auto* host = Native::hostedLevel(api.base, world.localServer);
	const auto* storage = host ? field<const std::uint8_t*>(host, Profile::serverLevelStorageOffset) : nullptr;
	return hasTable(storage, Profile::dbStorageVtable) ?
	    Native::stringView(reinterpret_cast<const GameString*>(storage + Profile::dbStoragePathOffset), 1024) : std::string_view{};
}

}  // namespace Horion::McChinaDev::NativeVisual
