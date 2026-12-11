#include "NativeCamera.h"

#include "NativeGame.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>

namespace Horion::McChinaDev::NativeCamera {
namespace {

using namespace Win32;
using Rotation = std::array<float, 4>;
using SetHeading = bool(__thiscall*)(void*, const ViewAngles*, void*);

struct CameraApi {
	const std::uint8_t* base = nullptr;
	Playing playing = nullptr;
	void*(__thiscall* activeCamera)(const void*) = nullptr;
	Position*(__thiscall* euler)(const void*, Position*) = nullptr;
	void(__thiscall* setOrientation)(void*, const Rotation*) = nullptr;
	std::uint8_t**(__thiscall* findController)(const void*, std::uint8_t**, const void*) = nullptr;
	SetHeading setFirstPersonHeading = nullptr, setOrbitHeading = nullptr;
} api;

enum CameraMode : unsigned { Look = 1, LevelRoll = 2 };
std::atomic<unsigned> requestedModes{0};
std::atomic<bool> ready{false}, stopping{false};
std::atomic<bool> sawLook{false}, sawLevelRoll{false};

struct CameraOwner {
	const void* client = nullptr;
	Native::LocalWorld world;
	const void* level = nullptr;
	const void* dimension = nullptr;
	std::uint8_t* manager = nullptr;
	void* camera = nullptr;

