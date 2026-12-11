#include "NativeMisc.h"
#include "CursorLimitBridge.h"

#include "Diagnostics.h"
#include "HookLifetime.h"
#include "NativeAbi.h"

#include <atomic>
#include <cmath>
#include <type_traits>

namespace Horion::Win32::NativeMisc {
namespace {
using Read = bool(__thiscall*)(const void*);
using Paint = void(__thiscall*)(void*, const void*, const void*);
struct Api {
	const std::uint8_t* base = nullptr;
	PlayingWorld local = nullptr;
	Read originalImmobile = nullptr, alive = nullptr, asleep = nullptr, creative = nullptr;
	Paint originalPaint = nullptr;
	void(__thiscall* rotate)(void*, const ViewAngles*) = nullptr;
} api;
std::atomic<std::uint32_t> bound{0}, enabled{0};
std::atomic<const void*> localLevel{nullptr};
std::atomic<bool> stopping{false}, fastPickup{true};

bool active(MiscModule id) { return !stopping.load(std::memory_order_relaxed) && (enabled.load(std::memory_order_acquire) & miscBit(id)); }

bool __fastcall onImmobile(const void* player, void*) {
	const bool result = api.originalImmobile(player);
	if (result && active(MiscModule::AntiImmobile) && hasNativeVtable(api.base, player, Profile::localPlayerVtable) &&
	    api.local(player).player == player && api.alive(player) && !api.asleep(player)) return false;
	return result;
}

void __fastcall onPainting(void* renderer, void*, const void* context, const void* renderData) {
	if (active(MiscModule::NoPaintingCrash) && renderData && hasNativeVtable(api.base, renderer, Profile::paintingRendererVtable)) {
		const auto* level = localLevel.load(std::memory_order_acquire);
		const auto* actor = field<const void*>(renderData, 0);
		if (level && hasNativeVtable(api.base, actor, Profile::paintingVtable) && field<const void*>(actor, Profile::actorLevelOffset) == level) return;
	}
	api.originalPaint(renderer, context, renderData);
}

void __cdecl scaleFlyingItem(float* elapsed) noexcept {
	if (active(MiscModule::VanillaPlus) && fastPickup.load(std::memory_order_relaxed) && localLevel.load(std::memory_order_acquire) &&
	    *elapsed > 0.f && *elapsed <= .15f) *elapsed *= 6.f;
}
}  // namespace

std::uint32_t available() { return bound.load(std::memory_order_acquire); }
void configure(const MiscSettings& settings) {
	fastPickup.store(settings.fastItemLerp, std::memory_order_relaxed);
	enabled.store(settings.mask() & available(), std::memory_order_release);
}
void track(const BuildContext& world) {
	localLevel.store(world.player && world.localServer ? world.level : nullptr, std::memory_order_release);
}
bool creative(const BuildContext& world) {
	return api.creative && world.level && world.localServer && hasNativeVtable(api.base, world.player, Profile::localPlayerVtable) && api.creative(world.player);
}
void stop() noexcept { stopping.store(true, std::memory_order_release); }

void tick(const BuildContext& world, bool playing, const MiscSettings& settings) {
	if (!playing || !active(MiscModule::Derp) || !world.player || api.local(world.player).player != world.player) return;
	const auto phase = GetTickCount64() / 50;
	const auto yaw = float((phase * (settings.randomRoll ? 137 : 1)) % 360);
	const auto pitch = std::sin(yaw * .01745329252f) * (settings.randomRoll ? 75.f : 45.f);
	const ViewAngles view{pitch, yaw};
	api.rotate(const_cast<void*>(world.player), &view);
}

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld world) {
	api.base = base; api.local = world;
	const auto check = [&](std::initializer_list<Profile::Signature> list) {
		for (const auto& s : list) if (!matches(base, s)) { Diagnostics::write("Misc binding mismatch at RVA %08X.", s.rva); return false; }
		return true;
	};
	const auto slot = [&](std::uint32_t vtable, std::uint32_t index, Profile::Signature s) {
		return field<const void*>(base + vtable, index * sizeof(void*)) == base + s.rva;
	};
	const auto bind = [base](auto& fn, Profile::Signature s) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(base + s.rva); };
	const auto hook = [&](Profile::Signature s, auto detour, auto& original) {
		auto* target = const_cast<std::uint8_t*>(base + s.rva);
		void* continuation = nullptr;
		auto status = HookLifetime::create(target, reinterpret_cast<void*>(detour), &continuation);
		if (status != MH_OK) return false;
		original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(continuation);
		return MH_EnableHook(target) == MH_OK;
	};
	std::uint32_t flags = 0;
	if (check({Profile::isCreativePlayer}) && slot(Profile::localPlayerVtable, Profile::creativePlayerSlot, Profile::isCreativePlayer))
		bind(api.creative, Profile::isCreativePlayer);
	if (check({Profile::setPlayerView})) { bind(api.rotate, Profile::setPlayerView); flags |= miscBit(MiscModule::Derp); }
	if (check({Profile::playerImmobile, Profile::mobVisualAlive, Profile::playerSleeping}) &&
	    slot(Profile::localPlayerVtable, Profile::playerImmobileSlot, Profile::playerImmobile) &&
	    slot(Profile::localPlayerVtable, Profile::actorAliveSlot, Profile::mobVisualAlive)) {
		bind(api.alive, Profile::mobVisualAlive); bind(api.asleep, Profile::playerSleeping);
		if (hook(Profile::playerImmobile, &onImmobile, api.originalImmobile)) flags |= miscBit(MiscModule::AntiImmobile);
	}
	if (check({Profile::paintingRender}) && slot(Profile::paintingRendererVtable, Profile::paintingRenderSlot, Profile::paintingRender) &&
	    hook(Profile::paintingRender, &onPainting, api.originalPaint)) flags |= miscBit(MiscModule::NoPaintingCrash);
	if (check({Profile::flyingItemRender, Profile::flyingItemElapsed}) &&
	    slot(Profile::flyingItemRendererVtable, Profile::flyingItemRenderSlot, Profile::flyingItemRender)) {
		auto* target = const_cast<std::uint8_t*>(base + Profile::flyingItemElapsed.rva);
		void* continuation = nullptr;
		if (HookLifetime::create(target, reinterpret_cast<void*>(&flyingItemDetour), &continuation) == MH_OK) {
			bindFlyingItemBridge(&scaleFlyingItem, continuation);
			if (MH_EnableHook(target) == MH_OK) flags |= miscBit(MiscModule::VanillaPlus);
		}
	}
	bound.store(flags, std::memory_order_release);
	Diagnostics::write("Misc native binding mask %02X.", flags);
}
}  // namespace Horion::Win32::NativeMisc
