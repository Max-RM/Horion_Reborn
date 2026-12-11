#include "NativeModManager.h"

#include "Construction.h"
#include "Diagnostics.h"
#include "HookLifetime.h"
#include "NativeTypes.h"

#include <Windows.h>
#include <atomic>

namespace Horion::Win32::NativeModManager {
namespace {

enum Site {
	Fill, TickingArea, Piston, PistonPlan, PistonProgress, MovingOffset, LiquidSpread, Nether,
	MaxPlayers, SpongeDepth1, SpongeDepth2, SpongeDepth3, SpongeCount, Count
};
const std::uint8_t* base = nullptr;
void* continuation[Count]{};
std::atomic<std::uint32_t> bound{0}, requested{0};
std::atomic<bool> stopping{false};
struct Scope {
	const void* server = nullptr;
	const void* client = nullptr;
	int dimension = 0;
	ULONGLONG expires = 0;
} scope;
SRWLOCK scopeLock = SRWLOCK_INIT;

const void* afterNether = nullptr;
const void* afterPistonProgress = nullptr;
const void* afterMovingOffset = nullptr;
const float endOfTick = 1.0f;
struct FillAllowance { ConstructionArea bounds{}; ULONGLONG expires = 0; };
std::array<FillAllowance, 256> builderFills{};
std::size_t nextFill = 0;
std::array<char, 48> builderArea{};
std::size_t areaLength = 0;
ULONGLONG areaExpires = 0;

struct Frame {
	std::uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, flags;
	Site site;
};
static_assert(offsetof(Frame, site) == 36);

Scope liveScope() {
	AcquireSRWLockShared(&scopeLock);
	const auto snapshot = scope;
	ReleaseSRWLockShared(&scopeLock);
	return GetTickCount64() < snapshot.expires ? snapshot : Scope{};
}

bool matchesLevel(const void* level, bool serverOnly) {
	if (!level) return false;
	const auto snapshot = liveScope();
	return snapshot.server && (level == snapshot.server || (!serverOnly && level == snapshot.client));
}

bool supported(GameMod option) {
	return !stopping.load(std::memory_order_acquire) && (bound.load(std::memory_order_acquire) & gameModBit(option));
}

bool configured(GameMod option) { return (requested.load(std::memory_order_relaxed) & gameModBit(option)) != 0; }
bool active(GameMod option) { return supported(option) && configured(option); }

const void* commandLevel(const void* origin) {
	for (int depth = 0; depth < 3 && hasNativeVtable(base, origin, Game::modVirtualOriginTable); ++depth)
		origin = field<const void*>(origin, 0x24);
	if (hasNativeVtable(base, origin, Game::modPlayerOriginTable)) return field<const void*>(origin, 0x20);
	if (hasNativeVtable(base, origin, Game::modServerOriginTable)) return field<const void*>(origin, 0x18);
	return nullptr;
}

const void* dimensionLevel(const void* dimension) {
	return dimension ? field<const void*>(dimension, Game::dimensionLevelOffset) : nullptr;
}

bool regionWorld(const void* region, bool serverOnly) {
	return hasNativeVtable(base, region, Game::blockSourceVtable) &&
	       matchesLevel(dimensionLevel(field<const void*>(region, Game::modBlockSourceDimension)), serverOnly);
}

bool maxPlayersOwner(const void* args, const void* handler) {
	if (field<const void*>(args, 4) != base + Game::modMaxPlayersCall.rva + 5 ||
	    !hasNativeVtable(base, handler, Game::modNetworkHandlerTable)) return false;
	const auto* callerFrame = field<const void*>(args, 0);
	return matchesLevel(commandLevel(field<const void*>(callerFrame, 8)), true);
}

bool validFillVolume(const ConstructionArea& bounds, std::uint32_t volume) {
	const auto& [lo, hi] = bounds;
	std::uint64_t cells = 1;
	for (unsigned i = 0; i < 3; ++i) {
		const auto length = std::int64_t(hi[i]) - lo[i] + 1;
		if (lo[i] < -29999999 || hi[i] > 29999999 || length <= 0) return false;
		const auto extent = static_cast<std::uint64_t>(length);
		if (extent > INT32_MAX / cells) return false;
		cells *= extent;
	}
	return cells == volume;
}

bool takeFillAllowance(const void* level, const ConstructionArea& bounds) {
	const auto now = GetTickCount64();
	bool granted = false;
	AcquireSRWLockExclusive(&scopeLock);
	if (scope.server == level && now < scope.expires) {
		for (auto& allowance : builderFills) {
			if (now < allowance.expires && allowance.bounds == bounds) {
				allowance.expires = 0;
				granted = true;
				break;
			}
		}
	}
	ReleaseSRWLockExclusive(&scopeLock);
	return granted;
}

bool takeAreaAllowance(const void* level, const GameString* name) {
	if (!name || name->length == 0 || name->length >= builderArea.size() || name->length > name->capacity) return false;
	const auto* text = name->capacity < 16 ? name->inlineText : name->heapText;
	const auto now = GetTickCount64();
	AcquireSRWLockExclusive(&scopeLock);
	const bool granted = text && scope.server == level && now < scope.expires && now < areaExpires &&
	                     name->length == areaLength && std::memcmp(text, builderArea.data(), areaLength) == 0;
	if (granted) areaExpires = 0;
	ReleaseSRWLockExclusive(&scopeLock);
	return granted;
}

__declspec(naked) void tallNether() {
	__asm {
		push 0x100
		jmp dword ptr [afterNether]
	}
}

__declspec(naked) void snapPistonProgress() {
	__asm {
		movss xmm1, dword ptr [endOfTick]
		jmp dword ptr [afterPistonProgress]
	}
}

__declspec(naked) void skipMovingOffset() {
	__asm {
		lea esp, [esp + 8]
		jmp dword ptr [afterMovingOffset]
	}
}

const void* __cdecl choose(Frame* frame) noexcept {
	const auto* args = reinterpret_cast<const void*>(frame->ebp);
	switch (frame->site) {
	case Fill: {
		const auto* locals = static_cast<const std::uint8_t*>(args);
		const auto volume = frame->ecx;
		if (volume <= 32768 || !supported(GameMod::Fill)) break;
		const ConstructionArea bounds{field<BlockPosition>(locals - 0xC8, 0), field<BlockPosition>(locals - 0x48, 0)};
		const auto* level = commandLevel(field<const void*>(args, 8));
		if (matchesLevel(level, true) && validFillVolume(bounds, volume) &&
		    (configured(GameMod::Fill) || takeFillAllowance(level, bounds))) return base + Game::modFillContinue.rva;
		break;
	}
	case TickingArea: {
		if (!supported(GameMod::TickingArea)) break;
		const auto* dimension = reinterpret_cast<const void*>(frame->edi);
		const auto* name = reinterpret_cast<const GameString*>(frame->esi);
		const auto* level = dimensionLevel(dimension);
		if (matchesLevel(level, true) && (configured(GameMod::TickingArea) || takeAreaAllowance(level, name)))
			return base + Game::modTickingContinue;
		break;
	}
	case Piston:
	case PistonPlan:
		if (frame->eax > 12 && active(GameMod::Piston) && regionWorld(field<const void*>(args, 8), false)) {
			if (frame->site == Piston) return base + Game::modPistonCheck.rva + 5;
			frame->eax = (frame->eax & ~0xffu) | 1u;
			return base + Game::modPistonPlanCheck.rva + 6;
		}
		break;
	case PistonProgress: {
		const auto* locals = static_cast<const std::uint8_t*>(args);
		if (active(GameMod::PistonOptimization) &&
		    hasNativeVtable(base, field<const void*>(locals - 0x44, 0), Game::modPistonActorVtable) &&
		    regionWorld(field<const void*>(locals - 0x14, 0), false))
			return reinterpret_cast<const void*>(&snapPistonProgress);
		break;
	}
	case MovingOffset: {
		const auto* locals = static_cast<const std::uint8_t*>(args);
		auto* output = reinterpret_cast<Position*>(frame->eax);
		if (active(GameMod::PistonOptimization) && output == reinterpret_cast<const Position*>(locals - 0x58) &&
		    hasNativeVtable(base, reinterpret_cast<const void*>(frame->ecx), Game::modMovingActorVtable) &&
		    regionWorld(reinterpret_cast<const void*>(frame->edi), false)) {
			*output = {};
			return reinterpret_cast<const void*>(&skipMovingOffset);
		}
		break;
	}
	case LiquidSpread: {
		// The native spread check has already accepted the target. Depth zero selects a source state.
		const auto* locals = static_cast<const std::uint8_t*>(args);
		if (active(GameMod::InfiniteWater) && regionWorld(reinterpret_cast<const void*>(frame->edi), true) &&
		    hasNativeVtable(base, field<const void*>(locals - 4, 0), Game::modLiquidVtable)) {
			constexpr int sourceDepth = 0;
			std::memcpy(reinterpret_cast<void*>(frame->ebp + 0x10), &sourceDepth, sizeof(sourceDepth));
		}
		break;
	}
	case Nether: {
		const auto* level = field<const void*>(args, 8);
		if (active(GameMod::Nether) && (matchesLevel(level, false) || hasNativeVtable(base, level, Game::serverLevelVtable)))
			return reinterpret_cast<const void*>(&tallNether);
		break;
	}
	case MaxPlayers: {
		constexpr int limit = 30;
		if (static_cast<int>(frame->ecx) > limit && active(GameMod::MaxPlayers) &&
		    maxPlayersOwner(args, reinterpret_cast<const void*>(frame->edi))) return base + Game::modMaxPlayersContinue;
		break;
	}
	case SpongeDepth1:
	case SpongeDepth2:
	case SpongeDepth3:
	case SpongeCount: {
		const auto* region = reinterpret_cast<const void*>(frame->edi);
		if (!active(GameMod::Sponges) || !regionWorld(region, true)) break;
		constexpr std::uint32_t first = Game::modSpongeDepth1.rva + 9;
		constexpr std::uint32_t second = Game::modSpongeDepth2.rva + 5;
		constexpr std::uint32_t third = Game::modSpongeDepth3.rva + 5;
		constexpr std::uint32_t count = Game::modSpongeCount.rva + 5;
		constexpr std::array exits{first, second, third, count};
		return base + exits[frame->site - SpongeDepth1];
	}
	default: break;
	}
	return continuation[frame->site];
}

// Each entry puts its site number above the native stack. The adapter saves
// the live registers and replaces that word with the selected continuation.
__declspec(naked) void dispatch() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		push eax
		call choose
		add esp, 4
		mov edx, [esp + 512]
		mov [edx + 36], eax
		fxrstor [esp]
		mov esp, edx
		popad
		popfd
		lea esp, [esp + 4]
		jmp dword ptr [esp - 4]
	}
}