	bool operator==(const CameraOwner& other) const {
		return client == other.client && world == other.world && level == other.level && dimension == other.dimension &&
		       manager == other.manager && camera == other.camera;
	}
};

struct HeadingControl {
	std::uint8_t* controller = nullptr;
	std::uint8_t* behavior = nullptr;
	bool orbit = false;
};

std::mutex cameraMutex;
std::condition_variable cameraIdle;
CameraOwner detached;

CameraOwner activeCamera(const void* client) {
	CameraOwner owner;
	owner.client = client;
	owner.world = Native::localWorld(api.base, client);
	if (!owner.world) return owner;
	owner.level = Native::clientLevel(api.base, client);
	if (!Native::isClientLevel(api.base, owner.level)) return owner;
	const auto* region = Native::actorRegion(api.base, owner.world.player);
	owner.dimension = Native::regionDimension(api.base, region);
	if (!owner.dimension || field<const void*>(owner.dimension, Profile::dimensionLevelOffset) != owner.level) return owner;
	owner.manager = field<std::uint8_t*>(client, Profile::clientCameraManagerOffset);
	if (!owner.manager) return owner;
	auto* camera = api.activeCamera(owner.manager);
	if (camera == owner.manager + Profile::managerCameraOffset && field<std::uint8_t>(camera, Profile::cameraSyncEnabledOffset))
		owner.camera = camera;
	return owner;
}

HeadingControl headingControl(std::uint8_t* manager) {
	using namespace Profile;
	if (!api.findController) return {};
	std::uint8_t* node = nullptr;
	api.findController(manager + managerControllerMapOffset, &node, manager + managerCameraKeyOffset);
	if (!node) return {};
	auto* controller = node == field<const void*>(manager, managerControllerEndOffset) ?
	                   manager + managerFallbackControllerOffset : node + cameraNodeControllerOffset;
	auto* first = field<std::uint8_t* const*>(controller, cameraBehaviorsBeginOffset);
	const auto* end = field<std::uint8_t* const*>(controller, cameraBehaviorsEndOffset);
	if (!first || reinterpret_cast<std::uintptr_t>(first) > reinterpret_cast<std::uintptr_t>(end)) return {};
	for (; first != end; ++first) {
		if (hasNativeVtable(api.base, *first, firstPersonLookVtable)) return {controller, *first, false};
		if (hasNativeVtable(api.base, *first, orbitLookVtable)) return {controller, *first, true};
	}
	return {};
}

void orient(void* camera, float pitch, float yaw) {
	const auto rotation = levelCameraRotation(pitch, yaw);
	api.setOrientation(camera, &rotation);
}

bool alignHeading(const CameraOwner& owner, const HeadingControl& control, ViewAngles heading) {
	if (!control.behavior) return false;
	const auto pitchBias = field<float>(owner.camera, Profile::cameraPitchBiasOffset);
	const auto yawBias = field<float>(owner.camera, Profile::cameraYawBiasOffset);
	const bool facesFront = field<std::uint8_t>(owner.camera, Profile::cameraFrontOffset) != 0;
	const float unbiasedPitch = (facesFront ? -heading.pitch : heading.pitch) - pitchBias;
	const float unbiasedYaw = heading.yaw - yawBias;
	if (!std::isfinite(unbiasedPitch) || !std::isfinite(unbiasedYaw)) return false;
	const float pitch = std::clamp(unbiasedPitch, -90.f, 90.f);
	const float yaw = std::remainder(unbiasedYaw, 360.f);
	// Both look behaviors accept polar angle and azimuth in degrees. Seed the
	// live controller as well as the composed camera it will update next frame.
	const ViewAngles spherical{90.f - pitch, 90.f + yaw};
	const auto setHeading = control.orbit ? api.setOrbitHeading : api.setFirstPersonHeading;
	if (!setHeading(control.behavior, &spherical, control.controller)) return false;
	if (control.orbit) {
		const auto target = field<std::array<float, 2>>(control.behavior, Profile::orbitTargetAnglesOffset);
		const std::array<float, 2> velocity{};
		std::memcpy(control.behavior + Profile::orbitCurrentAnglesOffset, &target, sizeof(target));
		std::memcpy(control.behavior + Profile::orbitAngularVelocityOffset, &velocity, sizeof(velocity));
	} else {
		const float pendingYaw = 0.f;
		std::memcpy(control.behavior + Profile::firstPersonPendingYawOffset, &pendingYaw, sizeof(pendingYaw));
	}
	constexpr float toRadians = .017453292519943295f;
	orient(owner.camera, pitch * toRadians, yaw * toRadians);
	return true;
}

bool alignToPlayer(const CameraOwner& owner) {
	return alignHeading(owner, headingControl(owner.manager), field<ViewAngles>(owner.world.player, Profile::actorPitchOffset));
}

// Called with cameraMutex held. A former owner is only an identity; all
// game memory used for restoration is obtained from the current client frame.
bool reattach(const CameraOwner& current, bool keepDetached) {
	if (!detached.camera || detached.client != current.client) return false;
	const bool same = detached == current;
	if (same && keepDetached) return false;
	const bool restored = same && alignToPlayer(current);
	detached = {};
	cameraIdle.notify_all();
	return restored;
}

unsigned activeModes(bool playing) {
	return playing && !stopping.load(std::memory_order_acquire) ? requestedModes.load(std::memory_order_relaxed) : 0;
}

bool __cdecl onHeading(const void* player, void* camera, const void* caller) noexcept {
	if (!ready.load(std::memory_order_acquire) || caller != api.base + Profile::inputCameraSyncReturn || !camera) return false;
	try {
		if (!activeModes(true)) {
			const std::lock_guard lock(cameraMutex);
			if (!detached.camera) return false;
		}
		const auto* client = Native::localPlayerClient(api.base, player);
		if (!client) return false;
		const auto owner = activeCamera(client);
		if (owner.camera != camera || owner.world.player != player) return false;
		const bool playing = api.playing(client);
		const std::lock_guard lock(cameraMutex);
		const unsigned modes = activeModes(playing);
		const bool look = (modes & Look) && headingControl(owner.manager).behavior;
		if (reattach(owner, look)) return true;
		if (modes & LevelRoll) {
			Position angles{};
			api.euler(camera, &angles);
			if (std::isfinite(angles.x) && std::isfinite(angles.y) && std::isfinite(angles.z) && std::abs(angles.z) > .00001f) {
				orient(camera, angles.x, angles.y);
				if (!sawLevelRoll.exchange(true, std::memory_order_relaxed))
					Diagnostics::write("NoHurtcam: removed roll from the local gameplay camera.");
			}
		}
		if (look) {
			detached = owner;
			if (!sawLook.exchange(true, std::memory_order_relaxed))
				Diagnostics::write("Freelook: detached the local camera from the player heading.");
		}
		return look;
	} catch (...) {
		return false;
	}
}

void* continueHeading = nullptr;
const void* finishHeading = nullptr;

// Only the heading writeback follows this point. The original camera update
// and its event callbacks have already run; both paths keep the game's epilogue.
__declspec(naked) void headingDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		push dword ptr [ebp + 4]
		push edi
		push esi
		call onHeading
		add esp, 12
		test al, al
		jnz skipHeading
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueHeading]
	skipHeading:
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [finishHeading]
	}
}

}  // namespace

