#include "NativeMisc.h"

#include "NativeCamera.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::McChinaDev::NativeMisc {
namespace {

using namespace Win32;
using ReadFlag = bool(__thiscall*)(const void*);
struct MiscApi {
	const std::uint8_t* base = nullptr;
	Native::GameStrings strings;
	NativeWorldTools::PlayingWorld playingWorld = nullptr;
	ReadFlag originalImmobile = nullptr, alive = nullptr, asleep = nullptr, creative = nullptr, grounded = nullptr;
	std::uintptr_t(__thiscall* originalPaint)(void*, const void*, const void*) = nullptr;
	std::uint8_t(__thiscall* chat)(void*, const GameString*) = nullptr;
	void(__thiscall* rotate)(void*, const ViewAngles*) = nullptr;
	void(__thiscall* position)(void*, const Position*) = nullptr;
	void(__thiscall* motion)(void*, const Position*) = nullptr;
} api;

std::atomic<std::uint32_t> bindings{0}, selected{0};
std::atomic<bool> stopping{false}, fastPickup{true};

struct RenderScope {
	const void* client = nullptr;
	Native::LocalWorld world;
	const void* level = nullptr;
	std::uint64_t expires = 0;
};
SRWLOCK renderLock = SRWLOCK_INIT;
RenderScope renderScope;

struct Survey {
	const void* client;
	BuildContext world;
	std::uint64_t actorId;
	PlayerPose origin;
	BlockPosition support;
	Position position;
	float eyeHeight;
};
std::mutex surveyMutex;
std::condition_variable surveyIdle;
std::optional<Survey> survey;

struct Actions {
	BuildContext world{};
	std::optional<BlockPosition> warp;
	std::uint64_t warpUntil = 0, repeatAt = 0;
	bool sneak = false;
};
thread_local Actions actions;

bool hasTable(const void* object, std::uint32_t table) { return hasNativeVtable(api.base, object, table); }

bool enabled(MiscModule module) {
	return !stopping.load(std::memory_order_acquire) && (selected.load(std::memory_order_acquire) & miscBit(module));
}

const void* hosted(const BuildContext& world) {
	return world.level && world.player ? Native::hostedLevel(api.base, world.localServer) : nullptr;
}

const void* localRenderLevel() {
	AcquireSRWLockShared(&renderLock);
	const auto scope = renderScope;
	ReleaseSRWLockShared(&renderLock);
	if (!scope.level || GetTickCount64() >= scope.expires || !(scope.world == Native::localWorld(api.base, scope.client)) ||
	    Native::clientLevel(api.base, scope.client) != scope.level) return nullptr;
	return scope.level;
}

bool __fastcall onImmobile(const void* player, void*) {
	const bool original = api.originalImmobile(player);
	if (original && enabled(MiscModule::AntiImmobile) && hasTable(player, Profile::localPlayerVtable)) {
		try {
			const auto world = api.playingWorld(player);
			if (world.player == player && hosted(world) && api.alive(player) && !api.asleep(player)) return false;
		} catch (...) { /* The native query remains authoritative on failure. */ }
	}
	return original;
}

std::uintptr_t __fastcall onPainting(void* renderer, void*, const void* context, const void* data) {
	if (enabled(MiscModule::NoPaintingCrash) && data && hasTable(renderer, Profile::paintingRendererVtable)) {
		const auto* actor = field<const void*>(data, 0);
		if (hasTable(actor, Profile::paintingVtable)) {
			const auto* level = localRenderLevel();
			if (level && field<const void*>(actor, Profile::actorLevelOffset) == level) return 0;
		}
	}
	return api.originalPaint(renderer, context, data);
}

void __cdecl scalePickup(const void* renderer, float* elapsed) noexcept {
	if (enabled(MiscModule::VanillaPlus) && fastPickup.load(std::memory_order_relaxed) && hasTable(renderer, Profile::flyingItemRendererVtable) &&
	    *elapsed > 0.f && *elapsed <= .15f && localRenderLevel()) *elapsed *= 6.f;
}

void* continuePickup = nullptr;
enum { pickupRendererSlot = Profile::flyingItemRendererFrameOffset, xmm0Slot = 160 };

// Preserve the live native registers and flags, then replay the comparison and
// interpolation store with the adjusted age in the saved XMM0 lane.
__declspec(naked) void pickupDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea edx, [esp + xmm0Slot]
		push edx
		push dword ptr [ebp - pickupRendererSlot]
		call scalePickup
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continuePickup]
	}
}