__declspec(naked) void onFill() { __asm push Fill __asm jmp dispatch }
__declspec(naked) void onTickingArea() { __asm push TickingArea __asm jmp dispatch }
__declspec(naked) void onPiston() { __asm push Piston __asm jmp dispatch }
__declspec(naked) void onPistonPlan() { __asm push PistonPlan __asm jmp dispatch }
__declspec(naked) void onPistonProgress() { __asm push PistonProgress __asm jmp dispatch }
__declspec(naked) void onMovingOffset() { __asm push MovingOffset __asm jmp dispatch }
__declspec(naked) void onLiquidSpread() { __asm push LiquidSpread __asm jmp dispatch }
__declspec(naked) void onNether() { __asm push Nether __asm jmp dispatch }
__declspec(naked) void onMaxPlayers() { __asm push MaxPlayers __asm jmp dispatch }
__declspec(naked) void onSpongeDepth1() { __asm push SpongeDepth1 __asm jmp dispatch }
__declspec(naked) void onSpongeDepth2() { __asm push SpongeDepth2 __asm jmp dispatch }
__declspec(naked) void onSpongeDepth3() { __asm push SpongeDepth3 __asm jmp dispatch }
__declspec(naked) void onSpongeCount() { __asm push SpongeCount __asm jmp dispatch }

