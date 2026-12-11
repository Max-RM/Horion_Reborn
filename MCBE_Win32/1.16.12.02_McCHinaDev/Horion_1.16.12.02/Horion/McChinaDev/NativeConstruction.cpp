#include "NativeConstruction.h"
#include "NativeModManager.h"

#include "../Common/DesktopClipboard.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <atomic>
#include <cmath>
#include <initializer_list>

namespace Horion::McChinaDev::NativeConstruction {
namespace {

using namespace Win32;

struct NativeBox {
	Position lower, upper;
	bool empty = false;
};
static_assert(offsetof(NativeBox, upper) == 12 && offsetof(NativeBox, empty) == 24);

struct ConstructionApi {
	const std::uint8_t* base = nullptr;
	Native::GameStrings strings;
	Tick tick = nullptr;
	Selection selection = nullptr;
	void(__thiscall* originalTick)(void*) = nullptr;
	const void*(__thiscall* block)(const void*, const BlockPosition*) = nullptr;
	std::uint8_t(__thiscall* command)(void*, const GameString*) = nullptr;
	const void*(__thiscall* selectedItem)(const void*) = nullptr;
	bool(__thiscall* stackEmpty)(const void*) = nullptr;
	bool axe = false, heldBlock = false;
	void(__thiscall* setPosition)(void*, const Position*) = nullptr;
	void(__thiscall* setRotation)(void*, const ViewAngles*) = nullptr;
	int(__thiscall* originalSelection)(void*, const void*, const void*, const BlockPosition*, bool) = nullptr;
	void(__cdecl* tessellate)(void*, const NativeBox*) = nullptr;
	void(__cdecl* flush)(void*, void*, const void*) = nullptr;
	void(__thiscall* translate)(void*, const Position*) = nullptr;
	void(__thiscall* setColor)(void*, const std::array<float, 4>*) = nullptr;
} api;

std::atomic<bool> ready{false}, stopped{false}, sawLocalTick{false}, sawTickError{false}, sawSelectionError{false};

HitBlockKind blockKind(const void* region, const BlockPosition& position) {
	if (!api.block || !region) return HitBlockKind::Other;
	const auto* block = api.block(region, &position);
	if (!hasNativeVtable(api.base, block, Profile::blockVtable)) return HitBlockKind::Other;
	const auto* holder = field<const void*>(block, Profile::blockLegacyOffset);
	const auto* legacy = holder ? field<const void*>(holder, 0) : nullptr;
	if (hasNativeVtable(api.base, legacy, Profile::commandBlockVtable)) return HitBlockKind::Command;
	if (hasNativeVtable(api.base, legacy, Profile::structureBlockVtable)) return HitBlockKind::Structure;
	return HitBlockKind::Other;
}

void sampleHeldItem(const void* player, BuildAim& aim) {
	if (!api.selectedItem || !hasNativeVtable(api.base, field<const void*>(player, Profile::playerInventoryOffset), Profile::inventoryProxyVtable)) return;
	const auto* stack = api.selectedItem(player);
	if (!hasNativeVtable(api.base, stack, Profile::itemStackVtable) || api.stackEmpty(stack)) return;
	const auto* holder = field<const void*>(stack, Profile::stackItemOffset);
	const auto* item = holder ? field<const void*>(holder, 0) : nullptr;
	if (!item) return;
	aim.woodenAxe = api.axe && field<std::uint16_t>(item, Profile::itemIdOffset) == Profile::woodenAxeId;
	if (!api.heldBlock) return;
	const auto* blockHolder = field<const void*>(item, Profile::itemBlockHolderOffset);
	const auto* legacy = blockHolder ? field<const std::uint8_t*>(blockHolder, 0) : nullptr;
	if (!legacy) return;
	const auto name = Native::stringView(reinterpret_cast<const GameString*>(legacy + Profile::blockLegacyNameOffset));
	const auto nameSpace = Native::stringView(reinterpret_cast<const GameString*>(legacy + Profile::blockLegacyNamespaceOffset));
	if (name.empty() || nameSpace.empty() || name.size() + nameSpace.size() > 128) return;
	aim.heldBlock.assign(nameSpace);
	aim.heldBlock += ':';
	aim.heldBlock += name;
}

void __fastcall onLocalTick(void* player, void*) {
	api.originalTick(player);
	if (!ready.load(std::memory_order_acquire) || stopped.load(std::memory_order_acquire)) return;
	auto* client = Native::localPlayerClient(api.base, player);
	if (!client) return;
	try {
		const auto world = currentWorld(client);
		if (world.level && !sawLocalTick.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Construction: verified local player tick in dimension %d.", world.dimension);
		api.tick(client, world);
	} catch (...) {
		if (!sawTickError.exchange(true, std::memory_order_relaxed)) Diagnostics::write("Construction: local player tick failed.");
	}
}

void drawSelection(void* renderer, const void* context, const void* region, const BlockPosition* hit) {
	if (!context || !hit || !hasNativeVtable(api.base, renderer, Profile::playerRendererVtable)) return;
	auto* client = field<void*>(renderer, Profile::rendererClientOffset);
	const auto world = currentWorld(client);
	const auto* dimension = Native::regionDimension(api.base, region);
	if (!world.level || !dimension || Native::regionDimension(api.base, Native::actorRegion(api.base, world.player)) != dimension) return;
	const auto aim = sampleAim(world, false);
	if (!aim.hit || aim.hit->block != *hit) return;

	auto* screen = field<void*>(context, Profile::selectionScreenOffset);
	if (!screen) return;
	auto* tessellator = field<void*>(screen, Profile::selectionTessellatorOffset);
	auto* color = field<void*>(screen, Profile::selectionColorOffset);
	const auto* material = static_cast<const std::uint8_t*>(renderer) + Profile::selectionMaterialOffset;
	if (!tessellator || !color || !field<const void*>(material, 0) || field<std::uint8_t>(tessellator, Profile::tessellatorBlockedOffset) ||
	    field<std::uint8_t>(tessellator, Profile::tessellatorBuildingOffset)) return;
	const auto camera = field<Position>(renderer, Profile::selectionCameraOffset);
	if (!std::isfinite(camera.x) || !std::isfinite(camera.y) || !std::isfinite(camera.z)) return;
	const auto boxes = api.selection(client, world, aim);
	if (boxes.empty()) return;

	const Position shift{-camera.x, -camera.y, -camera.z};
	const auto translation = field<Position>(tessellator, Profile::tessellatorTranslationOffset);
	struct RestoreDrawState {
		void* tessellator;
		void* color;
		Position translation;
		std::array<float, 4> rgba;
		~RestoreDrawState() {
			api.translate(tessellator, &translation);
			api.setColor(color, &rgba);
		}
	} restore{tessellator, color, translation, field<std::array<float, 4>>(color, 0)};
	for (const auto& box : boxes) {
		const NativeBox bounds{{float(box.minimum[0]), float(box.minimum[1]), float(box.minimum[2])},
		                       {float(box.maximum[0]) + 1.f, float(box.maximum[1]) + 1.f, float(box.maximum[2]) + 1.f}};
		const std::array<float, 4> rgba{box.red, box.green, box.blue, box.alpha};
		api.translate(tessellator, &shift);
		api.tessellate(tessellator, &bounds);
		api.translate(tessellator, &translation);
		api.setColor(color, &rgba);
		api.flush(screen, tessellator, material);
	}
}

int __fastcall onSelection(void* renderer, void*, const void* context, const void* region, const BlockPosition* hit, bool ui) {
	const auto result = api.originalSelection(renderer, context, region, hit, ui);
	if (ready.load(std::memory_order_acquire) && !stopped.load(std::memory_order_acquire)) {
		try { drawSelection(renderer, context, region, hit); }
		catch (...) {
			if (!sawSelectionError.exchange(true, std::memory_order_relaxed)) Diagnostics::write("Construction: native selection rendering failed.");
		}
	}
	return result;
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
	if (status != MH_OK) Diagnostics::write("Construction: hook at RVA 0x%08X unavailable: %s.", signature.rva, MH_StatusToString(status));
	return status == MH_OK;
}

}  // namespace

bool sameWorld(const BuildContext& left, const BuildContext& right) {
	return left.level == right.level && left.player == right.player && left.localServer == right.localServer && left.dimension == right.dimension;
}

BuildContext currentWorld(const void* client) {
	if (!api.base || stopped.load(std::memory_order_acquire)) return {};
	return Native::buildWorld(api.base, client);
}

BuildAim sampleAim(const BuildContext& world, bool inspect) {
	BuildAim aim;
	if (!world.level || !world.player) return aim;
	const auto view = field<ViewAngles>(world.player, Profile::actorPitchOffset);
	if (axisFromView(view, true)) aim.view = view;
	const auto* hit = static_cast<const std::uint8_t*>(world.level) + Profile::levelSolidHitOffset;
	if (field<int>(hit, Profile::hitTypeOffset) != 0) return aim;
	const auto face = field<std::uint8_t>(hit, Profile::hitFaceOffset);
	const auto block = field<BlockPosition>(hit, Profile::hitBlockOffset);
	if (face > 5 || block[0] < -29999999 || block[0] > 29999999 || block[1] < 0 || block[1] > 255 ||
	    block[2] < -29999999 || block[2] > 29999999) return aim;
	const auto kind = inspect ? blockKind(Native::actorRegion(api.base, world.player), block) : HitBlockKind::Other;
	aim.hit = BlockHit{block, face, kind};
	if (inspect) {
		if (api.setPosition) aim.position = Native::actorPosition(world.player);
		sampleHeldItem(world.player, aim);
	}
	return aim;
}

void* hudModel(const void* scene, const void* client) {
	if (!hasNativeVtable(api.base, scene, Profile::uiSceneVtable)) return nullptr;
	const auto* view = field<const void*>(scene, Profile::uiSceneViewOffset);
	const auto* controller = view ? field<const void*>(view, Profile::uiViewControllerOffset) : nullptr;
	if (!hasNativeVtable(api.base, controller, Profile::hudControllerVtable)) return nullptr;
	auto* model = field<void*>(controller, Profile::hudModelOffset);
	if (!hasNativeVtable(api.base, model, Profile::screenModelVtable) || field<const void*>(model, Profile::screenModelClientOffset) != client)
		return nullptr;
	return model;
}

namespace {

bool submit(void* model, const void* client, const BuildContext& world, std::string_view command) {
	if (!api.command || !model || !world.level || !sameWorld(world, Native::buildWorld(api.base, client))) return false;
	try {
		const Native::GameText text(api.strings, command);
		const auto result = api.command(model, text.get());
		if (!result) return true;
		Diagnostics::write("Native world command rejected (result=%u).", static_cast<unsigned>(result));
	} catch (...) {
		Diagnostics::write("Native world command submission failed.");
	}
	return false;
}

}  // namespace

bool sendCommand(void* model, const void* client, const BuildContext& world, std::string_view command) {
	return !stopped.load(std::memory_order_acquire) && submit(model, client, world, command);
}

bool removeTickingArea(void* model, const void* client, const BuildContext& world, std::string_view command) {
	return command.substr(0, 29) == "/tickingarea remove bh_build_" && submit(model, client, world, command);
}

std::size_t sendCommands(void* model, const void* client, const BuildContext& world, const std::vector<std::string>& commands,
                         std::string_view addedArea) {
	std::size_t sent = 0;
	for (const auto& command : commands) {
		NativeModManager::allowBuilderCommand(command, addedArea);
		if (!sendCommand(model, client, world, command)) break;
		++sent;
	}
	return sent;
}

void restorePose(const void* client, const BuildContext& world, const PlayerPose& pose) {
	if (!api.setPosition || !world.level || !sameWorld(world, currentWorld(client))) return;
	auto* player = const_cast<void*>(world.player);
	api.setPosition(player, &pose.position);
	api.setRotation(player, &pose.view);
}

bool copyExport(std::string_view text) {
	if (stopped.load(std::memory_order_acquire) || text.empty() || text.size() > static_cast<std::size_t>(INT_MAX)) return false;
	const int length = static_cast<int>(text.size());
	const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
	if (!size) return false;
	std::wstring wide(size, L'\0');
	return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, wide.data(), size) == size && Clipboard::copyDesktopText(wide);
}

Features install(const std::uint8_t* base, Native::GameStrings strings, Tick tick, Selection selection) {
	using namespace Profile;
	const auto checked = [base](std::initializer_list<Signature> signatures) {
		for (const auto& sig : signatures)
			if (!Native::matches(base, sig)) return false;
		return true;
	};
	if (!Native::matchesVirtual(base, clientInstanceVtable, clientLevelSlot, getClientLevel) ||
	    !checked({getMinecraftLevel, getActorRegion, regionDimensionLoad, dimensionLevelLoad, getDimensionId})) return {};
	api.base = base;
	if (!Native::matchesVirtual(base, localPlayerVtable, localPlayerTickSlot, localPlayerTick) || !checked({localPlayerClientStore})) return {};
	const bool aim = checked({getSolidHit, solidHitStoreCall, clearSolidHit, setActorRotation});
	const bool builder = aim && strings && checked({executeWorldCommand, hudModelConstructorCall, hudModelStore});
	const bool cords = aim && Native::matchesVirtual(base, regionVtable, getBlockSlot, getRegionBlock) &&
	                   Native::matchesVirtual(base, blockVtable, blockLegacySlot, useBlockLegacy);
	api.strings = strings;
	api.tick = tick;
	api.selection = selection;
	if (builder) api.command = reinterpret_cast<decltype(api.command)>(base + executeWorldCommand.rva);
	if (cords) api.block = reinterpret_cast<decltype(api.block)>(base + getRegionBlock.rva);
	if ((builder || cords) && checked({playerSelectedItem, inventorySelectedItem, isItemStackEmpty})) {
		api.axe = cords && checked({getItemId, woodenAxeRegistration});
		api.heldBlock = builder && Native::matchesVirtual(base, blockItemVtable, blockItemPropertySlot, itemBlockHolderLoad) &&
		                Native::matches(base, blockLegacyNameStore);
		if (api.axe || api.heldBlock) {
			api.selectedItem = reinterpret_cast<decltype(api.selectedItem)>(base + playerSelectedItem.rva);
			api.stackEmpty = reinterpret_cast<decltype(api.stackEmpty)>(base + isItemStackEmpty.rva);
		}
	}
	if (cords && Native::matchesVirtual(base, localPlayerVtable, localPlayerPositionSlot, setLocalPlayerPosition) &&
	    Native::matchesVirtual(base, localPlayerVtable, actorRotationSlot, setActorRotation) && Native::matches(base, actorPositionStore)) {
		api.setPosition = reinterpret_cast<decltype(api.setPosition)>(base + setLocalPlayerPosition.rva);
		api.setRotation = reinterpret_cast<decltype(api.setRotation)>(base + setActorRotation.rva);
	}
	if (!hook(localPlayerTick, &onLocalTick, api.originalTick)) return {};
	bool previews = false;
	if ((builder || cords) && checked({renderBlockSelection, renderBlockSelectionCall, rendererClientStore, selectionScreenContext,
	             selectionRenderState, selectionDrawCalls, tessellateSelectionBox,
	             flushSelectionBox, setTessellatorTranslation, tessellatorBegin, setRenderColor})) {
		api.tessellate = reinterpret_cast<decltype(api.tessellate)>(base + tessellateSelectionBox.rva);
		api.flush = reinterpret_cast<decltype(api.flush)>(base + flushSelectionBox.rva);
		api.translate = reinterpret_cast<decltype(api.translate)>(base + setTessellatorTranslation.rva);
		api.setColor = reinterpret_cast<decltype(api.setColor)>(base + setRenderColor.rva);
		previews = hook(renderBlockSelection, &onSelection, api.originalSelection);
	}
	ready.store(true, std::memory_order_release);
	Diagnostics::write("Construction: selected block binding %s.", api.heldBlock ? "verified" : "unavailable");
	return {builder, cords, api.axe, api.setPosition != nullptr, previews, true};
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

}  // namespace Horion::McChinaDev::NativeConstruction