// Called with surveyMutex held. Never write a pose to an actor from a previous
// world, even if the client pointer was reused.
bool sameSurvey(const void* client, const BuildContext& world) {
	return survey && survey->client == client && world.player && NativeConstruction::sameWorld(survey->world, world) &&
	       field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset) == survey->actorId;
}

void stopMotion(void* player) {
	const Position still{};
	api.motion(player, &still);
	const float noFall = 0.f;
	std::memcpy(static_cast<std::uint8_t*>(player) + Profile::actorFallDistanceOffset, &noFall, sizeof(noFall));
}

bool safeOrigin(const BuildContext& world, const Survey& saved) {
	const auto& origin = saved.origin.position;
	return NativeWorldTools::safeFooting(world, saved.support) &&
	       NativeWorldTools::clearSurveySpace(world, {origin.x, origin.y - saved.eyeHeight, origin.z});
}

bool restoreSurvey(const void* client, const BuildContext& world) {
	if (!survey || survey->client != client) return false;
	const bool same = sameSurvey(client, world);
	const auto saved = *std::exchange(survey, std::nullopt);
	surveyIdle.notify_all();
	if (same && hosted(world) && api.alive(world.player) && safeOrigin(world, saved)) {
		auto* player = const_cast<void*>(world.player);
		api.position(player, &saved.origin.position);
		api.rotate(player, &saved.origin.view);
		stopMotion(player);
		NativeCamera::syncHeading(client);
	}
	return same;
}

bool surveyTick(const void* client, const BuildContext& world, bool playing, const MovementInput& input) {
	const std::lock_guard lock(surveyMutex);
	if (survey && survey->client != client) return false;
	if (!playing || !enabled(MiscModule::Freecam) || !hosted(world) || !api.creative(world.player) || !api.alive(world.player))
		return restoreSurvey(client, world);
	if (survey && !sameSurvey(client, world)) return restoreSurvey(client, world);
	const auto current = Native::actorPosition(world.player);
	const auto angles = field<ViewAngles>(world.player, Profile::actorPitchOffset);
	if (!current || !std::isfinite(angles.yaw) || !std::isfinite(angles.pitch)) return restoreSurvey(client, world);
	if (!survey) {
		const float feet = field<float>(world.player, Profile::actorFeetYOffset);
		auto floor = floorWorldCell({current->x, feet + .015f, current->z});
		const auto id = field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset);
		const float eyeHeight = current->y - feet;
		if (!floor || !id || id == UINT64_MAX || !api.grounded(world.player) || eyeHeight < 0.f || eyeHeight > 2.f) return false;
		--(*floor)[1];
		if (!NativeWorldTools::safeFooting(world, *floor) || !NativeWorldTools::clearSurveySpace(world, {current->x, feet, current->z})) return false;
		survey = Survey{client, world, id, {*current, angles}, *floor, *current, eyeHeight};
		Diagnostics::write("Freecam: started local survey from verified footing.");
	}
	if (!safeOrigin(world, *survey)) return restoreSurvey(client, world);
	const auto direction = movementDirection(input, angles.yaw);
	const auto& anchor = survey->origin.position;
	const auto& old = survey->position;
	const Position next{old.x + direction.x * .32f, old.y + (int(input.jump) - int(input.sneak)) * .26f, old.z + direction.z * .32f};
	if (std::hypot(next.x - anchor.x, next.y - anchor.y, next.z - anchor.z) <= 16.f &&
	    NativeWorldTools::clearSurveySpace(world, {next.x, next.y - survey->eyeHeight, next.z})) survey->position = next;
	auto* player = const_cast<void*>(world.player);
	if (current->x != survey->position.x || current->y != survey->position.y || current->z != survey->position.z)
		api.position(player, &survey->position);
	stopMotion(player);
	return true;
}