const std::uint8_t* relativeTarget(const void* instruction) {
	return static_cast<const std::uint8_t*>(instruction) + 5 + field<std::int32_t>(instruction, 1);
}

}  // namespace

void install(const std::uint8_t* image, bool (*matches)(const std::uint8_t*, const Game::Signature&)) {
	using namespace Game;
	base = image;
	const auto verified = [&](std::initializer_list<Signature> set) {
		for (const auto& signature : set) if (!matches(base, signature)) return false;
		return true;
	};
	const auto hook = [&](Site site, Signature signature, void(*adapter)()) {
		auto* target = const_cast<std::uint8_t*>(base + signature.rva);
		auto status = HookLifetime::create(target, reinterpret_cast<void*>(adapter), &continuation[site]);
		if (status == MH_OK) status = MH_EnableHook(target);
		if (status != MH_OK) Diagnostics::write("ModManager: RVA %08X: %s.", signature.rva, MH_StatusToString(status));
		return status == MH_OK;
	};
	std::uint32_t mask = 0;
	const auto slot = [&](std::uint32_t table, unsigned index, std::uint32_t method) {
		return field<const void*>(base + table, index * sizeof(void*)) == base + method;
	};
	const auto originSlot = [&](std::uint32_t table, std::uint32_t getter, std::initializer_list<std::uint8_t> bytes) {
		return slot(table, 5, getter) && std::memcmp(base + getter, bytes.begin(), bytes.size()) == 0;
	};
	const bool origin = originSlot(modPlayerOriginTable, modPlayerOriginLevel, {0x8B, 0x41, 0x20, 0xC3}) &&
	                    originSlot(modServerOriginTable, modServerOriginLevel, {0x8B, 0x41, 0x18, 0xC3}) &&
	                    originSlot(modVirtualOriginTable, modVirtualOriginLevel, {0x8B, 0x49, 0x24, 0x8B, 0x01, 0xFF, 0x60, 0x14});
	if (origin && slot(modFillVtable, 1, modFillExecute) && verified({modFillFrame, modFillVolumeFrame, modFillCheck, modFillContinue}) &&
	    hook(Fill, modFillCheck, &onFill)) mask |= gameModBit(GameMod::Fill);
	if (verified({modTickingFrame, modTickingCheck}) && hook(TickingArea, modTickingCheck, &onTickingArea)) mask |= gameModBit(GameMod::TickingArea);
	const bool region = verified({modRegionDimension, dimensionLevelStore});
	if (region && verified({modPistonFrame, modPistonPlanFrame, modPistonArithmetic, modPistonCheck, modPistonPlanCheck}) &&
	    hook(Piston, modPistonCheck, &onPiston) && hook(PistonPlan, modPistonPlanCheck, &onPistonPlan)) mask |= gameModBit(GameMod::Piston);
	afterPistonProgress = base + modPistonRenderProgress.rva + 8;
	afterMovingOffset = base + modMovingRenderOffsetCall.rva + 5;
	if (region && slot(modPistonRendererVtable, 2, modPistonRenderer) && slot(modMovingRendererVtable, 2, modMovingRenderer) &&
	    verified({modPistonRenderFrame, modPistonProgressInputs, modPistonRenderProgress, modMovingRenderFrame,
	              modMovingRenderOffsetArgs, modMovingRenderOffsetCall, modMovingOffsetReturn}) &&
	    relativeTarget(base + modMovingRenderOffsetCall.rva) == base + modMovingOffset &&
	    hook(PistonProgress, modPistonRenderProgress, &onPistonProgress) && hook(MovingOffset, modMovingRenderOffsetCall, &onMovingOffset))
		mask |= gameModBit(GameMod::PistonOptimization);
	if (region && slot(modLiquidVtable, 1, modLiquidTick) && verified({modLiquidSpreadFrame, modLiquidSpreadCall, modLiquidSpreadDepth}) &&
	    relativeTarget(base + modLiquidSpreadCall.rva + 0xB) == base + modLiquidSpreadDepth.rva && hook(LiquidSpread, modLiquidSpreadCall, &onLiquidSpread))
		mask |= gameModBit(GameMod::InfiniteWater);
	afterNether = base + modNetherHeight.rva + 5;
	if (verified({modNetherHeight, dimensionLevelStore}) && hook(Nether, modNetherHeight, &onNether)) mask |= gameModBit(GameMod::Nether);
	if (origin && slot(modMaxPlayersTable, 1, modMaxPlayersExecute) && verified({modMaxPlayersCall, modMaxPlayersCheck}) &&
	    relativeTarget(base + modMaxPlayersCall.rva) == base + modMaxPlayersSetter &&
	    hook(MaxPlayers, modMaxPlayersCheck, &onMaxPlayers)) mask |= gameModBit(GameMod::MaxPlayers);
	if (region && verified({modSpongeFrame, modSpongeDepth1, modSpongeDepth2, modSpongeDepth3, modSpongeCount}) &&
	    hook(SpongeDepth1, modSpongeDepth1, &onSpongeDepth1) && hook(SpongeDepth2, modSpongeDepth2, &onSpongeDepth2) &&
	    hook(SpongeDepth3, modSpongeDepth3, &onSpongeDepth3) && hook(SpongeCount, modSpongeCount, &onSpongeCount)) mask |= gameModBit(GameMod::Sponges);
	bound.store(mask, std::memory_order_release);
	Diagnostics::write("ModManager: local bindings 0x%X.", mask);
}