Features install(const std::uint8_t* base, Playing playing) {
	using namespace Profile;
	if (!Native::matchesVirtual(base, clientInstanceVtable, clientCameraManagerSlot, getClientCameraManager) ||
	    !Native::matchesVirtual(base, clientInstanceVtable, clientLevelSlot, getClientLevel)) return {};
	for (const auto& signature : {getMinecraftLevel, getActorRegion, regionDimensionLoad, dimensionLevelLoad, localPlayerClientStore,
	                             setActorRotation, getActiveCamera, inputCameraLookup, inputCameraSync, localPlayerCameraSync,
	                             cameraSyncEnabled, cameraHeadingDispatch, cameraHeadingTail, cameraHeadingDone,
	                             cameraActorAngles, cameraAngleBias, cameraEuler, cameraSetOrientation}) {
		if (!Native::matches(base, signature)) return {};
	}
	api.base = base;
	api.playing = playing;
	api.activeCamera = reinterpret_cast<decltype(api.activeCamera)>(base + getActiveCamera.rva);
	api.euler = reinterpret_cast<decltype(api.euler)>(base + cameraEuler.rva);
	api.setOrientation = reinterpret_cast<decltype(api.setOrientation)>(base + cameraSetOrientation.rva);
	const bool freelook = Native::matches(base, findCameraController) && Native::matches(base, cameraControllerSelect) &&
	                      Native::matches(base, cameraFallbackController) && Native::matches(base, cameraBehaviorLayout) &&
	                      Native::matchesVirtual(base, firstPersonLookVtable, cameraHeadingSetterSlot, firstPersonHeading) &&
	                      Native::matchesVirtual(base, orbitLookVtable, cameraHeadingSetterSlot, orbitHeading);
	if (freelook) {
		api.findController = reinterpret_cast<decltype(api.findController)>(base + findCameraController.rva);
		api.setFirstPersonHeading = reinterpret_cast<SetHeading>(base + firstPersonHeading.rva);
		api.setOrbitHeading = reinterpret_cast<SetHeading>(base + orbitHeading.rva);
	}
	finishHeading = base + cameraHeadingDone.rva;
	auto* target = const_cast<std::uint8_t*>(base + cameraHeadingTail.rva);
	auto status = HookLifetime::create(target, reinterpret_cast<void*>(&headingDetour), &continueHeading);
	if (status == MH_OK) status = MH_EnableHook(target);
	if (status != MH_OK) {
		Diagnostics::write("Camera heading hook unavailable: %s.", MH_StatusToString(status));
		return {};
	}
	ready.store(true, std::memory_order_release);
	return {freelook, true};
}

void configure(const VisualSettings& settings) noexcept {
	requestedModes.store((settings.freelook ? Look : 0u) | (settings.shakeControl ? LevelRoll : 0u), std::memory_order_relaxed);
}

void updateClient(const void* client) {
	{
		const std::lock_guard lock(cameraMutex);
		if (!detached.camera || detached.client != client) return;
	}
	const auto current = activeCamera(client);
	const bool playing = current.camera && (activeModes(true) & Look) && api.playing(client);
	const std::lock_guard lock(cameraMutex);
	reattach(current, (activeModes(playing) & Look) != 0);
}

void syncHeading(const void* client) {
	if (!ready.load(std::memory_order_acquire) || !api.findController) return;
	const auto owner = activeCamera(client);
	if (!owner.camera) return;
	const std::lock_guard lock(cameraMutex);
	alignToPlayer(owner);
}

bool turnTo(const void* client, const BuildContext& world, const ViewAngles& heading) {
	if (!ready.load(std::memory_order_acquire) || !api.findController || !api.playing(client)) return false;
	const auto owner = activeCamera(client);
	if (!owner.camera || owner.level != world.level || owner.world.player != world.player || owner.world.server != world.localServer) return false;
	const std::lock_guard lock(cameraMutex);
	if (stopping.load(std::memory_order_acquire) || (requestedModes.load(std::memory_order_relaxed) & Look) || detached.camera ||
	    !alignHeading(owner, headingControl(owner.manager), heading)) return false;
	const auto rotate = reinterpret_cast<void(__thiscall*)(void*, const ViewAngles*)>(api.base + Profile::setActorRotation.rva);
	rotate(const_cast<void*>(world.player), &heading);
	return true;
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

bool prepareUnload() {
	std::unique_lock lock(cameraMutex);
	return cameraIdle.wait_for(lock, std::chrono::seconds(2), [] { return !detached.camera; });
}

}  // namespace Horion::McChinaDev::NativeCamera