void updateWarp(void* client, void* model, const BuildContext& world, const std::optional<BlockPosition>& picked,
                bool sneakPressed, const MiscSettings& settings, std::uint64_t now) {
	if (!enabled(MiscModule::Teleport)) { actions.warp.reset(); return; }
	if (actions.warp && now >= actions.warpUntil) actions.warp.reset();
	if (picked) {
		actions.warp.reset();
		if (NativeWorldTools::safeFooting(world, *picked, settings.onlyHand)) {
			actions.warp = *picked;
			actions.warpUntil = now + 15000;
			Native::showMessage(client, "[Teleport] Destination selected. Press Shift to teleport.");
		}
	} else if (sneakPressed && actions.warp) {
		const auto cell = *std::exchange(actions.warp, std::nullopt);
		if (!NativeWorldTools::safeFooting(world, cell, settings.onlyHand)) {
			Native::showMessage(client, "[Teleport] Destination is no longer clear or loaded.");
			return;
		}
		const auto center = [](int coordinate) {
			return (coordinate < 0 ? "-" + std::to_string(-1 - coordinate) : std::to_string(coordinate)) + ".5";
		};
		const auto command = "/tp @s " + center(cell[0]) + ' ' + std::to_string(cell[1] + 1) + ' ' + center(cell[2]);
		if (!NativeConstruction::sendCommand(model, client, world, command)) Native::showMessage(client, "[Teleport] Minecraft did not accept the teleport command.");
	}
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
	if (status != MH_OK) Diagnostics::write("Misc hook at RVA 0x%08X unavailable: %s.", signature.rva, MH_StatusToString(status));
	return status == MH_OK;
}

}  // namespace

std::uint32_t install(const std::uint8_t* base, Native::GameStrings strings, NativeWorldTools::PlayingWorld playingWorld,
                      const NativeConstruction::Features& construction, const NativeWorldTools::Features& world, bool cameraHeading) {
	using namespace Profile;
	api.base = base;
	api.strings = strings;
	api.playingWorld = playingWorld;
	const auto checked = [base](std::initializer_list<Signature> list) {
		return std::all_of(list.begin(), list.end(), [base](const auto& signature) { return Native::matches(base, signature); });
	};
	const auto slot = [base](std::uint32_t table, std::uint32_t index, const Signature& signature) {
		return Native::matchesVirtual(base, table, index, signature);
	};
	const auto local = [&](std::uint32_t index, const Signature& signature) { return slot(localPlayerVtable, index, signature); };
	const auto bind = [base](auto& method, const Signature& signature) { method = reinterpret_cast<std::remove_reference_t<decltype(method)>>(base + signature.rva); };
	if (!checked({getMinecraftLevel, serverLevelOwner}) || !slot(clientInstanceVtable, clientLevelSlot, getClientLevel)) return 0;
	std::uint32_t flags = 0;
	const auto add = [&](MiscModule module) { flags |= miscBit(module); };
	if (construction.playerTick) {
		if (world.autoBreak) add(MiscModule::Fucker);
		if (world.warpTerrain && construction.builder) add(MiscModule::Teleport);
		if (strings && checked({worldChat, worldChatSubmit, hudModelConstructorCall, hudModelStore})) {
			bind(api.chat, worldChat);
			add(MiscModule::Spammer);
		}
		if (cameraHeading && local(actorRotationSlot, setActorRotation)) {
			bind(api.rotate, setActorRotation);
			add(MiscModule::Derp);
		}
	}
	if (local(actorAliveSlot, mobAlive)) bind(api.alive, mobAlive);
	if (api.alive && playingWorld && local(playerSleepingSlot, playerSleeping) && local(playerImmobileSlot, playerImmobile)) {
		bind(api.asleep, playerSleeping);
		if (hook(playerImmobile, &onImmobile, api.originalImmobile)) add(MiscModule::AntiImmobile);
	}
	if (api.rotate && api.alive && world.surveyTerrain && construction.restorePose && checked({actorFallDistanceClear, actorUniqueIdAccess}) &&
	    local(creativePlayerSlot, isCreativePlayer) && local(actorGroundSlot, actorOnGround) &&
	    local(localPlayerPositionSlot, setLocalPlayerPosition) && local(actorSetMotionSlot, actorSetMotion)) {
		bind(api.creative, isCreativePlayer);
		bind(api.grounded, actorOnGround);
		bind(api.position, setLocalPlayerPosition);
		bind(api.motion, actorSetMotion);
		add(MiscModule::Freecam);
	}
	if (checked({paintingActorLoad, renderDataActor}) && slot(paintingRendererVtable, paintingRenderSlot, paintingRender) &&
	    hook(paintingRender, &onPainting, api.originalPaint)) add(MiscModule::NoPaintingCrash);
	if (checked({flyingItemAge, flyingItemElapsed, flyingItemInterp}) && slot(flyingItemRendererVtable, flyingItemRenderSlot, flyingItemRender) &&
	    hook(flyingItemElapsed, &pickupDetour, continuePickup)) add(MiscModule::VanillaPlus);
	bindings.store(flags, std::memory_order_release);
	return flags;
}

