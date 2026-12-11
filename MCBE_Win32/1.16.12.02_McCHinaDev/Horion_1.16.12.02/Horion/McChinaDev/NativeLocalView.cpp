#include "NativeLocalView.h"

#include "NativeGame.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <intrin.h>
#include <type_traits>
#include <utility>

namespace Horion::McChinaDev::NativeLocalView {
namespace {

using namespace Win32;

using BuildLightData = void*(__thiscall*)(void*, void**, const void*, const void*);
using SetupFog = std::uint8_t(__thiscall*)(void*, const void*, float);
using FogColor = float*(__thiscall*)(const void*, float*, const float*, float);
using GetFov = float(__thiscall*)(const void*, float, bool);

struct ViewApi {
	const std::uint8_t* base = nullptr;
	bool(__thiscall* mouseGrabbed)(const void*) = nullptr;
	BuildLightData originalBaseLight = nullptr, originalNetherLight = nullptr;
	SetupFog originalSetupFog = nullptr;
	FogColor originalFogColor = nullptr;
	GetFov originalFov = nullptr;
};

ViewApi api;
enum Binding : unsigned { Bright = 1, Sky = 2, Zoom = 4 };
std::atomic<unsigned> bindings{0};
std::atomic<bool> stopped{false};
std::atomic<bool> fullBright{false}, zoomSelected{false}, zoomHeld{false}, smoothZoom{true};
std::atomic<float> magnification{3.f};
std::atomic<SkyMode> skyMode{SkyMode::Vanilla};
std::atomic<bool> sawGamma{false}, sawSkylight{false}, sawNightFog{false}, sawRainbowFog{false}, sawZoom{false};

thread_local const void* fogDimension = nullptr;
struct FogScope {
	explicit FogScope(const void* dimension) : previous(std::exchange(fogDimension, dimension)) {}
	~FogScope() { fogDimension = previous; }
	const void* previous;
};

struct CameraZoom {
	const void* renderer = nullptr;
	const void* level = nullptr;
	ZoomTransition transition;
};
static_assert(std::is_trivially_destructible_v<CameraZoom>);
thread_local CameraZoom cameraZoom;

const void* localLevel(const void* client) {
	return Native::localWorld(api.base, client) ? Native::clientLevel(api.base, client) : nullptr;
}

const void* rendererClient(const void* renderer) {
	if (!hasNativeVtable(api.base, renderer, Profile::playerRendererVtable)) return nullptr;
	const auto* client = field<const void*>(renderer, Profile::rendererClientOffset);
	if (!hasNativeVtable(api.base, client, Profile::clientInstanceVtable)) return nullptr;
	const auto* parent = field<const std::uint8_t*>(client, Profile::clientRendererOffset);
	return hasNativeVtable(api.base, parent, Profile::levelRendererVtable) && parent + Profile::playerRendererOffset == renderer
	       ? client : nullptr;
}

bool isLocalOverworld(const void* dimension, const void* level) {
	return level && hasNativeVtable(api.base, dimension, Profile::overworldDimensionVtable) &&
	       field<const void*>(dimension, Profile::dimensionLevelOffset) == level;
}

void updateLightValue(void* data, std::uint32_t offset, float value) {
	std::memcpy(static_cast<std::uint8_t*>(data) + offset, &value, sizeof(value));
}

void applyLightmap(void* builder, void** output, const void* client, bool baseBuilder) {
	if (stopped.load(std::memory_order_acquire)) return;
	const auto available = bindings.load(std::memory_order_acquire);
	const bool bright = (available & Bright) && fullBright.load(std::memory_order_relaxed);
	const bool night = baseBuilder && (available & Sky) && skyMode.load(std::memory_order_relaxed) == SkyMode::Night;
	if ((!bright && !night) || !output || !hasNativeVtable(api.base, *output, Profile::baseLightDataVtable)) return;
	const auto* level = localLevel(client);
	if (!level) return;
	if (night && hasNativeVtable(api.base, builder, Profile::overworldLightBuilderVtable) &&
	    isLocalOverworld(field<const void*>(builder, Profile::lightBuilderDimensionOffset), level)) {
		const auto vanilla = field<float>(*output, Profile::lightSkylightOffset);
		const auto adjusted = localNightSkylight(vanilla);
		if (adjusted < vanilla) {
			updateLightValue(*output, Profile::lightSkylightOffset, adjusted);
			if (!sawSkylight.exchange(true, std::memory_order_relaxed))
				Diagnostics::write("NightMode: adjusted local Overworld skylight.");
		}
	}
	if (bright) {
		const auto vanilla = field<float>(*output, Profile::lightGammaOffset);
		const auto adjusted = localFullBrightGamma(vanilla, true, true);
		if (adjusted > vanilla) {
			updateLightValue(*output, Profile::lightGammaOffset, adjusted);
			if (!sawGamma.exchange(true, std::memory_order_relaxed))
				Diagnostics::write("FullBright: adjusted temporary local lightmap gamma.");
		}
	}
}

void* __fastcall onBaseLight(void* builder, void*, void** output, const void* client, const void* frame) {
	auto* result = api.originalBaseLight(builder, output, client, frame);
	if (result == output) applyLightmap(builder, output, client, true);
	return result;
}

void* __fastcall onNetherLight(void* builder, void*, void** output, const void* client, const void* frame) {
	auto* result = api.originalNetherLight(builder, output, client, frame);
	if (result == output) applyLightmap(builder, output, client, false);
	return result;
}

std::uint8_t __fastcall onSetupFog(void* renderer, void*, const void* frame, float blend) {
	const void* localDimension = nullptr;
	if (!stopped.load(std::memory_order_acquire) && (bindings.load(std::memory_order_acquire) & Sky) &&
	    skyMode.load(std::memory_order_relaxed) != SkyMode::Vanilla) {
		if (const auto* level = localLevel(rendererClient(renderer))) {
			const auto* dimension = field<const void*>(renderer, Profile::rendererDimensionOffset);
			if (isLocalOverworld(dimension, level)) localDimension = dimension;
		}
	}
	const FogScope scope(localDimension);
	return api.originalSetupFog(renderer, frame, blend);
}

float* __fastcall onOverworldFog(const void* dimension, void*, float* output, const float* input, float daylight) {
	const auto mode = skyMode.load(std::memory_order_relaxed);
	if (!stopped.load(std::memory_order_acquire) && mode != SkyMode::Vanilla && output && fogDimension && dimension == fogDimension &&
	    _ReturnAddress() == api.base + Profile::fogColorReturn) {
		const auto rgba = localFogColor(mode, GetTickCount64());
		std::copy(rgba.begin(), rgba.end(), output);
		auto& seen = mode == SkyMode::Night ? sawNightFog : sawRainbowFog;
		if (!seen.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("%s: tinted local Overworld camera fog.", mode == SkyMode::Night ? "NightMode" : "RainbowSky");
		return output;
	}
	return api.originalFogColor(dimension, output, input, daylight);
}

float __fastcall onGetFov(const void* renderer, void*, float partialTick, bool useOptions) {
	if (!useOptions || _ReturnAddress() != api.base + Profile::worldFovReturn || stopped.load(std::memory_order_acquire) ||
	    !(bindings.load(std::memory_order_acquire) & Zoom))
		return api.originalFov(renderer, partialTick, useOptions);
	const bool active = zoomSelected.load(std::memory_order_relaxed) || zoomHeld.load(std::memory_order_relaxed);
	if (!active && !cameraZoom.level) return api.originalFov(renderer, partialTick, useOptions);
	const auto* client = rendererClient(renderer);
	const auto* level = localLevel(client);
	if (!level || !api.mouseGrabbed(client)) {
		cameraZoom = {};
		zoomHeld.store(false, std::memory_order_relaxed);
		return api.originalFov(renderer, partialTick, useOptions);
	}
	if (cameraZoom.renderer != renderer || cameraZoom.level != level) cameraZoom = {renderer, level, {}};
	const float target = active ? magnification.load(std::memory_order_relaxed) : 1.f;
	const float factor = cameraZoom.transition.advance(target, smoothZoom.load(std::memory_order_relaxed), GetTickCount64());
	if (factor <= 1.f) {
		cameraZoom = {};
		return api.originalFov(renderer, partialTick, useOptions);
	}
	const float vanilla = api.originalFov(renderer, partialTick, useOptions);
	const float adjusted = zoomFov(vanilla, factor);
	if (adjusted < vanilla && !sawZoom.exchange(true, std::memory_order_relaxed))
		Diagnostics::write("Zoom: narrowed the local world camera FOV.");
	return adjusted;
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
	if (status != MH_OK) Diagnostics::write("Visual hook at RVA 0x%08X unavailable: %s.", signature.rva, MH_StatusToString(status));
	return status == MH_OK;
}

}  // namespace

Features install(const std::uint8_t* base) {
	using namespace Profile;
	const auto checked = [base](std::initializer_list<Signature> signatures) {
		for (const auto& signature : signatures)
			if (!Native::matches(base, signature)) return false;
		return true;
	};
	const auto slot = [base](std::uint32_t table, std::uint32_t index, const Signature& signature) {
		return Native::matchesVirtual(base, table, index, signature);
	};
	if (!slot(clientInstanceVtable, clientLevelSlot, getClientLevel) || !checked({getMinecraftLevel})) return {};
	api.base = base;

	const bool baseBuilder = checked({baseLightDataConstructor}) &&
	    slot(baseLightBuilderVtable, lightBuilderSlot, buildBaseLightData) &&
	    slot(overworldLightBuilderVtable, lightBuilderSlot, buildBaseLightData);
	const bool brightBindings = baseBuilder && checked({baseLightGammaStore, netherLightGammaStore}) &&
	    slot(endLightBuilderVtable, lightBuilderSlot, buildBaseLightData) && slot(netherLightBuilderVtable, lightBuilderSlot, buildNetherLightData);
	const bool camera = slot(clientInstanceVtable, clientRendererSlot, getClientRenderer) && checked({getPlayerRenderer, rendererClientStore});
	const bool skyBindings = camera && baseBuilder && checked({baseLightSkylightStore, dimensionLevelLoad, setupCameraFog, setupPlayerFogCall, cameraFogColorCall}) &&
	    slot(overworldDimensionVtable, overworldFogSlot, overworldFogColor);
	const bool baseLight = (brightBindings || skyBindings) && hook(buildBaseLightData, &onBaseLight, api.originalBaseLight);
	const bool bright = baseLight && brightBindings && hook(buildNetherLightData, &onNetherLight, api.originalNetherLight);
	const bool sky = baseLight && skyBindings && hook(setupCameraFog, &onSetupFog, api.originalSetupFog) && hook(overworldFogColor, &onOverworldFog, api.originalFogColor);
	bool zoom = false;
	if (camera && checked({rendererGetFov, rendererFovResult, worldCameraFovCall, handCameraFovCall}) &&
	    slot(clientInstanceVtable, isMouseGrabbedSlot, isMouseGrabbed)) {
		api.mouseGrabbed = reinterpret_cast<decltype(api.mouseGrabbed)>(base + isMouseGrabbed.rva);
		zoom = hook(rendererGetFov, &onGetFov, api.originalFov);
	}
	bindings.store((bright ? Bright : 0u) | (sky ? Sky : 0u) | (zoom ? Zoom : 0u), std::memory_order_release);
	return {bright, sky, zoom};
}

void configure(const Win32::LocalViewSettings& settings) noexcept {
	magnification.store(std::isfinite(settings.zoomFactor) ?
	    std::clamp(settings.zoomFactor, LocalViewSettings::minZoom, LocalViewSettings::maxZoom) : 3.f, std::memory_order_relaxed);
	smoothZoom.store(settings.smoothZoom, std::memory_order_relaxed);
	zoomSelected.store(settings.zoom, std::memory_order_relaxed);
	fullBright.store(settings.fullBright, std::memory_order_relaxed);
	skyMode.store(settings.sky, std::memory_order_relaxed);
}

void holdZoom(bool held) noexcept { zoomHeld.store(held, std::memory_order_relaxed); }

void stop() noexcept { stopped.store(true, std::memory_order_release); }

}  // namespace Horion::McChinaDev::NativeLocalView
