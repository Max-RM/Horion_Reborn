#include "NativeBuildReach.h"

#include "NativeGame.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"

#include <atomic>
#include <intrin.h>
#include <utility>

namespace Horion::McChinaDev::NativeBuildReach {
namespace {

using namespace Win32;

using Pick = int(__thiscall*)(void*, float);

struct ReachApi {
	const std::uint8_t* base = nullptr;
	Pick pick = nullptr;
	RegionClip clip = nullptr;
	bool(__thiscall* mouseGrabbed)(const void*) = nullptr;
	PickObserver observePick = nullptr;
} api;

std::atomic<bool> ready{false}, stopped{false};
bool pickInstalled = false, clipInstalled = false;
std::atomic<float> requestedReach{0.f};
std::atomic<bool> sawCursor{false}, sawPlace{false}, sawBreak{false};

struct LocalReachContext {
	Native::LocalWorld owner;
	const void* clientLevel = nullptr;
	const void* clientRegion = nullptr;
	BlockActionActor host;
	explicit operator bool() const { return clientLevel && host.level; }
};

struct HostReach {
	const void* client = nullptr;
	LocalReachContext context;
	ULONGLONG until = 0;
};

SRWLOCK hostLock = SRWLOCK_INIT;
HostReach hostReach;

struct Ray {
	Position start, end;
	int steps;
	bool liquids, solidOnly, option1, option2, option3;
};

struct PickFrame {
	const void* client;
	LocalReachContext context;
	float distance;
	std::optional<CursorRay> cursor;
	std::optional<Ray> solid, liquid;
};

thread_local PickFrame* currentPick = nullptr;
struct PickScope {
	explicit PickScope(PickFrame* frame) : previous(std::exchange(currentPick, frame)) {}
	~PickScope() { currentPick = previous; }
	PickFrame* previous;
};

LocalReachContext localContext(const void* client) {
	const auto owner = Native::localWorld(api.base, client);
	if (!owner) return {};
	const auto* level = Native::clientLevel(api.base, client);
	if (!Native::isClientLevel(api.base, level)) return {};
	const auto* region = Native::actorRegion(api.base, owner.player);
	const auto* dimension = Native::regionDimension(api.base, region);
	if (!dimension || field<const void*>(dimension, Profile::dimensionLevelOffset) != level) return {};
	const auto* server = Native::minecraftLevel(api.base, field<const void*>(owner.server, Profile::serverMinecraftOffset));
	const auto id = field<std::uint64_t>(owner.player, Profile::actorUniqueIdOffset);
	if (!hasNativeVtable(api.base, server, Profile::serverLevelVtable) || !id || id == UINT64_MAX) return {};
	return {owner, level, region, {server, id, field<int>(dimension, Profile::dimensionIdOffset)}};
}

bool validBlock(const BlockPosition& pos) noexcept {
	constexpr int edge = 29999999;
	return pos[0] >= -edge && pos[0] <= edge && pos[1] >= 0 && pos[1] <= 255 && pos[2] >= -edge && pos[2] <= edge;
}

bool missed(const void* hit) noexcept {
	const auto kind = field<int>(hit, Profile::hitTypeOffset);
	return kind == 2 || kind == 3;
}

bool solidHit(const void* hit) noexcept {
	return field<int>(hit, Profile::hitTypeOffset) == 0 && field<std::uint8_t>(hit, Profile::hitFaceOffset) < 6 &&
	       validBlock(field<BlockPosition>(hit, Profile::hitBlockOffset));
}

bool liquidHit(const void* hit) noexcept {
	return field<std::uint8_t>(hit, Profile::hitLiquidFlagOffset) != 0 && field<std::uint8_t>(hit, Profile::hitLiquidFaceOffset) < 6 &&
	       validBlock(field<BlockPosition>(hit, Profile::hitLiquidBlockOffset));
}

bool extendMissedRay(void* hit, const void* region, const Ray& ray, float distance) {
	const auto end = extendBlockRay(ray.start, ray.end, distance);
	if (!end) return false;
	// The native budget counts crossed cells, not the length of the ray.
	const double cells = std::abs(double(end->x) - ray.start.x) + std::abs(double(end->y) - ray.start.y) + std::abs(double(end->z) - ray.start.z);
	const int budget = std::max(ray.steps, static_cast<int>(std::ceil(cells)) + 2);
	alignas(4) std::array<std::uint8_t, Profile::hitResultSize> extended{};
	if (api.clip(region, extended.data(), &ray.start, &*end, ray.liquids, ray.solidOnly, budget, ray.option1, ray.option2, ray.option3) != extended.data())
		return false;
	if (!solidHit(extended.data()) && !(ray.liquids && missed(extended.data()) && liquidHit(extended.data()))) return false;
	if (stopped.load(std::memory_order_acquire) || distance != requestedReach.load(std::memory_order_relaxed)) return false;
	std::memcpy(hit, extended.data(), extended.size());
	return true;
}

int __fastcall onPick(void* scene, void*, float partialTick) {
	if (stopped.load(std::memory_order_acquire) || _ReturnAddress() != api.base + Profile::playScreenPickReturn ||
	    !hasNativeVtable(api.base, scene, Profile::playScreenVtable)) {
		const PickScope scope(nullptr);
		return api.pick(scene, partialTick);
	}
	auto* client = field<void*>(scene, Profile::playScreenClientOffset);
	const auto distance = requestedReach.load(std::memory_order_relaxed);
	auto context = ready.load(std::memory_order_acquire) && distance > 0.f ? localContext(client) : LocalReachContext{};
	if (context && !api.mouseGrabbed(client)) context = {};
	PickFrame frame{client, context, distance};
	int result;
	{
		const PickScope scope(&frame);
		result = api.pick(scene, partialTick);
	}
	if (api.observePick) api.observePick(client, frame.cursor ? &*frame.cursor : nullptr);
	return result;
}

void* __fastcall onClip(const void* region, void*, void* hit, const Position* start, const Position* end,
		bool liquids, bool solidOnly, int steps, bool option1, bool option2, bool option3) {
	const auto* caller = _ReturnAddress();
	auto* result = api.clip(region, hit, start, end, liquids, solidOnly, steps, option1, option2, option3);
	auto* frame = currentPick;
	if (!frame || !hit || result != hit || !start || !end || steps <= 0) return result;
	if (caller == api.base + Profile::solidCursorReturn && !liquids) {
		frame->cursor = CursorRay{region, *start, *end};
		if (region == frame->context.clientRegion && missed(hit)) frame->solid = Ray{*start, *end, steps, liquids, solidOnly, option1, option2, option3};
	} else if (region == frame->context.clientRegion && caller == api.base + Profile::liquidCursorReturn && liquids && missed(hit) && !liquidHit(hit)) {
		frame->liquid = Ray{*start, *end, steps, liquids, solidOnly, option1, option2, option3};
	}
	return result;
}

void __cdecl finishPick(void* level, const void* actor, float* limit) noexcept {
	const auto* frame = currentPick;
	if (!frame || !frame->context || !frame->cursor || frame->cursor->region != frame->context.clientRegion ||
	    level != frame->context.clientLevel || actor != frame->context.owner.player ||
	    stopped.load(std::memory_order_acquire) || frame->distance != requestedReach.load(std::memory_order_relaxed)) return;

	AcquireSRWLockExclusive(&hostLock);
	if (!stopped.load(std::memory_order_relaxed) && frame->distance == requestedReach.load(std::memory_order_relaxed))
		hostReach = {frame->client, frame->context, GetTickCount64() + 1000};
	ReleaseSRWLockExclusive(&hostLock);

	auto* solid = static_cast<std::uint8_t*>(level) + Profile::levelSolidHitOffset;
	if (!frame->solid || !missed(solid)) return;
	const auto cap = blockCursorLimit(*limit, frame->distance, true);
	if (cap <= *limit) return;
	try {
		// The game already picked entities and chose the nearest native hit.
		// Fill only a miss, then let its original distance and direction tests run.
		const bool extended = extendMissedRay(solid, frame->context.clientRegion, *frame->solid, cap);
		if (extended) {
			*limit = cap;
			if (!sawCursor.exchange(true, std::memory_order_relaxed))
				Diagnostics::write("Build Reach: a distant local block reached the native cursor check (%.1f blocks).", double(cap));
		}
		auto* liquid = static_cast<std::uint8_t*>(level) + Profile::levelLiquidHitOffset;
		if (frame->liquid && missed(liquid) && !liquidHit(liquid))
			extendMissedRay(liquid, frame->context.clientRegion, *frame->liquid, cap);
	} catch (...) {
		// Keep the exception inside the C++ frame; the game resumes at the check.
	}
}

void __cdecl adjustActionLimit(const void* player, const void* use, float* limit, float distance) noexcept {
	if (!ready.load(std::memory_order_acquire) || stopped.load(std::memory_order_acquire) || requestedReach.load(std::memory_order_relaxed) <= 0.f ||
	    !std::isfinite(distance) || distance < 0.f || !hasNativeVtable(api.base, player, Profile::serverPlayerVtable) ||
	    !hasNativeVtable(api.base, use, Profile::blockUseVtable)) return;
	const auto kind = field<int>(use, Profile::blockUseKindOffset);
	if (!isBlockAction(kind) || !validBlock(field<BlockPosition>(use, Profile::blockUsePositionOffset))) return;
	const auto* dimension = Native::regionDimension(api.base, Native::actorRegion(api.base, player));
	if (!dimension) return;
	const BlockActionActor actor{field<const void*>(dimension, Profile::dimensionLevelOffset), field<std::uint64_t>(player, Profile::actorUniqueIdOffset),
	                             field<int>(dimension, Profile::dimensionIdOffset)};

	const float stock = *limit;
	AcquireSRWLockShared(&hostLock);
	if (!stopped.load(std::memory_order_relaxed) && GetTickCount64() < hostReach.until && isLocalBlockActor(hostReach.context.host, actor))
		*limit = blockActionLimit(stock, requestedReach.load(std::memory_order_relaxed), true, kind);
	ReleaseSRWLockShared(&hostLock);
	if (distance > stock && distance <= *limit) {
		auto& seen = kind == int(BlockActionKind::Destroy) ? sawBreak : sawPlace;
		if (!seen.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Build Reach: local %s reached the extended block check (%.1f -> %.1f, distance %.1f).",
			                   kind == int(BlockActionKind::Destroy) ? "break" : "placement/use", double(stock), double(*limit), double(distance));
	}
}

void* continuePick = nullptr;
void* continueAction = nullptr;
enum { pickLevelSlot = Profile::pickLevelFrameOffset, pickActorSlot = Profile::pickActorFrameOffset,
       pickLimitSlot = Profile::pickLimitFrameOffset, actionLimitSlot = Profile::blockUseLimitFrameOffset,
       xmm0Slot = 160 };

// These are mid-function sites. Keep the live integer, flags and FP/SIMD
// state intact; only the native hit/range locals may change.
__declspec(naked) void finalPickDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [ebp - pickLimitSlot]
		push eax
		push dword ptr [ebp - pickActorSlot]
		push dword ptr [ebp - pickLevelSlot]
		call finishPick
		add esp, 12
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continuePick]
	}
}