void configure(const MiscSettings& settings) {
	fastPickup.store(settings.fastItemLerp, std::memory_order_relaxed);
	selected.store(settings.mask() & bindings.load(std::memory_order_acquire), std::memory_order_release);
}

bool tick(void* client, const BuildContext& world, void* hud, bool playing, const std::optional<BlockPosition>& picked,
          const MovementInput& input, const MiscSettings& settings, std::uint64_t now) {
	if ((enabled(MiscModule::Freecam) || surveying(client)) && surveyTick(client, world, playing, input)) {
		actions = {};
		return true;
	}
	if (!playing || stopping.load(std::memory_order_acquire)) { actions = {}; return false; }
	if (!NativeConstruction::sameWorld(actions.world, world)) actions = {world};
	const bool sneakPressed = !std::exchange(actions.sneak, input.sneak) && input.sneak;
	if (hud && hosted(world)) {
		updateWarp(client, hud, world, picked, sneakPressed, settings, now);
		const auto text = enabled(MiscModule::Spammer) ? repeatMessage(settings.chatText) : std::string_view{};
		if (text.empty()) actions.repeatAt = 0;
		else if (!actions.repeatAt || now >= actions.repeatAt) {
			const bool due = actions.repeatAt != 0;
			actions.repeatAt = now + 1000ULL * std::clamp(settings.repeatDelay, 1, 10);
			if (due && NativeConstruction::sameWorld(world, NativeConstruction::currentWorld(client))) {
				const Native::GameText message(api.strings, text);
				api.chat(hud, message.get());
			}
		}
	} else {
		actions.warp.reset();
		actions.repeatAt = 0;
	}
	if (enabled(MiscModule::Derp) && hosted(world) && NativeConstruction::sameWorld(world, NativeConstruction::currentWorld(client))) {
		const auto phase = now / 50;
		const auto yaw = float((phase * (settings.randomRoll ? 137 : 1)) % 360);
		const ViewAngles view{std::sin(yaw * .01745329252f) * (settings.randomRoll ? 75.f : 45.f), yaw};
		api.rotate(const_cast<void*>(world.player), &view);
		NativeCamera::syncHeading(client);
	}
	return false;
}

bool surveying(const void* client) {
	const std::lock_guard lock(surveyMutex);
	return survey && survey->client == client;
}

void updateClient(const void* client, bool playing) {
	const bool show = playing && (enabled(MiscModule::NoPaintingCrash) || enabled(MiscModule::VanillaPlus));
	const bool returning = surveying(client) && (!playing || !enabled(MiscModule::Freecam));
	const auto world = show || returning ? Native::buildWorld(api.base, client) : BuildContext{};
	RenderScope scope;
	if (show && hosted(world)) scope = {client, {world.localServer, world.player}, world.level, GetTickCount64() + 500};
	AcquireSRWLockExclusive(&renderLock);
	if (scope.level || renderScope.client == client) renderScope = scope;
	ReleaseSRWLockExclusive(&renderLock);
	if (returning) {
		const std::lock_guard lock(surveyMutex);
		restoreSurvey(client, world);
	}
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

bool prepareUnload() {
	std::unique_lock lock(surveyMutex);
	return surveyIdle.wait_for(lock, std::chrono::seconds(2), [] { return !survey; });
}

}  // namespace Horion::McChinaDev::NativeMisc
