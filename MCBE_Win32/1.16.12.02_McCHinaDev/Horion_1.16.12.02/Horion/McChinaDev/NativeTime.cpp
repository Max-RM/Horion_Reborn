#include "NativeTime.h"

#include "NativeGame.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>

namespace Horion::McChinaDev::NativeTime {
namespace {

using namespace Win32;

struct TimeApi {
	const std::uint8_t* base = nullptr;
	const void*(__thiscall* primaryClient)(const void*) = nullptr;
	float(__thiscall* originalDay)(const void*, int, float) = nullptr;
} api;

std::atomic<bool> scaleReady{false}, dayReady{false}, stopped{false};
std::atomic<bool> sawClientClock{false}, sawServerClock{false}, sawDay{false};
std::atomic<int> requestedRate{0};
std::atomic<float> requestedDay{-1.f};
constexpr ULONGLONG scopeLifetime = 1500;

struct LocalSession {
	Native::LocalWorld world;
	const void* clientLevel = nullptr;
	const void* serverLevel = nullptr;
	const void* serverMinecraft = nullptr;
	explicit operator bool() const { return clientLevel != nullptr; }
};

struct ServerClock {
	const void* server = nullptr;
	const void* level = nullptr;
	const void* timer = nullptr;
	ULONGLONG expires = 0;
};

struct DayScope {
	const void* dimension = nullptr;
	const void* level = nullptr;
	ULONGLONG expires = 0;
};

SRWLOCK scopeLock = SRWLOCK_INIT;
ServerClock serverClock;
DayScope clientDay;

LocalSession localSession(const void* client) {
	const auto world = Native::localWorld(api.base, client);
	if (!world) return {};
	const auto* level = Native::clientLevel(api.base, client);
	if (!Native::isClientLevel(api.base, level)) return {};
	const auto* minecraft = field<const void*>(world.server, Profile::serverMinecraftOffset);
	const auto* hostLevel = Native::minecraftLevel(api.base, minecraft);
	if (!hasNativeVtable(api.base, hostLevel, Profile::serverLevelVtable) || level == hostLevel) return {};
	return {world, level, hostLevel, minecraft};
}

ServerClock matchingServerClock(const void* receiver, const void* timer) {
	if (!hasNativeVtable(api.base, receiver, Profile::gameFrameVtable) ||
	    field<const void*>(receiver, Profile::clientSimulationTimerOffset) != timer) return {};
	const auto* frame = static_cast<const std::uint8_t*>(receiver);
	const auto* game = frame - Profile::gameFrameReceiverOffset;
	if (!hasNativeVtable(api.base, game, Profile::minecraftGameVtable)) return {};
	const auto* server = field<const void*>(game, Profile::localServerOffset);
	if (!hasNativeVtable(api.base, server, Profile::serverInstanceVtable)) return {};

	// This caller already resolved its primary client before advancing the timer.
	const auto* client = api.primaryClient(frame + Profile::primaryClientReceiverOffset);
	const auto session = localSession(client);
	if (!session || session.world.server != server ||
	    field<const void*>(client, Profile::clientGameOffset) != game + Profile::minecraftGameInterfaceOffset) return {};

	const auto* clientMinecraft = field<const void*>(client, Profile::clientMinecraftOffset);
	const auto* hostTimer = field<const void*>(server, Profile::serverSimulationTimerOffset);
	if (!hostTimer || hostTimer == timer || field<const void*>(clientMinecraft, Profile::minecraftTimerOffset) != timer ||
	    field<const void*>(session.serverMinecraft, Profile::minecraftTimerOffset) != hostTimer) return {};
	return {server, session.serverLevel, hostTimer, GetTickCount64() + scopeLifetime};
}

bool approveServerClock(const void* server, const void* timer) {
	AcquireSRWLockShared(&scopeLock);
	const auto scope = serverClock;
	ReleaseSRWLockShared(&scopeLock);
	if (!scope.timer || scope.timer != timer || scope.server != server || GetTickCount64() >= scope.expires ||
	    !hasNativeVtable(api.base, server, Profile::serverInstanceVtable) ||
	    field<const void*>(server, Profile::serverSimulationTimerOffset) != timer) return false;
	const auto* minecraft = field<const void*>(server, Profile::serverMinecraftOffset);
	return Native::minecraftLevel(api.base, minecraft) == scope.level && field<const void*>(minecraft, Profile::minecraftTimerOffset) == timer;
}

void __cdecl adjustTimerTicks(const void* timer, float* ticks, const void* caller, const void* updateReceiver, const void* server) noexcept {
	const int rate = requestedRate.load(std::memory_order_relaxed);
	if (!rate || !scaleReady.load(std::memory_order_acquire) || stopped.load(std::memory_order_acquire) || !timer) return;
	const bool host = caller == api.base + Profile::serverSimulationTimerReturn;
	if (caller == api.base + Profile::clientSimulationTimerReturn) {
		const auto scope = matchingServerClock(updateReceiver, timer);
		AcquireSRWLockExclusive(&scopeLock);
		if (rate == requestedRate.load(std::memory_order_relaxed)) serverClock = scope;
		ReleaseSRWLockExclusive(&scopeLock);
		if (!scope.timer) return;
	} else if (!host || !approveServerClock(server, timer)) {
		return;
	}
	if (stopped.load(std::memory_order_acquire) || rate != requestedRate.load(std::memory_order_relaxed)) return;
	const float adjusted = scaledTickInput(*ticks, field<float>(timer, Profile::timerRateOffset), rate);
	if (std::isfinite(adjusted) && adjusted != *ticks) {
		*ticks = adjusted;
		auto& seen = host ? sawServerClock : sawClientClock;
		if (!seen.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Timer: applied %d TPS to the local %s simulation clock.", rate, host ? "server" : "client");
	}
}

float __fastcall onOverworldTime(const void* dimension, void*, int tick, float partialTick) {
	const float day = requestedDay.load(std::memory_order_relaxed);
	if (day >= 0.f && dayReady.load(std::memory_order_acquire) && !stopped.load(std::memory_order_acquire)) {
		AcquireSRWLockShared(&scopeLock);
		const auto scope = clientDay;
		ReleaseSRWLockShared(&scopeLock);
		if (scope.dimension && scope.dimension == dimension && GetTickCount64() < scope.expires &&
		    hasNativeVtable(api.base, dimension, Profile::overworldDimensionVtable) &&
		    field<const void*>(dimension, Profile::dimensionLevelOffset) == scope.level) {
			if (!sawDay.exchange(true, std::memory_order_relaxed))
				Diagnostics::write("TimeChanger: applied the local Overworld daylight value.");
			return day;
		}
	}
	return api.originalDay(dimension, tick, partialTick);
}

void* continueTimer = nullptr;
enum { timerCallerEsi = Profile::timerCallerEsiOffset, savedXmm1 = 176 };

// The native frame holds Timer in ESI and has already restored the caller's
// EDI (the game update subobject). Edit XMM1 before the stock addition.
__declspec(naked) void timerTickDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [esp + savedXmm1]
		push dword ptr [ebp - timerCallerEsi]
		push edi
		push dword ptr [ebp + 4]
		push eax
		push esi
		call adjustTimerTicks
		add esp, 20
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueTimer]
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
	if (status != MH_OK) Diagnostics::write("Local time: hook at RVA 0x%08X unavailable: %s.", signature.rva, MH_StatusToString(status));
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
	if (!Native::matchesVirtual(base, clientInstanceVtable, clientLevelSlot, getClientLevel) ||
	    !checked({getMinecraftLevel, serverLevelOwner})) return {};
	api.base = base;
	bool scale = false;
	if (Native::matchesVirtual(base, gameFrameVtable, gameFrameSlot, gameFrameOwner) &&
	    checked({gameFrameCall, primaryClientCall, getPrimaryClient, clientTimerCalls, serverFrameOwner, serverTimerCalls, minecraftTimerStore,
	             getMinecraftTimer, advanceTimer, timerRestoreCaller, timerTickInput, timerTickRemainder})) {
		api.primaryClient = reinterpret_cast<decltype(api.primaryClient)>(base + getPrimaryClient.rva);
		scale = hook(timerTickRemainder, &timerTickDetour, continueTimer);
	}
	const bool day = checked({getActorRegion, regionDimensionLoad, dimensionLevelLoad}) &&
	    Native::matchesVirtual(base, overworldDimensionVtable, overworldTimeSlot, overworldTime) &&
	    hook(overworldTime, &onOverworldTime, api.originalDay);
	scaleReady.store(scale, std::memory_order_release);
	dayReady.store(day, std::memory_order_release);
	return {scale, day};
}

void configure(const LocalViewSettings& local, const VisualSettings& visual) noexcept {
	if (stopped.load(std::memory_order_acquire)) return;
	const int rate = localTickRate(local, scaleReady.load(std::memory_order_acquire));
	if (requestedRate.load(std::memory_order_relaxed) != rate) {
		AcquireSRWLockExclusive(&scopeLock);
		serverClock = {};
		requestedRate.store(rate, std::memory_order_relaxed);
		ReleaseSRWLockExclusive(&scopeLock);
	}
	const float day = dayReady.load(std::memory_order_acquire) && visual.timeChanger && std::isfinite(visual.dayFraction) ?
	    std::clamp(visual.dayFraction, .1f, 1.f) : -1.f;
	if (requestedDay.exchange(day, std::memory_order_relaxed) >= 0.f && day < 0.f) {
		AcquireSRWLockExclusive(&scopeLock);
		clientDay = {};
		ReleaseSRWLockExclusive(&scopeLock);
	}
}

void updateClient(const void* client) {
	if (requestedDay.load(std::memory_order_relaxed) < 0.f || stopped.load(std::memory_order_acquire)) return;
	DayScope scope;
	const auto session = localSession(client);
	if (session) {
		const auto* region = Native::actorRegion(api.base, session.world.player);
		const auto* dimension = Native::regionDimension(api.base, region);
		if (hasNativeVtable(api.base, dimension, Profile::overworldDimensionVtable) &&
		    field<const void*>(dimension, Profile::dimensionLevelOffset) == session.clientLevel)
			scope = {dimension, session.clientLevel, GetTickCount64() + scopeLifetime};
	}
	AcquireSRWLockExclusive(&scopeLock);
	if (requestedDay.load(std::memory_order_relaxed) >= 0.f) clientDay = scope;
	ReleaseSRWLockExclusive(&scopeLock);
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

}  // namespace Horion::McChinaDev::NativeTime