__declspec(naked) void actionLimitDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		push dword ptr [esp + xmm0Slot]
		lea eax, [ebp - actionLimitSlot]
		push eax
		push edi
		push ebx
		call adjustActionLimit
		add esp, 16
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueAction]
	}
}

template <typename Detour, typename Original>
bool hook(const Profile::Signature& witness, Detour detour, Original& original) {
	auto* target = const_cast<std::uint8_t*>(api.base + witness.rva);
	void* trampoline = nullptr;
	auto status = HookLifetime::create(target, reinterpret_cast<void*>(detour), &trampoline);
	if (status == MH_OK) {
		original = reinterpret_cast<Original>(trampoline);
		status = MH_EnableHook(target);
	}
	if (status != MH_OK) Diagnostics::write("Build Reach: hook at RVA 0x%08X unavailable: %s.", witness.rva, MH_StatusToString(status));
	return status == MH_OK;
}

}  // namespace

bool install(const std::uint8_t* base, PickObserver observer) {
	using namespace Profile;
	if (!Native::matches(base, playScreenPick) || !Native::matches(base, playScreenPickCall) ||
	    !Native::matchesVirtual(base, playScreenVtable, playScreenRenderSlot, playScreenRenderPrep)) return false;
	api.base = base;
	api.observePick = observer;
	pickInstalled = hook(playScreenPick, &onPick, api.pick);
	if (!pickInstalled) return false;
	clipInstalled = Native::matches(base, regionClip) && Native::matches(base, solidCursorRay) && hook(regionClip, &onClip, api.clip);
	if (!clipInstalled) return false;
	for (const auto& witness : {getMinecraftLevel, getActorRegion, regionDimensionLoad, dimensionLevelLoad, getDimensionId, getSolidHit, getLiquidHit,
	                            playScreenPickActorStore, liquidCursorRay,
	                            finalPickStage, finalPickLimit, clearSolidHit, serverLevelOwner, actorUniqueIdAccess, blockUseStockRange,
	                            blockUseRangeInput, blockUseCompare})
		if (!Native::matches(base, witness)) return false;
	if (!Native::matchesVirtual(base, clientInstanceVtable, clientLevelSlot, getClientLevel) ||
	    !Native::matchesVirtual(base, clientInstanceVtable, isMouseGrabbedSlot, isMouseGrabbed) ||
	    !Native::matchesVirtual(base, blockUseVtable, blockUseValidateSlot, blockUseValidation)) return false;
	api.mouseGrabbed = reinterpret_cast<decltype(api.mouseGrabbed)>(base + isMouseGrabbed.rva);
	const bool installed = hook(finalPickStage, &finalPickDetour, continuePick) && hook(blockUseCompare, &actionLimitDetour, continueAction);
	ready.store(installed, std::memory_order_release);
	return installed;
}