ModManagerFeatures available() { return {bound.load(std::memory_order_acquire)}; }
void configure(const ModManagerSettings& settings) { requested.store(settings.mask(), std::memory_order_release); }

void track(const BuildContext& world, const void* host) {
	AcquireSRWLockExclusive(&scopeLock);
	if (scope.server != host || scope.client != world.level || scope.dimension != world.dimension) {
		builderFills = {};
		areaExpires = 0;
	}
	scope = host ? Scope{host, world.level, world.dimension, GetTickCount64() + 2000} : Scope{};
	ReleaseSRWLockExclusive(&scopeLock);
}

void allowBuilderCommand(std::string_view command, std::string_view addedArea) noexcept {
	const auto timeout = GetTickCount64() + 12000;
	if (!addedArea.empty() && addedArea.size() < builderArea.size() && supported(GameMod::TickingArea)) {
		AcquireSRWLockExclusive(&scopeLock);
		std::memcpy(builderArea.data(), addedArea.data(), addedArea.size());
		areaLength = addedArea.size();
		areaExpires = timeout;
		ReleaseSRWLockExclusive(&scopeLock);
	} else if (command.substr(0, 6) == "/fill " && supported(GameMod::Fill)) {
		if (const auto bounds = constructionCommandBounds(command)) {
			const auto& [lo, hi] = *bounds;
			const auto volume = std::int64_t(hi[0] - lo[0] + 1) * (hi[1] - lo[1] + 1) * (hi[2] - lo[2] + 1);
			if (volume <= 32768) return;
			AcquireSRWLockExclusive(&scopeLock);
			builderFills[nextFill++ % builderFills.size()] = {*bounds, timeout};
			ReleaseSRWLockExclusive(&scopeLock);
		}
	}
}

void stop() noexcept { stopping.store(true, std::memory_order_release); }

}  // namespace Horion::Win32::NativeModManager