bool pickingAvailable() { return pickInstalled; }
RegionClip originalClip() { return clipInstalled ? api.clip : nullptr; }

void configure(const LocalViewSettings& settings) noexcept {
	const float distance = localBlockReach(settings, true);
	if (distance == requestedReach.load(std::memory_order_relaxed)) return;
	AcquireSRWLockExclusive(&hostLock);
	requestedReach.store(distance, std::memory_order_relaxed);
	hostReach = {};
	ReleaseSRWLockExclusive(&hostLock);
}

bool local(const void* client) {
	return ready.load(std::memory_order_acquire) && !stopped.load(std::memory_order_acquire) && bool(localContext(client));
}

void updateClient(const void* client) {
	if (!ready.load(std::memory_order_acquire) || requestedReach.load(std::memory_order_relaxed) <= 0.f) return;
	AcquireSRWLockShared(&hostLock);
	const auto active = hostReach;
	ReleaseSRWLockShared(&hostLock);
	if (active.client != client) return;
	const auto context = localContext(client);
	if (context && context.owner == active.context.owner && context.clientLevel == active.context.clientLevel &&
	    isLocalBlockActor(active.context.host, context.host) && api.mouseGrabbed(client)) return;
	AcquireSRWLockExclusive(&hostLock);
	if (hostReach.client == client && hostReach.until == active.until) hostReach = {};
	ReleaseSRWLockExclusive(&hostLock);
}

void stop() noexcept { stopped.store(true, std::memory_order_release); }

}  // namespace Horion::McChinaDev::NativeBuildReach
