#include "BuildCommands.h"
#include "Clipboard.h"
#include "ClickGui.h"
#include "CursorLimitBridge.h"
#include "Diagnostics.h"
#include "GameProfile.h"
#include "HookLifetime.h"
#include "Settings.h"
#include "SchematicImport.h"
#include "NativeModManager.h"
#include "NativeAbi.h"
#include "Hud.h"
#include "ItemNbt.h"
#include "ItemSnbt.h"
#include "LocalView.h"
#include "NativeAbi.h"
#include "NativeMovement.h"
#include "NativeCombat.h"
#include "NativeMisc.h"
#include "NativePlayerTools.h"
#include "NativeVisual.h"
#include "NativeWorldTools.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

#if !defined(_M_IX86)
#error This game profile requires the MSVC x86 ABI.
#endif

namespace Horion::Win32 {
namespace {

static_assert(sizeof(Position) == 12);

using ChatMethod = std::uint8_t(__thiscall*)(void*, const GameString*);
using DisplayMessage = void(__thiscall*)(void*, const GameString*);
using AssignString = GameString*(__thiscall*)(GameString*, const char*, std::uint32_t);
using DestroyString = void(__thiscall*)(GameString*);
using GetLevel = const void*(__thiscall*)(const void*);

struct GameApi {
	const std::uint8_t* base = nullptr;
	ChatMethod originalChat = nullptr;
	ChatMethod submitCommand = nullptr;
	DisplayMessage displayMessage = nullptr;
	AssignString assign = nullptr;
	DestroyString destroy = nullptr;
	GetLevel getLevel = nullptr;
};

GameApi api;
std::mutex commandsMutex;
BuildCommands commands;
ConstructionTerrain constructionTerrain;
std::atomic<bool> constructionProbeReady{false};
std::atomic<bool> stopping{false};
HANDLE stopSignal = nullptr, clientStopped = nullptr;
std::atomic<HMODULE> startupReference{nullptr};

bool isStopping() { return stopping.load(std::memory_order_acquire); }

class OwnedGameString {
public:
	OwnedGameString() = default;
	OwnedGameString(const OwnedGameString&) = delete;
	OwnedGameString& operator=(const OwnedGameString&) = delete;
	~OwnedGameString() { api.destroy(&value); }

	const GameString* assign(std::string_view text) {
		api.assign(&value, text.data(), static_cast<std::uint32_t>(text.size()));
		return &value;
	}

private:
	GameString value{{}, 0, 15};
};

bool hasVtable(const void* object, std::uint32_t tableRva) {
	return object && field<const void*>(object, 0) == api.base + tableRva;
}

enum Trace : std::uint32_t {
	TraceGameInterface = 1 << 0,
	TraceGameOwner = 1 << 1,
	TraceNoServer = 1 << 2,
	TraceNoPlayer = 1 << 3,
	TraceLocalWorld = 1 << 4,
	TraceRender = 1 << 5,
	TraceRenderContext = 1 << 6,
	TraceRenderScene = 1 << 7,
	TraceRenderClient = 1 << 8,
	TraceFont = 1 << 9,
	TraceViewport = 1 << 10,
	TraceHud = 1 << 11,
	TraceHudReady = 1 << 12,
	TraceKey = 1 << 13,
	TraceInsert = 1 << 14,
	TraceUpdate = 1 << 15,
	TraceDrawn = 1 << 16,
	TraceMouse = 1 << 17,
	TraceSender = 1 << 18,
	TraceChat = 1 << 19,
	TraceNonHud = 1 << 20,
	TraceBlockHit = 1 << 21,
	TraceBuildClick = 1 << 22,
	TraceLevelBoxes = 1 << 23,
	TraceBuildReach = 1 << 24,
	TraceFullBright = 1 << 25,
	TraceBlockActionReach = 1 << 26,
	TraceClientTimeScale = 1 << 27,
	TraceServerTimeScale = 1 << 28,
	TraceRainbowFog = 1 << 29,
	TraceWin32CraftCursor = 1 << 30,
};
std::atomic<std::uint32_t> traceFlags{0};

bool firstTrace(Trace flag) {
	// Skip the atomic write on subsequent render frames.
	return !(traceFlags.load(std::memory_order_relaxed) & flag) &&
	       !(traceFlags.fetch_or(flag, std::memory_order_relaxed) & flag);
}

unsigned long vtableRva(const void* object) {
	if (!object)
		return 0;
	const auto address = field<std::uintptr_t>(object, 0);
	const auto base = reinterpret_cast<std::uintptr_t>(api.base);
	return address >= base && address - base < Profile::nativeDataEnd ? address - base : 0xFFFFFFFFul;
}

BuildContext currentContext(const void* client) {
	const auto* gameInterface = field<const std::uint8_t*>(client, Profile::clientGameOffset);
	if (!hasVtable(gameInterface, Profile::minecraftGameInterfaceVtable)) {
		if (firstTrace(TraceGameInterface))
			Diagnostics::write("World unavailable: unexpected IMinecraftGame vtable RVA=%08lX.", vtableRva(gameInterface));
		return {};
	}
	// The client constructor receives &MinecraftGame::IMinecraftGame, a
	// secondary base. ServerInstance belongs to the complete object.
	const auto* game = gameInterface - Profile::minecraftGameInterfaceOffset;
	if (!hasVtable(game, Profile::minecraftGameVtable)) {
		if (firstTrace(TraceGameOwner))
			Diagnostics::write("World unavailable: unexpected MinecraftGame owner vtable RVA=%08lX.", vtableRva(game));
		return {};
	}
	const auto* server = field<const void*>(game, Profile::localServerOffset);
	if (!hasVtable(server, Profile::serverInstanceVtable)) {
		if (firstTrace(TraceNoServer))
			Diagnostics::write("World unavailable: no matching local ServerInstance (vtable RVA=%08lX).", vtableRva(server));
		return {};
	}

	const auto* player = field<const void*>(client, Profile::clientPlayerOffset);
	const auto* level = api.getLevel(client);
	if (!level || !hasVtable(player, Profile::localPlayerVtable)) {
		if (firstTrace(TraceNoPlayer))
			Diagnostics::write("World unavailable: level=%s; LocalPlayer vtable RVA=%08lX.", level ? "yes" : "no", vtableRva(player));
		return {};
	}
	if (firstTrace(TraceLocalWorld))
		Diagnostics::write("Local world recognized through IMinecraftGame (+0x%X).", Profile::minecraftGameInterfaceOffset);

	auto feet = field<Position>(player, Profile::playerPositionOffset);
	feet.y = field<float>(player, Profile::playerFeetYOffset);
	return {level, player, field<int>(player, Profile::playerDimensionOffset), feet, server};
}

std::string_view viewOf(const GameString* text) {
	if (!text || text->length == 0 || text->length > 4096 || text->capacity < 15 || text->length > text->capacity)
		return {};
	const auto* chars = text->capacity >= 16 ? text->heapText : text->inlineText;
	return chars ? std::string_view(chars, text->length) : std::string_view{};
}

void showDiagnostics(void* gui, const BuildContext& context);
ClickGuiFeatures clickFeatures();
void handleReachCommand(void* gui, const BuildContext& context, std::string_view argument);
bool handleEditorCommand(void* gui, void* client, const BuildContext& context, std::string_view input);

bool matchesCommand(std::string_view input, std::string_view name) {
	return input.substr(0, name.size()) == name && (input.size() == name.size() || input[name.size()] == ' ' || input[name.size()] == '\t');
}

bool isEditorCommand(std::string_view input) {
	return input == ".bh copy" || input == ".nbt" || input.substr(0, 5) == ".nbt " ||
	       matchesCommand(input, ".bind") || matchesCommand(input, ".unbind") || input == ".config save" ||
	       input == ".wp" || input.substr(0, 4) == ".wp " || input == ".waypoint" || input.substr(0, 10) == ".waypoint " ||
	       matchesCommand(input, ".path") || matchesCommand(input, ".joe") || matchesCommand(input, ".friend") || matchesCommand(input, ".inv");
}

// Entry is thiscall (ECX=this, one stack argument, callee pops it). The unused
// EDX parameter makes the fastcall detour accept the same register/stack layout.
std::uint8_t __fastcall onSendChat(void* model, void*, const GameString* text) {
	if (isStopping())
		return api.originalChat(model, text);
	const auto input = viewOf(text);
	if (!isHorionCommand(input) && !isEditorCommand(input))
		return api.originalChat(model, text);
	if (firstTrace(TraceChat))
		Diagnostics::write("Chat hook received a Horion command.");

	auto* client = field<void*>(model, Profile::screenModelClientOffset);
	if (!hasVtable(client, Profile::clientInstanceVtable)) {
		Diagnostics::write("Chat: unrecognized ClientInstance (vtable RVA=%08lX).", vtableRva(client));
		return 0;
	}
	auto* gui = field<void*>(client, Profile::clientGuiOffset);
	if (!hasVtable(gui, Profile::guiDataVtable)) {
		Diagnostics::write("Chat: no matching GuiData (vtable RVA=%08lX).", vtableRva(gui));
		return 0;
	}

	try {
		const auto context = currentContext(client);
		if (input == ".bh diag") {
			showDiagnostics(gui, context);
			return 0;
		}
		if (input == ".bh reach" || input.substr(0, 10) == ".bh reach ") {
			handleReachCommand(gui, context, input.substr(9));
			return 0;
		}
		if (isEditorCommand(input) && handleEditorCommand(gui, client, context, input))
			return 0;
		CommandResult result;
		{
			const std::lock_guard<std::mutex> lock(commandsMutex);
			result = commands.execute(input, context);
		}
		OwnedGameString message;
		api.displayMessage(gui, message.assign("[Horion] " + result.message));
		if (!result.vanillaCommand.empty()) {
			OwnedGameString command;
			// Same real sender object as ordinary chat, same method as manually
			// entering a slash command. Minecraft still checks the world settings
			// and the player's permissions. There is no background submission.
			return api.submitCommand(model, command.assign(result.vanillaCommand));
		}
	} catch (...) {
		Diagnostics::write("Chat: exception while processing a Horion command.");
	}
	return 0;
}

using ScreenRender = int(__thiscall*)(void*, void*);
using ClientUpdate = int(__thiscall*)(void*, const void*);
using KeyFeed = int(__fastcall*)(std::uint8_t, int);
using MouseFeed = std::int16_t(__thiscall*)(void*, std::uint8_t, std::int8_t, std::int16_t, std::int16_t,
                                           std::int16_t, std::int16_t, std::int8_t);

struct TextMeasure {
	float size;
	std::int32_t flags = 0;
	bool option1 = false, option2 = false;
};
static_assert(offsetof(TextMeasure, option1) == 8 && sizeof(TextMeasure) == 12);

struct ClickGuiApi {
	ScreenRender originalRender = nullptr;
	ClientUpdate originalUpdate = nullptr;
	KeyFeed originalKey = nullptr;
	MouseFeed originalMouse = nullptr;
	float(__thiscall* measureText)(void*, const void*, const GameString*, float, bool) = nullptr;
	void(__thiscall* drawText)(void*, const float*, const GameString*, const float*, float,
	                           unsigned, const TextMeasure*, const std::uint32_t*) = nullptr;
	void(__thiscall* flushText)(void*, float) = nullptr;
	void(__thiscall* fillRect)(void*, const float*, const float*, float) = nullptr;
	bool(__thiscall* mouseGrabbed)(void*) = nullptr;
	void(__thiscall* grabMouse)(void*) = nullptr;
	void(__thiscall* releaseMouse)(void*) = nullptr;
	std::uint8_t(__thiscall* originalSceneMenu)(const void*) = nullptr;
	HMODULE win32Craft = nullptr;
};
ClickGuiApi clickApi;
std::atomic<bool> clickGuiReady{false};
std::atomic<bool> localTickReady{false};
std::atomic<bool> constructionReady{false};
std::atomic<bool> buildReachReady{false};
std::atomic<bool> blockActionReachReady{false};
std::atomic<bool> fullBrightReady{false};
std::atomic<bool> skyReady{false}, zoomReady{false}, nightSkylightReady{false};
std::atomic<float> requestedBlockReach{0.f};
std::atomic<float> lastExtendedBlockReach{0.f};
std::atomic<bool> requestedFullBright{false};
std::atomic<SkyMode> requestedSky{SkyMode::Vanilla};
std::atomic<float> zoomFactor{3.f};
std::atomic<bool> zoomSelected{false}, zoomHeld{false}, smoothZoom{true};
std::atomic<const void*> presentedLevel{nullptr};
std::atomic<bool> inspectMob{false}, mobPickPending{false};
std::atomic<bool> friendPickPending{false};
std::atomic<bool> timeScaleReady{false};
std::atomic<int> requestedTickRate{0};

struct LocalClocks {
	const void* clientTimer = nullptr;
	const void* serverTimer = nullptr;
	ULONGLONG expires = 0;
};
SRWLOCK clocksLock = SRWLOCK_INIT;
LocalClocks localClocks;

std::string reachTraceReport(const BuildContext& context);

void showDiagnostics(void* gui, const BuildContext& context) {
	const auto seen = traceFlags.load(std::memory_order_relaxed);
	const auto yes = [](bool value) { return value ? "yes" : "no"; };
	char summary[220]{};
	std::snprintf(summary, sizeof(summary),
	              "ClickGUI installed=%s; local world=%s; HUD seen=%s; Insert seen=%s; client update seen=%s; drawn=%s",
	              yes(clickGuiReady.load(std::memory_order_acquire)), yes(context.level && context.player),
	              yes(seen & TraceHudReady), yes(seen & TraceInsert), yes(seen & TraceUpdate), yes(seen & TraceDrawn));
	Diagnostics::write("Diagnostic summary: %s", summary);
	OwnedGameString line;
	api.displayMessage(gui, line.assign(std::string("[Horion] ") + summary));
	std::snprintf(summary, sizeof(summary), "Construction=%s; hit=%s; right click reached tick=%s; 3D boxes=%s",
	              yes(constructionReady.load(std::memory_order_acquire)), yes(seen & TraceBlockHit),
	              yes(seen & TraceBuildClick), yes(seen & TraceLevelBoxes));
	Diagnostics::write("Diagnostic summary: %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Horion] ") + summary));
	const auto worldTools = NativeWorldTools::report();
	Diagnostics::write("Diagnostic summary (World, counts since load): %s", worldTools.c_str());
	api.displayMessage(gui, line.assign("[World] " + worldTools));
	const auto visual = NativeVisual::available();
	std::snprintf(summary, sizeof(summary), "Actors=%s; armor=%s; terrain=%s; projection=%s; client time=%s; camera sync=%s",
	              yes(visual.actors), yes(visual.armor), yes(visual.terrain), yes(zoomReady.load(std::memory_order_acquire)),
	              yes(visual.day), yes(visual.camera));
	Diagnostics::write("Diagnostic summary (Visual): %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Visual] ") + summary));
	const auto movement = NativeMovement::available();
	unsigned movementCount = 0;
	for (unsigned i = 0; i < moveCount; ++i) movementCount += (movement >> i) & 1u;
	std::snprintf(summary, sizeof(summary), "Bindings: %u/%u installed; InventoryMove=%s; FollowPath=%s; Spectator=%s",
	              movementCount, moveCount, yes(movement & moveBit(MoveModule::InventoryMove)), yes(movement & moveBit(MoveModule::FollowPath)),
	              yes(movement & moveBit(MoveModule::Spectator)));
	Diagnostics::write("Diagnostic summary (Movement): %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Movement] ") + summary));
	const auto player = NativePlayerTools::available();
	unsigned playerCount = 0;
	for (unsigned i = 0; i < playerModuleCount; ++i) playerCount += (player >> i) & 1u;
	std::snprintf(summary, sizeof(summary), "Additional bindings: %u/%u installed; AutoArmor=%s; AutoTotem=%s; ChestStealer=%s",
	              playerCount, playerModuleCount, yes(player & playerBit(PlayerModule::AutoArmor)),
	              yes(player & playerBit(PlayerModule::AutoTotem)), yes(player & playerBit(PlayerModule::ChestStealer)));
	Diagnostics::write("Diagnostic summary (Player): %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Player] ") + summary));
	const auto features = clickFeatures();
	unsigned combatBindings = 0, miscBindings = 0;
	for (unsigned i = 0; i < combatCount; ++i) combatBindings += (features.combat >> i) & 1u;
	for (unsigned i = 0; i < miscCount; ++i) miscBindings += (features.misc >> i) & 1u;
	std::snprintf(summary, sizeof(summary), "Combat %u/%u; additional Misc %u/%u; Freecam=%s; Vanilla+=%s",
	              combatBindings, combatCount, miscBindings, miscCount, yes(features.misc & miscBit(MiscModule::Freecam)),
	              yes(features.misc & miscBit(MiscModule::VanillaPlus)));
	Diagnostics::write("Diagnostic summary (Combat/Misc): %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Horion] ") + summary));
	std::snprintf(summary, sizeof(summary), "Sky bound=%s; RainbowSky applied=%s; NightMode skylight bound=%s; Zoom bound=%s; Nbt mob reader bound=%s; Ctrl+L available=%s",
	              yes(skyReady.load(std::memory_order_acquire)), yes(seen & TraceRainbowFog), yes(nightSkylightReady.load(std::memory_order_acquire)),
	              yes(zoomReady.load(std::memory_order_acquire)), yes(ItemNbt::actorReaderAvailable()),
	              yes(clickGuiReady.load(std::memory_order_acquire) && stopSignal));
	Diagnostics::write("Diagnostic summary: %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Horion] ") + summary));
	std::snprintf(summary, sizeof(summary), "Timer bound=%s; target=%d TPS (0=off); client applied=%s; local server applied=%s",
	              yes(timeScaleReady.load(std::memory_order_acquire)), requestedTickRate.load(std::memory_order_relaxed),
	              yes(seen & TraceClientTimeScale), yes(seen & TraceServerTimeScale));
	Diagnostics::write("Diagnostic summary: %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Horion] ") + summary));
	std::snprintf(summary, sizeof(summary), "Build Reach bound=%s; target=%.1f; last extended=%.1f; local actions bound=%s; FullBright bound=%s; gamma applied=%s; Item NBT bound=%s",
	              yes(buildReachReady.load(std::memory_order_acquire)), double(requestedBlockReach.load(std::memory_order_relaxed)),
	              double(lastExtendedBlockReach.load(std::memory_order_relaxed)), yes(blockActionReachReady.load(std::memory_order_acquire)),
	              yes(fullBrightReady.load(std::memory_order_acquire)), yes(seen & TraceFullBright), yes(ItemNbt::available()));
	Diagnostics::write("Diagnostic summary: %s", summary);
	api.displayMessage(gui, line.assign(std::string("[Horion] ") + summary));
	if (const auto trace = reachTraceReport(context); !trace.empty()) {
		Diagnostics::write("%s", trace.c_str());
		api.displayMessage(gui, line.assign(trace));
	}
	const auto path = Diagnostics::logPath();
	api.displayMessage(gui, line.assign(path.empty() ? "[Horion] File log unavailable; see debug output."
	                                                : "[Horion] Log: " + path));
}

using PlayScreenPickMethod = int(__thiscall*)(void*, void*, void*, const void*);
PlayScreenPickMethod originalPlayScreenPick = nullptr;
NativeCombat::RegionClip originalRegionClip = nullptr;

struct CursorHit {
	BlockHit hit;
	float distance;
};

struct BlockPickScope {
	const void* level = nullptr;
	const void* region = nullptr;
	float distance = 0.f;
	ULONGLONG traceUntil = 0;
	bool sawSolid = false, extendedSolid = false, raisedLimit = false;
	float vanillaRay = 0.f, actualRay = 0.f;
	Position origin{};
	std::optional<CursorHit> clip;
};
thread_local BlockPickScope blockPick;

struct ReachTrace {
	const void* level = nullptr;
	const void* player = nullptr;
	int dimension = 0;
	float target = 0.f;
	ULONGLONG until = 0;
	unsigned frames = 0, solidRays = 0, raisedLimits = 0;
	float vanillaRay = 0.f, actualRay = 0.f;
	std::optional<CursorHit> clip, cursor;
	unsigned blockUses = 0, blockBreaks = 0, beyondStock = 0;
	float farthestAction = 0.f;
};

std::mutex reachTraceMutex;
ReachTrace reachTrace;
std::atomic<ULONGLONG> traceUntil{0};

struct HostedActionScope {
	BlockActionActor host;
	const void* clientLevel = nullptr;
	const void* clientPlayer = nullptr;
	ULONGLONG until = 0;
	float target = 0.f;
};

SRWLOCK hostedActionLock = SRWLOCK_INIT;
HostedActionScope hostedActions;

void refreshHostedActions(const BuildContext& world, float target) {
	if (!blockActionReachReady.load(std::memory_order_acquire) || target <= 0.f)
		return;
	const auto* serverLevel = hostedLevel(api.base, world.localServer);
	const auto id = field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset);
	if (!serverLevel || !id || id == UINT64_MAX)
		return;
	const HostedActionScope scope{{serverLevel, id, world.dimension}, world.level, world.player, GetTickCount64() + 1000, target};
	AcquireSRWLockExclusive(&hostedActionLock);
	if (requestedBlockReach.load(std::memory_order_relaxed) == target)
		hostedActions = scope;
	ReleaseSRWLockExclusive(&hostedActionLock);
}

float rayDistance(Position a, Position b) noexcept {
	const auto distance = std::hypot(double(b.x) - a.x, double(b.y) - a.y, double(b.z) - a.z);
	return std::isfinite(distance) && distance <= 2.0 * Profile::worldCoordinateLimit ? static_cast<float>(distance) : 0.f;
}

const void* levelBlockHit(const void* level) {
	return static_cast<const std::uint8_t*>(level) + Profile::levelBlockHitOffset;
}

bool validReachBlock(const BlockPosition& pos) noexcept {
	constexpr int edge = Profile::worldCoordinateLimit;
	return pos[0] >= -edge && pos[0] <= edge && pos[1] >= 0 && pos[1] <= 255 && pos[2] >= -edge && pos[2] <= edge;
}

std::optional<BlockHit> readBlockHit(const void* result) noexcept {
	constexpr auto nativeBase = Profile::levelBlockHitOffset;
	if (!result || field<int>(result, Profile::hitTypeOffset - nativeBase) != 0)
		return std::nullopt;
	const auto face = field<std::uint8_t>(result, Profile::hitFaceOffset - nativeBase);
	const auto pos = field<BlockPosition>(result, Profile::hitBlockOffset - nativeBase);
	if (face > 5 || !validReachBlock(pos))
		return std::nullopt;
	return BlockHit{pos, face};
}

std::optional<CursorHit> measureHit(const void* result, Position start) noexcept {
	const auto hit = readBlockHit(result);
	if (!hit)
		return std::nullopt;
	return CursorHit{*hit, rayDistance(start, field<Position>(result, Profile::hitPointInResultOffset))};
}

void __cdecl adjustLocalCursorLimit(const void* level, float* limit) noexcept {
	// The game's final distance test can also see an entity hit. Extend it
	// only for the exact block and face produced by our extended solid ray.
	const auto& pick = blockPick;
	if (isStopping() || level != pick.level || !pick.extendedSolid || !pick.clip)
		return;
	const auto hit = readBlockHit(levelBlockHit(level));
	if (!hit || hit->block != pick.clip->hit.block || hit->face != pick.clip->hit.face)
		return;
	const auto adjusted = blockCursorLimit(*limit, pick.distance, true);
	if (adjusted > *limit) {
		*limit = adjusted;
		blockPick.raisedLimit = true;
	}
}

void __cdecl adjustHostedBlockAction(const void* player, const void* action, float* limit, float distanceSquared) noexcept {
	const auto target = requestedBlockReach.load(std::memory_order_relaxed);
	if (isStopping() || !blockActionReachReady.load(std::memory_order_acquire) || target <= 0.f || !std::isfinite(distanceSquared) || distanceSquared < 0.f ||
	    !hasVtable(player, Profile::serverPlayerVtable) || !hasVtable(action, Profile::itemUseBlockTransactionVtable))
		return;
	const auto kind = field<int>(action, Profile::blockActionKindOffset);
	if (!isBlockAction(kind) || !validReachBlock(field<BlockPosition>(action, Profile::blockActionPositionOffset)))
		return;
	const auto now = GetTickCount64();
	AcquireSRWLockShared(&hostedActionLock);
	const auto scope = hostedActions;
	ReleaseSRWLockShared(&hostedActionLock);
	const BlockActionActor actor{field<const void*>(player, Profile::actorLevelOffset),
	    field<std::uint64_t>(player, Profile::actorUniqueIdOffset), field<int>(player, Profile::playerDimensionOffset)};
	if (now >= scope.until || scope.target != target || !isLocalBlockActor(scope.host, actor))
		return;
	// This changes the numerical input to the game's own distance comparison.
	// The original inventory, permission, block, and game-mode checks still run.
	const auto stock = *limit;
	const auto adjusted = blockActionLimit(stock, target, true, kind);
	if (adjusted > stock)
		*limit = adjusted;
	const bool beyondStock = adjusted > stock && distanceSquared > stock * stock && distanceSquared <= adjusted * adjusted;
	if (beyondStock && firstTrace(TraceBlockActionReach))
		Diagnostics::write("Build Reach: local host block action at %.1f blocks reached the extended distance check (%.1f -> %.1f).",
		                   double(std::sqrt(distanceSquared)), double(stock), double(adjusted));
	const auto deadline = traceUntil.load(std::memory_order_acquire);
	if (!deadline || now >= deadline)
		return;
	try {
		const std::lock_guard<std::mutex> lock(reachTraceMutex);
		if (reachTrace.until == deadline && reachTrace.level == scope.clientLevel && reachTrace.player == scope.clientPlayer &&
		    reachTrace.dimension == actor.dimension && reachTrace.target == target) {
			if (kind == int(BlockActionKind::UseOn))
				++reachTrace.blockUses;
			else
				++reachTrace.blockBreaks;
			if (beyondStock)
				++reachTrace.beyondStock;
			reachTrace.farthestAction = std::max(reachTrace.farthestAction, std::sqrt(distanceSquared));
		}
	} catch (...) {
		// Optional telemetry must not interrupt the native block operation.
	}
}

void recordReachTrace(const BuildContext& world) {
	const auto& pick = blockPick;
	const auto cursor = pick.sawSolid ? measureHit(levelBlockHit(world.level), pick.origin) : std::nullopt;
	const std::lock_guard<std::mutex> lock(reachTraceMutex);
	if (pick.traceUntil != reachTrace.until || reachTrace.level != world.level || reachTrace.player != world.player ||
	    reachTrace.dimension != world.dimension || reachTrace.target != pick.distance)
		return;
	++reachTrace.frames;
	if (pick.sawSolid) {
		++reachTrace.solidRays;
		reachTrace.vanillaRay = std::max(reachTrace.vanillaRay, pick.vanillaRay);
		reachTrace.actualRay = std::max(reachTrace.actualRay, pick.actualRay);
	}
	if (pick.raisedLimit)
		++reachTrace.raisedLimits;
	if (pick.clip && (!reachTrace.clip || pick.clip->distance > reachTrace.clip->distance))
		reachTrace.clip = pick.clip;
	if (cursor && (!reachTrace.cursor || cursor->distance > reachTrace.cursor->distance))
		reachTrace.cursor = cursor;
}

std::string reachTraceReport(const BuildContext& world) {
	ReachTrace snapshot;
	{
		const std::lock_guard<std::mutex> lock(reachTraceMutex);
		if (!reachTrace.until || world.level != reachTrace.level || world.player != reachTrace.player || world.dimension != reachTrace.dimension)
			return {};
		snapshot = reachTrace;
	}
	const auto describe = [](const std::optional<CursorHit>& hit) {
		char text[80] = "none";
		if (hit) {
			const auto& p = hit->hit.block;
			std::snprintf(text, sizeof(text), "%.1f at %d %d %d", double(hit->distance), p[0], p[1], p[2]);
		}
		return std::string(text);
	};
	char text[400]{};
	std::snprintf(text, sizeof(text), "[Build Reach] Trace target=%.1f (%s): frames=%u; solid=%u; ray=%.1f->%.1f; cap raised=%u; clip=%s; cursor=%s; host use=%u break=%u beyond stock=%u max action=%.1f",
	              double(snapshot.target), GetTickCount64() < snapshot.until ? "collecting" : "done", snapshot.frames, snapshot.solidRays,
	              double(snapshot.vanillaRay), double(snapshot.actualRay), snapshot.raisedLimits,
	              describe(snapshot.clip).c_str(), describe(snapshot.cursor).c_str(), snapshot.blockUses, snapshot.blockBreaks,
	              snapshot.beyondStock, double(snapshot.farthestAction));
	return text;
}

void publishBlockReach(const LocalViewSettings& settings, bool local) {
	const auto target = localBlockReach(settings, local);
	if (requestedBlockReach.exchange(target, std::memory_order_relaxed) != target)
		lastExtendedBlockReach.store(0.f, std::memory_order_relaxed);
}

void finishActorPick(void* scene, const void* cameraActor);

int __fastcall onPlayScreenPick(void* scene, void*, void* screen, void* frame, const void* cameraActor) {
	if (isStopping())
		return originalPlayScreenPick(scene, screen, frame, cameraActor);
	struct RestoreScope {
		BlockPickScope previous;
		~RestoreScope() { blockPick = previous; }
	} restore{std::exchange(blockPick, {})};
	const float distance = requestedBlockReach.load(std::memory_order_relaxed);
	auto deadline = traceUntil.load(std::memory_order_acquire);
	if (deadline && GetTickCount64() >= deadline) {
		traceUntil.compare_exchange_strong(deadline, 0, std::memory_order_relaxed);
		deadline = 0;
	}
	BuildContext world{};
	if (buildReachReady.load(std::memory_order_acquire) && (distance > 0.f || deadline) && scene &&
	    hasVtable(cameraActor, Profile::localPlayerVtable)) {
		auto* client = field<void*>(scene, Profile::playScreenClientOffset);
		if (hasVtable(client, Profile::clientInstanceVtable)) {
			world = currentContext(client);
			if (world.level && world.player == cameraActor) {
				blockPick.level = world.level;
				blockPick.region = field<const void*>(world.player, Profile::playerRegionOffset);
				blockPick.distance = distance;
				if (blockPick.region)
					refreshHostedActions(world, distance);
				if (deadline && clickApi.mouseGrabbed(client))
					blockPick.traceUntil = deadline;
			}
		}
	}
	const int result = originalPlayScreenPick(scene, screen, frame, cameraActor);
	if (blockPick.traceUntil)
		recordReachTrace(world);
	if (!isStopping() && (NativeCombat::wantsPick() || mobPickPending.load(std::memory_order_acquire) || friendPickPending.load(std::memory_order_acquire))) {
		try {
			finishActorPick(scene, cameraActor);
		} catch (...) {
			Diagnostics::write("Exception while reading a picked actor.");
		}
	}
	return result;
}

void* __fastcall onRegionClip(const void* region, void*, void* result, const Position* start, const Position* end,
                             int liquid, int solid, int steps, int option1, int option2) {
	const auto* caller = static_cast<const std::uint8_t*>(_ReturnAddress());
	const bool solidCursorCall = caller == api.base + Profile::playScreenSolidRayCall.rva + 5;
	const bool liquidCursorCall = caller == api.base + Profile::playScreenLiquidRayCall.rva + 5;
	if (isStopping() || (!solidCursorCall && !liquidCursorCall) || !region || region != blockPick.region || !start || !end || steps <= 0)
		return originalRegionClip(region, result, start, end, liquid, solid, steps, option1, option2);

	const auto extended = extendBlockRay(*start, *end, blockPick.distance);
	int budget = steps;
	if (extended) {
		// The engine's budget counts visited cells, not Euclidean distance.
		const double cells = std::abs(double(extended->x) - start->x) + std::abs(double(extended->y) - start->y) +
		                     std::abs(double(extended->z) - start->z);
		budget = std::max(steps, static_cast<int>(std::ceil(cells)) + 2);
		if (lastExtendedBlockReach.load(std::memory_order_relaxed) != blockPick.distance)
			lastExtendedBlockReach.store(blockPick.distance, std::memory_order_relaxed);
		if (firstTrace(TraceBuildReach))
			Diagnostics::write("Build Reach: extended a local block-cursor ray to %.1f blocks.", double(blockPick.distance));
	}
	const auto* endpoint = extended ? &*extended : end;
	auto* out = originalRegionClip(region, result, start, endpoint, liquid, solid, budget, option1, option2);
	if (solidCursorCall && (extended || blockPick.traceUntil)) {
		blockPick.sawSolid = true;
		blockPick.extendedSolid = extended.has_value();
		blockPick.origin = *start;
		blockPick.clip = out == result ? measureHit(result, *start) : std::nullopt;
		if (blockPick.traceUntil) {
			blockPick.vanillaRay = rayDistance(*start, *end);
			blockPick.actualRay = rayDistance(*start, *endpoint);
		}
	}
	return out;
}

using LightDataMethod = void*(__thiscall*)(void*, void**, const void*, const void*);
LightDataMethod originalBaseLightData = nullptr;
LightDataMethod originalNetherLightData = nullptr;

void applyLightmap(void** out, const void* client, bool baseBuilder) {
	const bool bright = fullBrightReady.load(std::memory_order_acquire) && requestedFullBright.load(std::memory_order_relaxed);
	const bool night = baseBuilder && nightSkylightReady.load(std::memory_order_acquire) &&
	                   requestedSky.load(std::memory_order_relaxed) == SkyMode::Night;
	if (isStopping() || (!bright && !night) ||
	    !out || !hasVtable(client, Profile::clientInstanceVtable) || !hasVtable(*out, Profile::baseLightDataVtable))
		return;
	const auto world = currentContext(client);
	if (!world.level || !world.player)
		return;
	if (night && world.dimension == 0) {
		const auto skylight = localNightSkylight(field<float>(*out, Profile::lightDataSkylightOffset));
		std::memcpy(static_cast<std::uint8_t*>(*out) + Profile::lightDataSkylightOffset, &skylight, sizeof(skylight));
	}
	if (!bright)
		return;
	const float before = field<float>(*out, Profile::lightDataGammaOffset);
	if (!std::isfinite(before))
		return;
	const float gamma = localFullBrightGamma(before, true, true);
	if (gamma != before) {
		std::memcpy(static_cast<std::uint8_t*>(*out) + Profile::lightDataGammaOffset, &gamma, sizeof(gamma));
		if (firstTrace(TraceFullBright))
			Diagnostics::write("FullBright: updated local lightmap parameters; saved video settings are untouched.");
	}
}

void* __fastcall onBaseLightData(void* builder, void*, void** out, const void* client, const void* frame) {
	auto* result = originalBaseLightData(builder, out, client, frame);
	if (result == out)
		applyLightmap(out, client, true);
	return result;
}

void* __fastcall onNetherLightData(void* builder, void*, void** out, const void* client, const void* frame) {
	auto* result = originalNetherLightData(builder, out, client, frame);
	if (result == out)
		applyLightmap(out, client, false);
	return result;
}

using FogColor = float*(__thiscall*)(const void*, float*, const float*, float);
FogColor originalFog = nullptr;

float* __fastcall onOverworldFog(const void* dimension, void*, float* output, const float* input, float daylight) {
	const auto mode = requestedSky.load(std::memory_order_relaxed);
	const auto* activeLevel = presentedLevel.load(std::memory_order_acquire);
	if (!isStopping() && skyReady.load(std::memory_order_acquire) && mode != SkyMode::Vanilla && activeLevel && output &&
	    hasVtable(dimension, Profile::overworldDimensionVtable) && field<const void*>(dimension, Profile::dimensionLevelOffset) == activeLevel) {
		const auto rgba = localFogColor(mode, GetTickCount64());
		std::copy(rgba.begin(), rgba.end(), output);
		if (mode == SkyMode::Rainbow && firstTrace(TraceRainbowFog))
			Diagnostics::write("RainbowSky: changed the native local Overworld fog color.");
		return output;
	}
	return originalFog(dimension, output, input, daylight);
}

void __cdecl applyCameraZoom(const void* client, float* degrees) noexcept {
	thread_local ZoomTransition transition;
	thread_local const void* lastLevel = nullptr;
	if (isStopping() || !zoomReady.load(std::memory_order_acquire) || !hasVtable(client, Profile::clientInstanceVtable))
		return;
	const auto* level = presentedLevel.load(std::memory_order_acquire);
	if (!level || api.getLevel(client) != level || !clickApi.mouseGrabbed(const_cast<void*>(client))) {
		lastLevel = nullptr;
		transition = {};
		return;
	}
	if (lastLevel != level) {
		transition = {};
		lastLevel = level;
	}
	const bool active = zoomHeld.load(std::memory_order_relaxed) || zoomSelected.load(std::memory_order_relaxed);
	const float target = active ? zoomFactor.load(std::memory_order_relaxed) : 1.f;
	const auto factor = transition.advance(target, smoothZoom.load(std::memory_order_relaxed), GetTickCount64());
	*degrees = zoomFov(*degrees, factor);
	try { NativeVisual::observeFov(client, currentContext(client), *degrees); } catch (...) {}
}

void refreshLocalClocks(const void* client, const BuildContext& world) {
	LocalClocks clocks;
	if (requestedTickRate.load(std::memory_order_relaxed) && world.level && world.localServer && hostedLevel(api.base, world.localServer)) {
		const auto* clientGame = field<const void*>(client, Profile::clientMinecraftOffset);
		const auto* serverGame = field<const void*>(world.localServer, Profile::serverMinecraftOffset);
		if (hasVtable(clientGame, Profile::serverMinecraftVtable) && hasVtable(serverGame, Profile::serverMinecraftVtable)) {
			const auto* clientTimer = field<const void*>(clientGame, Profile::minecraftTimerOffset);
			const auto* serverTimer = field<const void*>(serverGame, Profile::minecraftTimerOffset);
			if (clientTimer && serverTimer && serverTimer == field<const void*>(world.localServer, Profile::serverTimerOffset))
				clocks = {clientTimer, serverTimer, GetTickCount64() + 1500};
		}
	}
	AcquireSRWLockExclusive(&clocksLock);
	localClocks = clocks;
	ReleaseSRWLockExclusive(&clocksLock);
}

void __cdecl applyTimeScale(const void* timer, float* ticks) noexcept {
	const auto rate = requestedTickRate.load(std::memory_order_relaxed);
	if (isStopping() || !timeScaleReady.load(std::memory_order_acquire) || !rate)
		return;
	AcquireSRWLockShared(&clocksLock);
	const auto clocks = localClocks;
	ReleaseSRWLockShared(&clocksLock);
	if (!timer || GetTickCount64() >= clocks.expires || (timer != clocks.clientTimer && timer != clocks.serverTimer))
		return;
	const auto adjusted = scaledTickInput(*ticks, field<float>(timer, 0), rate);
	if (adjusted != *ticks && std::isfinite(adjusted)) {
		*ticks = adjusted;
		const bool server = timer == clocks.serverTimer;
		if (firstTrace(server ? TraceServerTimeScale : TraceClientTimeScale))
			Diagnostics::write("Timer: applied %d TPS on the local %s timer.", rate, server ? "server" : "client");
	}
}

class GameCanvas final : public MenuCanvas {
public:
	explicit GameCanvas(void* ctx) : context(ctx) {}
	void rectangle(MenuRect rect, MenuColor color) override {
		const float bounds[] = {rect.x, rect.x + rect.w, rect.y, rect.y + rect.h};
		const float rgba[] = {color.r, color.g, color.b, color.a};
		clickApi.fillRect(context, bounds, rgba, color.a);
	}
	void text(float x, float y, float size, MenuColor color, std::string_view value) override {
		if (value.empty())
			return;
		OwnedGameString label;
		const float bounds[] = {x, x + 2048.f, y, y + 64.f};
		const float rgba[] = {color.r, color.g, color.b, color.a};
		const TextMeasure measure{size};
		const std::uint32_t noCaret = 0xFFFFFFFFu;
		clickApi.drawText(context, bounds, label.assign(value), rgba, color.a, 0, &measure, &noCaret);
	}
	void flush() { clickApi.flushText(context, 0.f); }
	float textWidth(std::string_view value, float size) override {
		if (value.empty())
			return 0.f;
		const auto* font = field<const void*>(context, Profile::uiContextFontOffset);
		if (font && clickApi.measureText) {
			OwnedGameString label;
			const float width = clickApi.measureText(context, font, label.assign(value), size, false);
			if (std::isfinite(width) && width >= 0.f)
				return width;
		}
		return static_cast<float>(value.size()) * 6.f * size;
	}

private:
	void* context;
};

struct ModelRef {
	void* model = nullptr;
	void* control = nullptr;
};
static_assert(sizeof(ModelRef) == 8);

ModelRef hudModel(const void* controller, const void* client) {
	const auto ref = field<ModelRef>(controller, Profile::uiControllerModelOffset);
	if (!hasVtable(ref.model, Profile::screenModelVtable) ||
	    field<const void*>(ref.model, Profile::screenModelClientOffset) != client ||
	    !hasVtable(ref.control, Profile::screenModelControlVtable) ||
	    reinterpret_cast<std::uintptr_t>(ref.model) != reinterpret_cast<std::uintptr_t>(ref.control) + 12)
		return {};
	return ref;
}

// Keep the real HUD model alive until the click is processed by the next client
// update. The game's x86 shared_ptr control stores strong/weak counts at +4/+8.
class ModelLease {
public:
	explicit ModelLease(ModelRef value) : ref(value) {
		if (ref.control)
			InterlockedIncrement(countAt(4));
	}
	ModelLease(ModelLease&& other) noexcept : ref(std::exchange(other.ref, {})) {}
	ModelLease(const ModelLease&) = delete;
	ModelLease& operator=(const ModelLease&) = delete;
	~ModelLease() {
		releaseGameSharedControl(ref.control);
	}
	void* get() const { return ref.model; }
	bool matches(ModelRef other) const { return ref.model == other.model && ref.control == other.control; }

private:
	volatile LONG* countAt(std::uint32_t offset) const {
		return reinterpret_cast<volatile LONG*>(static_cast<std::uint8_t*>(ref.control) + offset);
	}
	ModelRef ref;
};

struct HudSource {
	void* client = nullptr;
	const void* level = nullptr;
	const void* player = nullptr;
	int dimension = 0;

	bool local() const { return client && level && player; }
	bool operator==(const HudSource& other) const {
		return client == other.client && level == other.level && player == other.player && dimension == other.dimension;
	}
};

struct WorldPress {
	HudSource source;
	BuildAim aim;
	ULONGLONG time;
};

struct MiscRuntime {
	HudSource source;
	std::optional<BlockPosition> warp;
	ULONGLONG warpUntil = 0, repeatAt = 0;
	bool sneak = false;
};

struct Survey {
	HudSource source;
	PlayerPose origin;
	BlockPosition floor;
};

struct ClipboardCopy {
	HudSource source;
	const char* prefix;
	ULONGLONG deadline;
	std::future<Clipboard::Result> result;
};

struct ExportText {
	HudSource source;
	const char* prefix;
	std::string text;
};

struct PendingItem {
	HudSource source;
	ItemNbt::Target target;
	ItemNbt::Operation operation;
	const char* prefix;
	ULONGLONG deadline;
	std::future<Clipboard::Result> paste;
	std::future<ItemNbt::Result> result;
};

struct Overlay {
	std::mutex mutex;
	SchematicImport::Picker schematicPicker = &SchematicImport::pickUwpFile;
	HudSource lastHud, openOn;
	const void* lastHudScene = nullptr;
	ULONGLONG lastFrame = 0;
	bool canOpen = false;
	bool openRequested = false, closeRequested = false;
	bool releasedMouse = false, cleanupStarted = false;
	int menuHotbar = -1;
	BuildAim lastAim;
	std::optional<WorldPress> worldPress;
	MiscRuntime miscRuntime;
	std::optional<Survey> survey;
	HudSource mobSource;
	ULONGLONG mobPressTime = 0;
	HudSource friendSource;
	ULONGLONG friendPressTime = 0;
	std::optional<ClipboardCopy> clipboardCopy;
	std::optional<ExportText> lastExport;
	std::optional<PendingItem> pendingItem;
	std::shared_ptr<ModelLease> sender;
	bool editing = false, suppressVanillaRight = false;
	std::array<bool, 256> keysDown{}, consumedKeys{};
	std::array<bool, 4> buttonsDown{}, consumedButtons{};
	std::array<char, 256> typed{};
	std::size_t typedCount = 0;
	std::array<MenuKeyPress, 32> keyPresses{};
	std::size_t keyPressCount = 0;
	bool capturesKeys = false;
	std::size_t textSession = 0, pasteSession = 0;
	std::future<Clipboard::Result> editPaste;
	std::int16_t mouseX = 0, mouseY = 0, clickX = 0, clickY = 0;
	bool leftPressed = false, rightPressed = false;
	int wheel = 0;
	RecentPresses leftClicks, rightClicks;
	ULONGLONG fpsSince = 0;
	unsigned fps = 0, frames = 0;
	bool hudTabActive = false;
	std::array<HudNav, 16> hudKeys{};
	std::size_t hudKeyCount = 0;
	std::vector<HudHit> hudHits;
	std::string_view hudClick;
	float toUiX = 1.f, toUiY = 1.f;

	std::mutex drawMutex;
	ClickGui menu;
	std::mutex toolsMutex;
	Construction tools;
	SettingsStore settings;
	HudWidget hudWidget;
	WaypointList waypoints{Diagnostics::localDataFolder()};
	bool waypointStorageBound = false;

	bool fresh(ULONGLONG now) const { return lastHud.local() && now - lastFrame <= 900; }
	bool interactive(ULONGLONG now) const { return openOn.local() && openOn == lastHud && fresh(now); }
	bool menuOnHud(const HudSource& source, ULONGLONG now) const {
		return source.local() && lastHud == source && (openOn == source || (openRequested && fresh(now)));
	}
	void clearInput() { typedCount = keyPressCount = 0; leftPressed = rightPressed = false; wheel = 0; }
};

// Released only after the shutdown worker confirms callbacks have retired.
// Never invoke a native model destructor from the DLL process-detach handler.
Overlay* overlay = nullptr;

std::uint8_t __fastcall onWin32CraftSceneMenu(const void* scene, void*) {
	// Win32Craft reselects relative or absolute input from the top UIScene after
	// each game frame. Only its cursor check should see our HUD overlay as a menu.
	if (!isStopping() && clickGuiReady.load(std::memory_order_acquire) && scene) {
		MEMORY_BASIC_INFORMATION caller{};
		if (VirtualQuery(_ReturnAddress(), &caller, sizeof(caller)) && caller.AllocationBase == clickApi.win32Craft) {
			auto& state = *overlay;
			const std::lock_guard<std::mutex> lock(state.mutex);
			if (scene == state.lastHudScene && state.interactive(GetTickCount64()) && !state.closeRequested) {
				if (firstTrace(TraceWin32CraftCursor)) Diagnostics::write("ClickGUI: Win32Craft cursor check recognized the active overlay.");
				return 1;
			}
		}
	}
	return clickApi.originalSceneMenu(scene);
}

std::string_view worldSaveKey(const Overlay& state, const BuildContext& world) {
	if (!state.waypointStorageBound) return {};
	const auto* level = hostedLevel(api.base, world.localServer);
	const auto* storage = level ? field<const std::uint8_t*>(level, Profile::serverLevelStorageOffset) : nullptr;
	if (!hasVtable(storage, Profile::dbStorageVtable)) return {};
	const auto path = viewOf(reinterpret_cast<const GameString*>(storage + Profile::dbStoragePathOffset));
	return path.size() <= 1024 ? path : std::string_view{};
}

void trackWaypoints(Overlay& state, const BuildContext& world) {
	if (!state.waypoints.inWorld(world)) state.waypoints.worldChanged(world, worldSaveKey(state, world));
}

void publishToolSettings(const Construction& tools, const ClickGuiFeatures& f, bool local) {
	NativeModManager::configure(tools.modManager);
	const auto& view = tools.localView;
	publishBlockReach(view, local);
	requestedFullBright.store(view.fullBright, std::memory_order_relaxed);
	requestedSky.store(view.sky, std::memory_order_relaxed);
	zoomFactor.store(view.zoomFactor, std::memory_order_relaxed);
	smoothZoom.store(view.smoothZoom, std::memory_order_relaxed);
	zoomSelected.store(view.zoom, std::memory_order_relaxed);
	inspectMob.store(f.nbt && tools.nbt.inspectMob, std::memory_order_relaxed);
	requestedTickRate.store(f.timeScale ? localTickRate(view, local) : 0, std::memory_order_relaxed);
	NativeWorldTools::configure(tools.worldTools);
	NativeVisual::configure(tools.visual, (f.combat & combatBit(CombatModule::BowAimbot)) && tools.combat[CombatModule::BowAimbot] && tools.combat.visualize);
	NativeCombat::configure(tools.combat);
	NativeMisc::configure(tools.misc);
	NativeMovement::configure(tools.movement);
	NativePlayerTools::configure(tools.playerTools);
}

BuildContext worldForNativeActions(const void* player) noexcept {
	if (isStopping() || !hasVtable(player, Profile::localPlayerVtable))
		return {};
	auto* client = field<void*>(player, Profile::playerClientOffset);
	if (!hasVtable(client, Profile::clientInstanceVtable) || !clickApi.mouseGrabbed(client))
		return {};
	const auto world = currentContext(client);
	if (world.player != player)
		return {};
	try {
		const std::lock_guard<std::mutex> lock(overlay->mutex);
		return overlay->openOn.local() ? BuildContext{} : world;
	} catch (...) {
		return {};
	}
}

char menuKey(std::uint8_t key, const std::array<bool, 256>& down) {
	const bool shift = down[VK_SHIFT] || down[VK_LSHIFT] || down[VK_RSHIFT];
	if (key >= 'A' && key <= 'Z')
		return shift ? static_cast<char>(key) : static_cast<char>('a' + key - 'A');
	if (key >= '0' && key <= '9')
		return shift ? ")!@#$%^&*("[key - '0'] : static_cast<char>(key);
	if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
		return static_cast<char>('0' + key - VK_NUMPAD0);
	switch (key) {
	case VK_SPACE: return ' ';
	case VK_OEM_MINUS: return shift ? '_' : '-';
	case VK_SUBTRACT: return '-';
	case VK_OEM_PLUS: return shift ? '+' : '=';
	case VK_OEM_4: return shift ? '{' : '[';
	case VK_OEM_6: return shift ? '}' : ']';
	case VK_OEM_5: return shift ? '|' : '\\';
	case VK_OEM_1: return shift ? ':' : ';';
	case VK_OEM_7: return shift ? '"' : '\'';
	case VK_OEM_COMMA: return shift ? '<' : ',';
	case VK_OEM_PERIOD: return shift ? '>' : '.';
	case VK_OEM_2: return shift ? '?' : '/';
	case VK_OEM_3: return shift ? '~' : '`';
	case VK_BACK: return '\b';
	case VK_RETURN: return '\r';
	default: return '\0';
	}
}

MovementInput movementKeys(const std::array<bool, 256>& keys) {
	return {keys['W'], keys['S'], keys['A'], keys['D'], keys[VK_SPACE], keys[VK_SHIFT] || keys[VK_LSHIFT] || keys[VK_RSHIFT],
	        keys['F'], keys[VK_CONTROL] || keys[VK_LCONTROL] || keys[VK_RCONTROL]};
}

void requestUnload() {
	if (!stopSignal || stopping.exchange(true, std::memory_order_acq_rel)) return;
	NativeMovement::stop();
	NativePlayerTools::stop();
	NativeCombat::stop();
	NativeMisc::stop();
	SetEvent(stopSignal);
}

int __fastcall onKeyFeed(std::uint8_t key, int pressed) {
	bool consume = false;
	const char* insert = nullptr;
	if (!isStopping() && clickGuiReady.load(std::memory_order_acquire)) {
		if (firstTrace(TraceKey))
			Diagnostics::write("Native keyboard callback reached.");
		auto& state = *overlay;
		const std::lock_guard<std::mutex> lock(state.mutex);
		const bool held = std::exchange(state.keysDown[key], pressed != 0);
		const bool ctrl = state.keysDown[VK_CONTROL] || state.keysDown[VK_LCONTROL] || state.keysDown[VK_RCONTROL];
		const bool controlKey = key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL;
		if (!held && pressed && stopSignal && ((key == 'L' && ctrl) || (controlKey && state.keysDown['L']))) {
			requestUnload();
			return key;
		}
		if (key == 'C') {
			if (!pressed)
				zoomHeld.store(false, std::memory_order_relaxed);
			else if (!held && !ctrl && !state.openOn.local() && state.canOpen && state.fresh(GetTickCount64()))
				zoomHeld.store(true, std::memory_order_relaxed);
		}
		consume = state.consumedKeys[key];
		if (!pressed) {
			state.consumedKeys[key] = false;
		} else {
			const auto now = GetTickCount64();
			const bool active = state.interactive(now);
			const bool canToggle = active || (state.canOpen && state.fresh(now));
			const KeyChord chord{normalizeKey(key), keyModifiers(state.keysDown)};
			const bool insertKey = key == VK_INSERT && !chord.mods && !(active && state.capturesKeys);
			const bool editRepeat = active && state.editing && (key == VK_LEFT || key == VK_RIGHT || key == VK_DELETE);
			if ((!held || editRepeat) && canToggle && !reserved(chord) && !insertKey && state.keyPressCount < state.keyPresses.size())
				state.keyPresses[state.keyPressCount++] = {chord, state.typedCount};
			if (insertKey && !held) {
				firstTrace(TraceInsert);
				insert = active ? "close queued" : canToggle ? "open queued" :
				         state.fresh(now) ? "ignored: HUD has no mouse grab" : "ignored: no recent local HUD";
			}
			if (insertKey && canToggle) {
				consume = true;
				if (!held) {
					if (active)
						state.closeRequested = true;
					else
						state.openRequested = true;
				}
			} else if (active) {
				consume = true;
				if (key == VK_ESCAPE && !state.capturesKeys) {
					if (!held)
						state.closeRequested = true;
				} else if (state.editing && !state.closeRequested) {
					if (ctrl && key == 'V' && !held && !state.editPaste.valid()) {
						state.editPaste = Clipboard::paste(state.typed.size());
						state.pasteSession = state.textSession;
					} else if (!ctrl && state.typedCount < state.typed.size()) {
						if (const char c = menuKey(key, state.keysDown)) state.typed[state.typedCount++] = c;
					}
				}
			} else if (state.canOpen && state.fresh(now) && state.hudTabActive && key >= VK_LEFT && key <= VK_DOWN) {
				consume = true;
				if (!held && state.hudKeyCount < state.hudKeys.size()) {
					constexpr HudNav nav[]{HudNav::Left, HudNav::Up, HudNav::Right, HudNav::Down};
					state.hudKeys[state.hudKeyCount++] = nav[key - VK_LEFT];
				}
			}
			if (!held)
				state.consumedKeys[key] = consume;
		}
	}
	if (insert)
		Diagnostics::write("Input: Insert pressed; %s.", insert);
	return consume ? key : clickApi.originalKey(key, pressed);
}

std::int16_t __fastcall onMouseFeed(void* mouse, void*, std::uint8_t button, std::int8_t down,
                                   std::int16_t x, std::int16_t y, std::int16_t dx, std::int16_t dy, std::int8_t kind) {
	bool consume = false;
	if (!isStopping() && clickGuiReady.load(std::memory_order_acquire) && mouse == api.base + Profile::primaryMouse) {
		if (firstTrace(TraceMouse))
			Diagnostics::write("Native primary mouse callback reached.");
		auto& state = *overlay;
		const std::lock_guard<std::mutex> lock(state.mutex);
		const auto now = GetTickCount64();
		const bool active = state.interactive(now);
		if (button != 4) {
			state.mouseX = x;
			state.mouseY = y;
		}
		if (button > 0 && button < state.buttonsDown.size()) {
			const bool wasDown = std::exchange(state.buttonsDown[button], down != 0);
			if (!active && state.canOpen && state.fresh(now) && !wasDown && down && (button == 1 || button == 2))
				(button == 1 ? state.leftClicks : state.rightClicks).record(now);
			consume = state.consumedButtons[button];
			if (!down) {
				state.consumedButtons[button] = false;
			} else if (active) {
				consume = true;
				if (!wasDown) {
					state.consumedButtons[button] = true;
					if ((button == 1 || button == 2) && !state.closeRequested) {
						state.clickX = x;
						state.clickY = y;
						(button == 1 ? state.leftPressed : state.rightPressed) = true;
					}
				}
			} else if (button == 1 && !wasDown && !state.canOpen && state.fresh(now) && now - state.lastFrame <= 250) {
				const float px = x * state.toUiX, py = y * state.toUiY;
				for (const auto& hit : state.hudHits) {
					const auto& r = hit.rect;
					if (px >= r.x && py >= r.y && px < r.x + r.w && py < r.y + r.h) {
						state.hudClick = hit.module;
						consume = state.consumedButtons[button] = true;
						break;
					}
				}
			} else if (button == 3 && !wasDown && state.canOpen && state.lastHud.local() && now - state.lastFrame <= 250 &&
			           NativePlayerTools::selected(PlayerModule::MidClick)) {
				state.friendSource = state.lastHud;
				state.friendPressTime = now;
				friendPickPending.store(true, std::memory_order_release);
			} else if (button == 2 && !wasDown && state.canOpen && state.lastHud.local() && now - state.lastFrame <= 250) {
				if (inspectMob.load(std::memory_order_relaxed)) {
					state.mobSource = state.lastHud;
					state.mobPressTime = now;
					mobPickPending.store(true, std::memory_order_release);
				}
				if (state.lastAim.hit && constructionReady.load(std::memory_order_acquire)) {
					try {
						// Save the last rendered hit before Minecraft processes the click
						// and possibly replaces the block under the cursor.
						state.worldPress = WorldPress{state.lastHud, state.lastAim, now};
						if (state.suppressVanillaRight) {
							consume = true;
							state.consumedButtons[button] = true;
						}
					} catch (...) {
						Diagnostics::write("Construction: could not capture mouse press.");
					}
				}
			}
		} else if (button == 4 && active) {
			consume = true;
			state.wheel = std::clamp(state.wheel + (down > 0 ? -1 : down < 0 ? 1 : 0), -8, 8);
		}
	}
	return consume ? y : clickApi.originalMouse(mouse, button, down, x, y, dx, dy, kind);
}

struct NativeBox {
	Position lower, upper;
	bool empty = false;
};
static_assert(sizeof(NativeBox) == 28 && sizeof(BlockPosition) == 12 && sizeof(ViewAngles) == 8);

struct SelectionApi {
	int(__thiscall* originalRender)(void*, void*, void*, const BlockPosition*, bool) = nullptr;
	void(__thiscall* originalTick)(void*) = nullptr;
	const void*(__thiscall* getBlock)(const void*, const BlockPosition*) = nullptr;
	const void*(__thiscall* selectedItem)(const void*) = nullptr;
	bool(__thiscall* stackEmpty)(const void*) = nullptr;
	void(__thiscall* setPosition)(void*, const Position*) = nullptr;
	void(__thiscall* setRotation)(void*, const ViewAngles*) = nullptr;
	void(__fastcall* tessellate)(void*, const NativeBox*) = nullptr;
	const void* flush = nullptr;
};
SelectionApi selectionApi;

ClickGuiFeatures clickFeatures() {
	ClickGuiFeatures f;
	f.worldTools = constructionReady.load(std::memory_order_acquire);
	f.schematics = f.worldTools;
	f.keybinds = true;
	f.tickingAreas = constructionProbeReady.load(std::memory_order_acquire);
	f.mods = NativeModManager::available();
	f.heldItem = f.worldTools && selectionApi.selectedItem != nullptr;
	f.restorePose = f.worldTools && selectionApi.setPosition != nullptr && selectionApi.setRotation != nullptr;
	f.buildReach = buildReachReady.load(std::memory_order_acquire);
	f.fullBright = fullBrightReady.load(std::memory_order_acquire);
	f.giveBlockItem = ItemNbt::available();
	f.sky = skyReady.load(std::memory_order_acquire);
	f.zoom = zoomReady.load(std::memory_order_acquire);
	f.nbt = ItemNbt::actorReaderAvailable();
	f.timeScale = timeScaleReady.load(std::memory_order_acquire);
	const auto world = NativeWorldTools::available();
	f.autoBridge = world.bridge; f.autoPillar = world.pillar; f.areaBreak = world.area; f.fastBreak = world.fast;
	f.bridgeSpoof = world.bridgeSpoof;
	const auto visual = NativeVisual::available();
	f.menuSettings = true; f.projection = f.zoom;
	f.actors = f.worldTools && visual.actors; f.armor = f.worldTools && visual.armor; f.terrainVisuals = f.worldTools && visual.terrain;
	f.dayTime = visual.day; f.freelook = f.shakeControl = visual.camera;
	f.movement = NativeMovement::available();
	f.player = NativePlayerTools::available();
	f.combat = NativeCombat::available();
	f.misc = NativeMisc::available();
	if (f.worldTools) f.misc |= miscBit(MiscModule::Spammer) | NativeWorldTools::miscAvailable();
	if (f.restorePose && (f.movement & moveBit(MoveModule::Spectator)) && (f.misc & miscBit(MiscModule::Teleport)))
		f.misc |= miscBit(MiscModule::Freecam);
	return f;
}

void queryHeldBlock(const void* player, BuildAim& aim) {
	if (!selectionApi.selectedItem || !field<const void*>(player, Profile::playerInventoryOffset))
		return;
	const auto* stack = selectionApi.selectedItem(player);
	if (!hasVtable(stack, Profile::itemStackVtable) || selectionApi.stackEmpty(stack))
		return;
	const auto* itemRef = field<const void*>(stack, Profile::stackItemOffset);
	const auto* item = itemRef ? field<const std::uint8_t*>(itemRef, 0) : nullptr;
	if (!item)
		return;
	aim.woodenAxe = field<std::uint16_t>(item, Profile::itemIdOffset) == 271;
	const auto* blockRef = field<const void*>(item, Profile::itemBlockOffset);
	if (!blockRef || !field<const void*>(blockRef, 0))
		return;
	auto name = viewOf(reinterpret_cast<const GameString*>(item + Profile::itemTileNameOffset));
	if (name.empty() || (name.size() >= 5 && name.substr(name.size() - 5) == ".name"))
		name = viewOf(reinterpret_cast<const GameString*>(item + Profile::itemNameOffset));
	if (name.size() <= 128)
		aim.heldBlock.assign(name);
}

BuildAim sampleAim(const BuildContext& world, bool inspectBlocks) {
	BuildAim aim;
	if (!world.level || !world.player)
		return aim;
	const auto direction = field<ViewAngles>(world.player, Profile::playerPitchYawOffset);
	if (axisFromView(direction, true))
		aim.view = direction;
	if (inspectBlocks) {
		const auto pos = field<Position>(world.player, Profile::playerPositionOffset);
		if (std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(pos.z))
			aim.position = pos;
		queryHeldBlock(world.player, aim);
	}
	if (field<int>(world.level, Profile::hitTypeOffset) != 0)
		return aim;
	const auto face = field<std::uint8_t>(world.level, Profile::hitFaceOffset);
	const auto pos = field<BlockPosition>(world.level, Profile::hitBlockOffset);
	if (face > 5 || pos[0] < -29999999 || pos[0] > 29999999 || pos[1] < 0 || pos[1] > 255 ||
	    pos[2] < -29999999 || pos[2] > 29999999)
		return aim;
	BlockHit hit{pos, static_cast<unsigned>(face)};
	if (inspectBlocks) {
		const auto* region = field<const void*>(world.player, Profile::playerRegionOffset);
		const auto* block = region ? selectionApi.getBlock(region, &pos) : nullptr;
		if (hasVtable(block, Profile::blockVtable)) {
			const auto* holder = field<const void*>(block, Profile::blockLegacyOffset);
			const auto* legacy = holder ? field<const void*>(holder, 0) : nullptr;
			if (hasVtable(legacy, Profile::commandBlockVtable))
				hit.kind = HitBlockKind::Command;
			else if (hasVtable(legacy, Profile::structureBlockVtable))
				hit.kind = HitBlockKind::Structure;
		}
	}
	aim.hit = hit;
	if (firstTrace(TraceBlockHit))
		Diagnostics::write("Construction: native block hit received; camera=%d.", int(aim.view.has_value()));
	return aim;
}

// The game's optimized x86 call uses ECX/EDX and one caller-cleaned stack arg.
void flushWorld(void* screen, void* tessellator, const void* material) {
	const auto* target = selectionApi.flush;
	__asm {
		mov ecx, screen
		mov edx, tessellator
		push material
		call target
		add esp, 4
	}
}

void drawSelectionBoxes(void* renderer, const void* actorRenderContext, const BlockPosition* hitAddress) {
	if (!actorRenderContext || !hasVtable(renderer, Profile::levelRendererPlayerVtable))
		return;
	auto* client = field<void*>(renderer, Profile::rendererClientOffset);
	if (!hasVtable(client, Profile::clientInstanceVtable))
		return;
	const auto world = currentContext(client);
	const HudSource source{client, world.level, world.player, world.dimension};
	if (!source.local() || static_cast<const void*>(hitAddress) != static_cast<const std::uint8_t*>(world.level) + Profile::hitBlockOffset)
		return;
	auto& state = *overlay;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		if (state.openOn.local())
			return;
	}
	std::vector<SelectionBox> boxes;
	{
		const std::lock_guard<std::mutex> lock(state.toolsMutex);
		state.tools.worldChanged(world);
		state.tools.useWideFill((NativeModManager::available().available & gameModBit(GameMod::Fill)) != 0);
		boxes = state.tools.selection(sampleAim(world, false));
	}
	if (boxes.empty())
		return;
	// Vanilla unwraps the BaseActorRenderContext before using ScreenContext's
	// tessellator and color state. The outer object's fields have a different layout.
	auto* screen = field<void*>(actorRenderContext, Profile::actorRenderScreenContextOffset);
	if (!screen)
		return;
	auto* tess = field<std::uint8_t*>(screen, Profile::screenContextTessellatorOffset);
	auto* color = field<std::uint8_t*>(screen, Profile::screenContextColorOffset);
	const auto* material = static_cast<const std::uint8_t*>(renderer) + Profile::rendererSelectionMaterialOffset;
	if (!tess || !color || !field<const void*>(material, 0) || tess[Profile::tessellatorBuildingOffset] ||
	    tess[Profile::tessellatorBlockedOffset])
		return;
	const auto origin = field<Position>(renderer, Profile::rendererCameraOriginOffset);
	if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z))
		return;
	const Position shift{-origin.x, -origin.y, -origin.z};
	auto* translation = tess + Profile::tessellatorTranslationOffset;
	const auto savedTranslation = field<Position>(tess, Profile::tessellatorTranslationOffset);
	const auto savedColor = field<std::array<float, 4>>(color, 0);
	struct RestoreWorldDrawState {
		std::uint8_t* translation;
		std::uint8_t* color;
		Position oldTranslation;
		std::array<float, 4> oldColor;
		~RestoreWorldDrawState() {
			std::memcpy(translation, &oldTranslation, sizeof(oldTranslation));
			std::memcpy(color, oldColor.data(), sizeof(oldColor));
			color[16] = 1;
		}
	} restore{translation, color, savedTranslation, savedColor};
	for (const auto& box : boxes) {
		const NativeBox aabb{{float(box.minimum[0]), float(box.minimum[1]), float(box.minimum[2])},
		                     {float(box.maximum[0]) + 1.f, float(box.maximum[1]) + 1.f, float(box.maximum[2]) + 1.f}};
		std::memcpy(translation, &shift, sizeof(shift));
		selectionApi.tessellate(tess, &aabb);
		std::memcpy(translation, &savedTranslation, sizeof(savedTranslation));
		const float rgba[] = {box.red, box.green, box.blue, box.alpha};
		std::memcpy(color, rgba, sizeof(rgba));
		color[16] = 1;
		flushWorld(screen, tess, material);
	}
	if (firstTrace(TraceLevelBoxes))
		Diagnostics::write("Construction: submitted selection boxes in the native world render pass.");
}

int __fastcall onWorldSelection(void* renderer, void*, void* actorRenderContext, void* region, const BlockPosition* hit, bool opaque) {
	const int result = selectionApi.originalRender(renderer, actorRenderContext, region, hit, opaque);
	if (!isStopping() && constructionReady.load(std::memory_order_acquire)) {
		try {
			drawSelectionBoxes(renderer, actorRenderContext, hit);
		} catch (...) {
			Diagnostics::write("Construction: exception while drawing the selection.");
		}
	}
	return result;
}

void exportText(Overlay& state, const HudSource& source, const char* prefix, std::string text) {
	auto work = Clipboard::copy(text);
	const std::lock_guard<std::mutex> lock(state.mutex);
	state.lastExport = ExportText{source, prefix, std::move(text)};
	state.clipboardCopy = ClipboardCopy{source, prefix, GetTickCount64() + 5000, std::move(work)};
}

void finishActorPick(void* scene, const void* cameraActor) {
	if (!scene || !hasVtable(cameraActor, Profile::localPlayerVtable))
		return;
	auto* client = field<void*>(scene, Profile::playScreenClientOffset);
	if (!hasVtable(client, Profile::clientInstanceVtable))
		return;
	const auto world = currentContext(client);
	const HudSource source{client, world.level, world.player, world.dimension};
	auto& state = *overlay;
	bool mob = false, friendPress = false;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		const auto now = GetTickCount64();
		if (state.mobSource.client == client && mobPickPending.exchange(false, std::memory_order_acq_rel))
			mob = state.mobSource == source && now - state.mobPressTime <= 250;
		if (state.friendSource.client == client && friendPickPending.exchange(false, std::memory_order_acq_rel))
			friendPress = state.friendSource == source && now - state.friendPressTime <= 250;
		if (state.openOn.local()) return;
	}
	if (!source.local() || world.player != cameraActor || !clickApi.mouseGrabbed(client)) return;
	if (NativeCombat::wantsPick()) NativeCombat::pick(world);
	if (mob && inspectMob.load(std::memory_order_relaxed)) {
		auto snbt = ItemNbt::readPickedActor(world);
		if (!snbt.empty())
			exportText(state, source, "[Nbt] ", std::move(snbt));
	}
	if (friendPress) {
		const auto text = NativePlayerTools::togglePickedFriend(world);
		auto* gui = field<void*>(client, Profile::clientGuiOffset);
		if (!text.empty() && hasVtable(gui, Profile::guiDataVtable)) {
			OwnedGameString message;
			api.displayMessage(gui, message.assign("[Friends] " + text));
		}
	}
}

Clipboard::Result takeClipboardResult(std::future<Clipboard::Result>& result) {
	if (result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
		return {};
	try { return result.get(); }
	catch (const std::future_error&) { return {}; }
}

std::string queueItem(Overlay& state, const HudSource& source, const BuildContext& world, ItemNbt::Operation operation,
                      std::optional<int> slot, std::string_view snbt, const char* prefix) {
	if (!ItemNbt::available())
		return "Item NBT is unavailable on this profile.";
	const auto target = ItemNbt::capture(world, slot);
	if (!target)
		return "Wait until the locally hosted world's inventory is ready.";
	const auto now = GetTickCount64();
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		if (state.pendingItem && state.pendingItem->source == source && state.pendingItem->deadline > now)
			return "Wait for the current item operation.";
	}
	PendingItem work{source, *target, operation, prefix, now + 5000};
	if (ItemNbt::isRead(operation) || !snbt.empty())
		work.result = ItemNbt::submit(*target, operation, snbt);
	else
		work.paste = Clipboard::paste(itemSnbtLimit);
	const std::lock_guard<std::mutex> lock(state.mutex);
	state.pendingItem = std::move(work);
	return {};
}

void finishItem(Overlay& state, const HudSource& source, std::vector<std::string>& messages) {
	std::optional<PendingItem> work;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		if (!state.pendingItem || state.pendingItem->source.client != source.client)
			return;
		if (!(state.pendingItem->source == source)) {
			state.pendingItem.reset();
			return;
		}
		constexpr auto noWait = std::chrono::seconds(0);
		const auto& pending = *state.pendingItem;
		if (GetTickCount64() < pending.deadline &&
		    !(pending.paste.valid() && pending.paste.wait_for(noWait) == std::future_status::ready) &&
		    !(pending.result.valid() && pending.result.wait_for(noWait) == std::future_status::ready))
			return;
		work = std::exchange(state.pendingItem, std::nullopt);
	}
	const auto report = [&](std::string message) { messages.push_back(std::string(work->prefix) + message); };
	if (GetTickCount64() >= work->deadline) {
		report("Item operation timed out.");
	} else if (work->paste.valid()) {
		const auto text = takeClipboardResult(work->paste);
		if (!text.ok) {
			report("No readable SNBT in the clipboard (keep Minecraft in the foreground; limit 32 KiB).");
			return;
		}
		work->result = ItemNbt::submit(work->target, work->operation, text.text);
		work->deadline = GetTickCount64() + 5000;
		const std::lock_guard<std::mutex> lock(state.mutex);
		state.pendingItem = std::move(work);
	} else {
		auto result = work->result.get();
		report(std::move(result.message));
		if (!result.snbt.empty())
			exportText(state, source, work->prefix, std::move(result.snbt));
	}
}

void handleReachCommand(void* gui, const BuildContext& world, std::string_view argument) {
	OwnedGameString message;
	const auto notify = [&](std::string_view text) { api.displayMessage(gui, message.assign(text)); };
	if (!world.level || !world.player || !world.localServer) {
		notify("[Build Reach] Available only in the locally hosted world.");
		return;
	}
	if (!buildReachReady.load(std::memory_order_acquire)) {
		notify("[Build Reach] The native cursor bindings are not available.");
		return;
	}
	const auto start = argument.find_first_not_of(" \t");
	argument = start == std::string_view::npos ? std::string_view{} :
	           argument.substr(start, argument.find_last_not_of(" \t") - start + 1);
	if (argument.empty()) {
		char text[170]{};
		std::snprintf(text, sizeof(text), "[Build Reach] target=%.1f; last extended=%.1f; local actions=%s. Use .bh reach <7-200|off|trace>.",
		              double(requestedBlockReach.load(std::memory_order_relaxed)),
		              double(lastExtendedBlockReach.load(std::memory_order_relaxed)),
		              blockActionReachReady.load(std::memory_order_acquire) ? "bound" : "vanilla");
		notify(text);
		if (const auto report = reachTraceReport(world); !report.empty()) {
			Diagnostics::write("%s", report.c_str());
			notify(report);
		}
		return;
	}
	if (argument == "trace") {
		const auto until = GetTickCount64() + 10000;
		{
			const std::lock_guard<std::mutex> lock(reachTraceMutex);
			reachTrace = {world.level, world.player, world.dimension, requestedBlockReach.load(std::memory_order_relaxed), until};
			traceUntil.store(until, std::memory_order_release);
		}
		notify("[Build Reach] Trace armed for 10s. Close chat, aim or build, then use .bh reach to report.");
		return;
	}
	const auto value = readReachDistance(argument);
	if (!value && argument != "off") {
		notify("[Build Reach] Use .bh reach <7-200|off|trace>.");
		return;
	}
	{
		const std::lock_guard<std::mutex> lock(overlay->toolsMutex);
		auto& settings = overlay->tools.localView;
		settings.buildReach = value.has_value();
		if (value)
			settings.localReach = *value;
		publishBlockReach(settings, true);
		overlay->settings.save(overlay->tools);
	}
	char text[125]{};
	if (value)
		std::snprintf(text, sizeof(text), "[Build Reach] Local %s range set to %.1f blocks.",
		              blockActionReachReady.load(std::memory_order_acquire) ? "block" : "cursor", double(*value));
	else
		std::snprintf(text, sizeof(text), "[Build Reach] Off; vanilla block range restored.");
	Diagnostics::write("%s", text);
	notify(text);
}

bool handleEditorCommand(void* gui, void* client, const BuildContext& world, std::string_view input) {
	OwnedGameString message;
	const auto notify = [&](std::string_view text) { api.displayMessage(gui, message.assign(text)); };
	const HudSource source{client, world.level, world.player, world.dimension};
	if (!source.local() || !clickGuiReady.load(std::memory_order_acquire)) {
		notify("[Horion] Available only in the locally hosted world.");
		return true;
	}
	auto& state = *overlay;
	if (matchesCommand(input, ".bind") || matchesCommand(input, ".unbind") || input == ".config save") {
		const std::lock_guard lock(state.toolsMutex);
		if (input == ".config save") {
			notify(state.settings.save(state.tools, true) ? "[Horion] Config saved." : "[Horion] Config could not be saved.");
		} else {
			const bool clear = matchesCommand(input, ".unbind");
			notify("[Horion] " + bindModule(state.tools, clickFeatures(), input.substr(clear ? 7 : 5), clear));
		}
		return true;
	}
	if (matchesCommand(input, ".friend")) {
		notify("[Friends] " + NativePlayerTools::friendCommand(world, input.substr(7)));
		return true;
	}
	if (matchesCommand(input, ".inv")) {
		PlayerSettings settings;
		{
			const std::lock_guard<std::mutex> lock(state.toolsMutex);
			settings = state.tools.playerTools;
		}
		notify("[Player] " + std::string(NativePlayerTools::inventoryCommand(world, input.substr(4), settings)));
		return true;
	}
	if (matchesCommand(input, ".path") || matchesCommand(input, ".joe")) {
		const auto start = input.find_first_of(" \t");
		std::string answer;
		{
			const std::lock_guard<std::mutex> lock(state.toolsMutex);
			answer = NativeMovement::command(world, start == input.npos ? std::string_view{} : input.substr(start), state.tools.movement);
		}
		notify("[Movement] " + answer);
		return true;
	}
	if (input == ".wp" || input.substr(0, 4) == ".wp " || input == ".waypoint" || input.substr(0, 10) == ".waypoint ") {
		const auto start = input.find(' ');
		std::string answer;
		{
			const std::lock_guard<std::mutex> lock(state.toolsMutex);
			trackWaypoints(state, world);
			answer = state.waypoints.command(start == input.npos ? std::string_view{} : input.substr(start + 1), world);
		}
		notify("[Waypoints] " + answer);
		return true;
	}
	if (input == ".bh copy") {
		std::optional<ExportText> last;
		{
			const std::lock_guard<std::mutex> lock(state.mutex);
			if (state.lastExport && state.lastExport->source == source)
				last = state.lastExport;
		}
		if (last)
			exportText(state, source, last->prefix, std::move(last->text));
		else
			notify("[Horion] No text has been exported in this world yet.");
		return true;
	}
	input.remove_prefix(4);
	const auto trim = [](std::string_view text) { text.remove_prefix(std::min(text.find_first_not_of(' '), text.size())); return text; };
	input = trim(input);
	const auto verb = input.substr(0, input.find(' '));
	input = trim(input.substr(verb.size()));
	using Operation = ItemNbt::Operation;
	if (verb != "read" && verb != "save" && verb != "load" && verb != "give") {
		notify("[NBT] .nbt read/save [slot] | .nbt load [slot] [SNBT] | .nbt give [SNBT]");
		return true;
	}
	auto op = verb == "save" ? Operation::ReadFull : verb == "give" ? Operation::Give : Operation::Replace;
	if (verb == "read") {
		const std::lock_guard<std::mutex> lock(state.toolsMutex);
		op = state.tools.nbt.fullItemRead ? Operation::ReadFull : Operation::ReadTag;
	}
	std::optional<int> slot;
	if (op != Operation::Give && !input.empty() && input.front() != '{') {
		const auto word = input.substr(0, input.find(' '));
		int value = -1;
		const auto parsed = std::from_chars(word.data(), word.data() + word.size(), value);
		if (parsed.ec != std::errc{} || parsed.ptr != word.data() + word.size() || value < 0 || value >= 36) {
			notify("[NBT] Slot must be 0-35; omit it to use the selected hotbar slot.");
			return true;
		}
		slot = value;
		input = trim(input.substr(word.size()));
	}
	if (ItemNbt::isRead(op) && !input.empty()) {
		notify("[NBT] Usage: .nbt read/save [slot]");
		return true;
	}
	const auto error = queueItem(state, source, world, op, slot, input, "[NBT] ");
	if (!error.empty())
		notify("[NBT] " + error);
	return true;
}

void miscChatTick(Overlay& state, const BuildContext& world, const HudSource& source, const MiscSettings& misc,
                 bool playing, bool sneak, const std::optional<WorldPress>& press, void* sender, std::vector<std::string>& notices) {
	auto& run = state.miscRuntime;
	if (!(run.source == source)) { run = {}; run.source = source; }
	const bool sneakPressed = sneak && !std::exchange(run.sneak, sneak);
	const auto now = GetTickCount64();
	if (playing && misc[MiscModule::Teleport] && sender && (NativeWorldTools::miscAvailable() & miscBit(MiscModule::Teleport))) {
		if (run.warp && run.warpUntil <= now) run.warp.reset();
		if (press && press->aim.hit) {
			const auto& cell = press->aim.hit->block;
			if (NativeWorldTools::warpDestination(world, cell, misc.onlyHand)) {
				run.warp = cell; run.warpUntil = now + 15000;
				notices.emplace_back("[Teleport] Destination selected. Sneak to teleport.");
			} else run.warp.reset();
		} else if (sneakPressed && run.warp) {
			const auto cell = *std::exchange(run.warp, std::nullopt);
			if (const auto feet = NativeWorldTools::warpDestination(world, cell, misc.onlyHand)) {
				char command[128];
				std::snprintf(command, sizeof(command), "/tp @s %.1f %d %.1f", double(cell[0]) + .5, int(feet->y), double(cell[2]) + .5);
				OwnedGameString message;
				api.submitCommand(sender, message.assign(command));
			} else notices.emplace_back("[Teleport] Destination is no longer clear or loaded.");
		}
	} else if (!misc[MiscModule::Teleport] || !source.local()) run.warp.reset();

	const auto chat = repeatMessage(misc.chatText);
	if (playing && sender && misc[MiscModule::Spammer] && !chat.empty()) {
		const auto delay = 1000ULL * std::clamp(misc.repeatDelay, 1, 10);
		if (!run.repeatAt) run.repeatAt = now + delay;
		else if (now >= run.repeatAt) {
			run.repeatAt = now + delay;
			OwnedGameString message;
			api.originalChat(sender, message.assign(chat));
		}
	} else run.repeatAt = 0;
}

// The caller holds toolsMutex so reset, world change and native submission
// cannot race the queue acknowledgement or the ticking-area journal.
std::size_t sendConstructionBatch(Overlay& state, void* model, const ConstructionBatch& batch, bool persistentSave) {
	if (batch.commands.empty()) return 0;
	const bool area = batch.kind != ConstructionBatch::Kind::Build;
	const bool add = batch.kind == ConstructionBatch::Kind::AddArea;
	std::size_t sent = 0;
	if (!add || !persistentSave || state.settings.save(state.tools)) {
		if (area) Diagnostics::write("AutoBuilder: %s", batch.commands.front().c_str());
		OwnedGameString text;
		for (const auto& command : batch.commands) {
			NativeModManager::allowBuilderCommand(command, add ? std::string_view{batch.areaName} : std::string_view{});
			if (api.submitCommand(model, text.assign(command)) != 0) break;
			++sent;
		}
	}
	state.tools.commandsSent(batch, sent, GetTickCount64());
	if (area) {
		constructionTerrain.clear();
		if (persistentSave && (sent || add)) state.settings.save(state.tools);
	}
	return sent;
}

void constructionTick(void* player, void* client, const BuildContext& world) {
	const HudSource source{client, world.level, world.player, world.dimension};
	const auto now = GetTickCount64();
	auto& state = *overlay;
	std::optional<WorldPress> press;
	std::shared_ptr<ModelLease> sender;
	std::optional<ClipboardCopy> finishedCopy;
	bool menuOpen, undoPressed, redoPressed, jumpHeld, sneak;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		menuOpen = state.openOn.local();
		const bool ctrl = state.keysDown[VK_CONTROL] || state.keysDown[VK_LCONTROL] || state.keysDown[VK_RCONTROL];
		undoPressed = ctrl && state.keysDown['Z'];
		redoPressed = ctrl && state.keysDown['Y'];
		jumpHeld = state.keysDown[VK_SPACE];
		sneak = movementKeys(state.keysDown).sneak;
		if (state.worldPress && state.worldPress->source.client == client) {
			if (state.worldPress->source == source && !state.openOn.local() && now - state.worldPress->time <= 250)
				press = std::move(state.worldPress);
			state.worldPress.reset();
		}
		if (state.lastHud == source && state.fresh(now))
			sender = state.sender;
		if (state.clipboardCopy && state.clipboardCopy->source.client == client) {
			if (!(state.clipboardCopy->source == source))
				state.clipboardCopy.reset();
			else if (now >= state.clipboardCopy->deadline ||
			         state.clipboardCopy->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
				finishedCopy = std::exchange(state.clipboardCopy, std::nullopt);
			}
		}
	}
	const bool playable = source.local() && world.player == player;
	const bool canSend = playable && sender && sender->get() &&
	                     field<const void*>(sender->get(), Profile::screenModelClientOffset) == client;
	const bool playing = playable && !menuOpen && !state.survey && clickApi.mouseGrabbed(client);
	const bool processPress = press && playing;
	ConstructionFeedback feedback;
	bool interrupted = false;
	std::vector<std::string> notices;
	WorldToolSettings worldSettings;
	VisualSettings visualSettings;
	PlayerSettings playerSettings;
	MiscSettings misc;
	HudSettings hudSettings;
	{
		const std::lock_guard<std::mutex> lock(state.toolsMutex);
		state.tools.worldChanged(world);
		state.tools.updateUndoHotkeys(playing, undoPressed, redoPressed);
		if (canSend) {
			ConstructionBatch batch;
			const auto save = worldSaveKey(state, world);
			if (constructionProbeReady.load(std::memory_order_acquire)) {
				const auto* host = hostedLevel(api.base, world.localServer);
				const auto id = field<std::uint64_t>(player, Profile::actorUniqueIdOffset);
				batch = state.tools.nativeBatch(world, now, playing, [&](const ConstructionArea& bounds) {
					return constructionTerrain.request(host, id, world.dimension, bounds);
				}, save);
			} else if (playing) batch = state.tools.commandsForTick();
			if (!batch.commands.empty()) {
				NativeModManager::track(world, hostedLevel(api.base, world.localServer));
				interrupted = sendConstructionBatch(state, sender->get(), batch, !save.empty()) < batch.commands.size() &&
				              batch.kind == ConstructionBatch::Kind::Build;
			}
		}
		if (processPress) feedback = state.tools.rightClick(press->aim, canSend);
		if (playable)
			notices = state.tools.takeNotices();
		worldSettings = state.tools.worldTools;
		visualSettings = state.tools.visual;
		playerSettings = state.tools.playerTools;
		misc = state.tools.misc;
		hudSettings = state.tools.hud;
	}
	if (processPress && firstTrace(TraceBuildClick))
		Diagnostics::write("Construction: a right-button press reached LocalPlayer::normalTick.");
	if (interrupted) feedback.messages.emplace_back("[AutoBuilder] Build stopped before all commands were sent.");
	if (finishedCopy)
		feedback.messages.push_back(std::string(finishedCopy->prefix) + (takeClipboardResult(finishedCopy->result).ok ? "Copied to clipboard." :
		                            "Clipboard unavailable; keep Minecraft in the foreground and retry with .bh copy."));
	if (playable) {
		finishItem(state, source, feedback.messages);
		if (!feedback.clipboard.empty())
			exportText(state, source, "[AutoCords] ", std::move(feedback.clipboard));
		if (!feedback.itemSnbt.empty()) {
			const auto error = queueItem(state, source, world, ItemNbt::Operation::Give, {}, feedback.itemSnbt, "[AutoCords] ");
			if (!error.empty())
				feedback.messages.push_back("[AutoCords] " + error);
		}
	}
	if (processPress && feedback.restore && selectionApi.setPosition && selectionApi.setRotation) {
		selectionApi.setPosition(player, &feedback.restore->position);
		selectionApi.setRotation(player, &feedback.restore->view);
	}
	miscChatTick(state, world, source, misc, playing, sneak, press, canSend ? sender->get() : nullptr, feedback.messages);
	NativeWorldTools::tick(world, playing, jumpHeld, worldSettings, misc);
	if (playable)
		NativeVisual::tick(world, visualSettings, hudSettings, playerSettings);
	if (!notices.empty() || !feedback.messages.empty()) {
		auto* gui = field<void*>(client, Profile::clientGuiOffset);
		if (hasVtable(gui, Profile::guiDataVtable)) {
			OwnedGameString message;
			for (const auto& text : notices)
				api.displayMessage(gui, message.assign(text));
			for (const auto& text : feedback.messages)
				api.displayMessage(gui, message.assign(text));
		}
	}
}

void resetFollowPath(Overlay& state) {
	const std::lock_guard<std::mutex> lock(state.toolsMutex);
	state.tools.movement[MoveModule::FollowPath] = false;
	NativeMovement::configure(state.tools.movement);
}

void restoreSurvey(Overlay& state, const BuildContext& world, const HudSource& source) {
	const auto saved = std::exchange(state.survey, std::nullopt);
	if (!saved || !source.local() || !(saved->source == source) ||
	    !NativeWorldTools::warpDestination(world, saved->floor, false)) return;
	auto* player = const_cast<void*>(source.player);
	selectionApi.setPosition(player, &saved->origin.position);
	selectionApi.setRotation(player, &saved->origin.view);
}

void movementTick(void* client, const BuildContext& world) {
	auto& state = *overlay;
	const HudSource source{client, world.level, world.player, world.dimension};
	MovementInput input;
	bool menuOpen, menuOnHud, alt;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		menuOpen = state.openOn.local() || state.openRequested;
		menuOnHud = state.menuOnHud(source, GetTickCount64());
		if (!menuOpen) input = movementKeys(state.keysDown);
		alt = state.keysDown[VK_MENU] || state.keysDown[VK_LMENU] || state.keysDown[VK_RMENU];
	}
	MovementSettings settings;
	MiscSettings misc;
	{
		const std::lock_guard<std::mutex> lock(state.toolsMutex);
		settings = state.tools.movement;
		misc = state.tools.misc;
	}
	const bool playing = world.player && !menuOpen && clickApi.mouseGrabbed(client);
	const bool survey = misc[MiscModule::Freecam] && NativeMisc::creative(world) && selectionApi.setPosition && selectionApi.setRotation &&
	                    (NativeMovement::available() & moveBit(MoveModule::Spectator));
	if (state.survey && (!survey || !(state.survey->source == source))) {
		NativeMovement::releaseLocal(world, input);
		restoreSurvey(state, world, source);
		NativeMovement::configure(settings);
		return; // The original pose was just restored; sample it on the next tick.
	}
	if (survey && playing && !state.survey && field<std::uint8_t>(world.player, Profile::actorOnGroundOffset)) {
		if (auto floor = floorWorldCell(world.feet)) {
			--(*floor)[1];
			if (NativeWorldTools::warpDestination(world, *floor, false))
				state.survey = Survey{source, {field<Position>(world.player, Profile::playerPositionOffset),
				    field<ViewAngles>(world.player, Profile::playerPitchYawOffset)}, *floor};
		}
	}
	if (state.survey) {
		settings[MoveModule::Spectator] = true;
		NativeMovement::configure(settings);
	}
	NativeMisc::tick(world, playing && !state.survey, misc);
	const bool inventory = world.player && !menuOpen && !playing && alt && settings[MoveModule::InventoryMove] && NativeMovement::inventoryScreen(client);
	const auto result = NativeMovement::tick(world, playing || menuOnHud, inventory, input, settings);
	if (result.routeEnded) resetFollowPath(state);
	if (!result.notice.empty()) {
		auto* gui = field<void*>(client, Profile::clientGuiOffset);
		if (hasVtable(gui, Profile::guiDataVtable)) {
			OwnedGameString message;
			api.displayMessage(gui, message.assign("[Movement] " + std::string(result.notice)));
		}
	}
}

void playerToolsTick(void* client, const BuildContext& world) {
	auto& state = *overlay;
	bool menuOpen, freshAim, left, right;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		menuOpen = state.openOn.local() || state.openRequested;
		left = state.buttonsDown[1]; right = state.buttonsDown[2];
		freshAim = state.canOpen && state.lastHud == HudSource{client, world.level, world.player, world.dimension} &&
		           GetTickCount64() - state.lastFrame <= 250;
	}
	PlayerSettings settings;
	CombatSettings combat;
	{
		const std::lock_guard<std::mutex> lock(state.toolsMutex);
		settings = state.tools.playerTools;
		combat = state.tools.combat;
	}
	const bool playing = !menuOpen && !state.survey && clickApi.mouseGrabbed(client);
	const auto text = NativePlayerTools::clientTick(world, playing, freshAim, settings);
	NativeCombat::tick(world, playing && freshAim, left, right, combat);
	if (!text.empty()) {
		auto* gui = field<void*>(client, Profile::clientGuiOffset);
		if (hasVtable(gui, Profile::guiDataVtable)) {
			OwnedGameString message;
			api.displayMessage(gui, message.assign("[Player] " + std::string(text)));
		}
	}
}

using ServerTick = int(__thiscall*)(void*);
ServerTick originalServerTick = nullptr;
int __fastcall onHostedPlayerTick(void* player, void*) {
	if (!isStopping() && constructionProbeReady.load(std::memory_order_acquire) && hasVtable(player, Profile::serverPlayerVtable)) {
		const auto* region = field<const void*>(player, Profile::playerRegionOffset);
		const auto* dimension = hasVtable(region, Profile::blockSourceVtable) ? field<const void*>(region, Profile::modBlockSourceDimension) : nullptr;
		const auto* level = field<const void*>(player, Profile::actorLevelOffset);
		if (dimension && field<const void*>(dimension, Profile::dimensionLevelOffset) == level)
			constructionTerrain.observe(level, field<std::uint64_t>(player, Profile::actorUniqueIdOffset),
			    field<int>(dimension, Profile::constructionDimensionIdOffset), [&](const auto& bounds) {
				return NativeWorldTools::constructionReadiness(dimension, bounds);
			});
	}
	const int result = originalServerTick(player);
	if (!isStopping() && hasVtable(player, Profile::serverPlayerVtable)) {
		try {
			if (!ItemNbt::serverTick(player)) NativePlayerTools::serverTick(player);
		} catch (...) {
			Diagnostics::write("Exception during a hosted player inventory tick.");
		}
	}
	return result;
}

void __fastcall onLocalTick(void* player, void*) {
	selectionApi.originalTick(player);
	if (isStopping() || !localTickReady.load(std::memory_order_acquire) || !hasVtable(player, Profile::localPlayerVtable))
		return;
	auto* client = field<void*>(player, Profile::playerClientOffset);
	if (!hasVtable(client, Profile::clientInstanceVtable)) return;
	const auto world = currentContext(client);
	if (constructionReady.load(std::memory_order_acquire)) {
		try {
			constructionTick(player, client, world);
		} catch (...) {
			Diagnostics::write("Construction: exception during LocalPlayer::normalTick.");
		}
	}
	if ((NativeMovement::available() || NativeMisc::available()) && world.player == player) {
		try {
			auto updated = world;
			// Construction may have restored a pose during this tick.
			updated.feet = field<Position>(player, Profile::playerPositionOffset);
			updated.feet.y = field<float>(player, Profile::playerFeetYOffset);
			movementTick(client, updated);
		} catch (...) {
			Diagnostics::write("Movement: exception during LocalPlayer::normalTick.");
		}
	}
	if ((NativePlayerTools::available() || NativeCombat::available()) && world.player == player) {
		try { playerToolsTick(client, world); }
		catch (...) { Diagnostics::write("Player: exception during the local player tick."); }
	}
}

struct ScreenSize {
	float width, height;
	bool usable() const {
		return std::isfinite(width) && std::isfinite(height) && width >= 1.f && height >= 1.f;
	}
};

void renderClickGui(void* view, void* ctx) {
	if (!hasVtable(ctx, Profile::uiContextVtable)) {
		if (firstTrace(TraceRenderContext))
			Diagnostics::write("Render: unexpected UI context vtable RVA=%08lX.", vtableRva(ctx));
		return;
	}
	const auto* scene = field<const void*>(ctx, Profile::uiContextSceneOffset);
	if (!hasVtable(scene, Profile::uiSceneVtable) || field<const void*>(scene, Profile::uiSceneViewOffset) != view) {
		if (firstTrace(TraceRenderScene))
			Diagnostics::write("Render: skipped a scene without a matching view (vtable RVA=%08lX).", vtableRva(scene));
		return;
	}
	const auto* controller = field<const void*>(view, Profile::uiViewControllerOffset);
	if (!hasVtable(controller, Profile::hudControllerVtable)) {
		if (firstTrace(TraceNonHud))
			Diagnostics::write("Render: non-HUD scene skipped (controller vtable RVA=%08lX).", vtableRva(controller));
		return;
	}
	if (firstTrace(TraceHud))
		Diagnostics::write("Render: HUD controller recognized.");
	auto* client = field<void*>(ctx, Profile::uiContextClientOffset);
	if (!hasVtable(client, Profile::clientInstanceVtable)) {
		if (firstTrace(TraceRenderClient))
			Diagnostics::write("Render: unexpected ClientInstance vtable RVA=%08lX.", vtableRva(client));
		return;
	}
	const auto* gui = field<const void*>(client, Profile::clientGuiOffset);
	const bool fontAvailable = field<const void*>(ctx, Profile::uiContextFontOffset) != nullptr;
	if (!hasVtable(gui, Profile::guiDataVtable) || !fontAvailable) {
		if (firstTrace(TraceFont))
			Diagnostics::write("Render: missing GuiData or font (GuiData vtable RVA=%08lX, font=%d).", vtableRva(gui), int(fontAvailable));
		return;
	}
	const auto raw = field<ScreenSize>(gui, Profile::guiRawSizeOffset);
	const auto scaled = field<ScreenSize>(gui, Profile::guiScaledSizeOffset);
	if (!raw.usable() || !scaled.usable()) {
		if (firstTrace(TraceViewport))
			Diagnostics::write("Render: dimensions not usable (raw %.1fx%.1f, UI %.1fx%.1f).", raw.width, raw.height, scaled.width, scaled.height);
		return;
	}
	const auto world = currentContext(client);
	const HudSource source{client, world.level, world.player, world.dimension};
	const bool canOpen = source.local() && clickApi.mouseGrabbed(client);
	if (source.local() && firstTrace(TraceHudReady))
		Diagnostics::write("Render: local HUD ready; mouse grabbed=%d; UI %.0fx%.0f.", int(canOpen), scaled.width, scaled.height);
	auto& state = *overlay;
	const auto now = GetTickCount64();
	const bool worldTools = constructionReady.load(std::memory_order_acquire);
	const auto aim = worldTools ? sampleAim(world, true) : BuildAim{};
	const auto model = source.local() && worldTools ? hudModel(controller, client) : ModelRef{};
	if (worldTools && source.local() && firstTrace(TraceSender))
		Diagnostics::write("HUD command sender available=%d.", int(model.model != nullptr));
	HudSettings hud;
	CompassSettings compass;
	bool suppressVanilla = false;
	{
		const std::lock_guard<std::mutex> lock(state.toolsMutex);
		state.tools.worldChanged(world);
		hud = state.tools.hud;
		compass = state.tools.compass;
		suppressVanilla = state.tools.shouldBlockVanillaClick(aim);
	}
	std::shared_ptr<ModelLease> retired;
	MenuInput input{};
	std::string typed;
	bool drawMenu;
	int menuHotbar = -1;
	HudSample sample{scaled.width, scaled.height, canOpen,
	                 source.local() ? field<Position>(world.player, Profile::playerPositionOffset) : Position{}};
	std::array<HudNav, 16> hudKeys{};
	std::array<MenuKeyPress, 32> keyPresses;
	std::size_t hudCount = 0;
	std::string_view hudClick;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		if (isStopping())
			return;
		if (!(state.lastHud == source)) {
			state.worldPress.reset();
			mobPickPending.store(false, std::memory_order_release);
			state.leftClicks = {}; state.rightClicks = {};
			state.hudKeyCount = 0; state.hudClick = {}; state.hudHits.clear();
			state.keyPressCount = 0;
			state.fpsSince = now; state.fps = state.frames = 0;
		}
		state.lastHud = source;
		state.lastHudScene = scene;
		state.lastFrame = now;
		state.canOpen = canOpen;
		state.lastAim = aim;
		state.suppressVanillaRight = suppressVanilla;
		if (!model.model)
			retired = std::move(state.sender);
		else if (!state.sender || !state.sender->matches(model))
			retired = std::exchange(state.sender, std::make_shared<ModelLease>(model));
		drawMenu = state.interactive(now) && !state.closeRequested;
		input.keyCount = std::exchange(state.keyPressCount, 0);
		std::copy_n(state.keyPresses.begin(), input.keyCount, keyPresses.begin());
		input.keys = keyPresses.data();
		state.toUiX = scaled.width / raw.width; state.toUiY = scaled.height / raw.height;
		state.hudTabActive = !drawMenu && canOpen && hud.enabled && hud.tabGui;
		++state.frames;
		if (now - state.fpsSince >= 500) {
			state.fps = static_cast<unsigned>(1000ull * state.frames / (now - state.fpsSince));
			state.frames = 0; state.fpsSince = now;
		}
		sample.fps = state.fps;
		sample.leftCps = state.leftClicks.count(now); sample.rightCps = state.rightClicks.count(now);
		sample.keys = {state.keysDown['W'], state.keysDown['A'], state.keysDown['S'], state.keysDown['D'], state.keysDown[VK_SPACE]};
		hudCount = std::exchange(state.hudKeyCount, 0);
		std::copy_n(state.hudKeys.begin(), hudCount, hudKeys.begin());
		hudClick = std::exchange(state.hudClick, {});
		if (drawMenu || canOpen) state.hudHits.clear();
		if (drawMenu) {
			menuHotbar = state.menuHotbar;
			const bool click = state.leftPressed || state.rightPressed;
			input.width = scaled.width;
			input.height = scaled.height;
			input.mouseX = (click ? state.clickX : state.mouseX) * scaled.width / raw.width;
			input.mouseY = (click ? state.clickY : state.mouseY) * scaled.height / raw.height;
			input.leftPressed = state.leftPressed;
			input.rightPressed = state.rightPressed;
			input.leftDown = state.buttonsDown[1];
			input.wheel = state.wheel;
			typed.assign(state.typed.data(), state.typedCount);
			if (state.editPaste.valid() && state.editPaste.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
				const auto text = takeClipboardResult(state.editPaste);
				if (text.ok && state.editing && state.textSession == state.pasteSession)
					typed.append(text.text.substr(0, text.text.find_first_of("\r\n")));
			}
			state.clearInput();
		}
	}
	GameCanvas canvas(ctx);
	const auto features = clickFeatures();
	if (!drawMenu) {
		if (!source.local()) return;
		const auto graphics = NativeVisual::snapshot(world);
		sample.armor = graphics.armor;
		HudResult hudResult;
		VisualSettings visual;
		std::vector<Waypoint> points;
		{
			const std::lock_guard<std::mutex> lock(state.toolsMutex);
			visual = state.tools.visual;
			if (state.waypoints.inWorld(world) && (visual.waypoints || (compass.enabled && compass.showWaypoints)))
				points = state.waypoints.points();
		}
		bool sceneDrawn = false, compassDrawn = false;
		if (canOpen) {
			const auto yaw = field<ViewAngles>(world.player, Profile::playerPitchYawOffset).yaw;
			sceneDrawn = drawVisualScene(canvas, visual, world, yaw, scaled.width, scaled.height, now, graphics.camera,
			                             graphics.actors, graphics.blocks, points);
			compassDrawn = drawCompass(canvas, compass, scaled.width, scaled.height, yaw, world, points);
			if (const auto point = NativeCombat::marker(world)) {
				if (const auto screen = projectPoint(graphics.camera, *point, scaled.width, scaled.height);
				    screen && screen->x > 4 && screen->x < scaled.width - 4 && screen->y > 4 && screen->y < scaled.height - 4) {
					canvas.rectangle({screen->x - 3, screen->y - .5f, 6, 1}, {.95f, .7f, .15f});
					canvas.rectangle({screen->x - .5f, screen->y - 3, 1, 6}, {.95f, .7f, .15f});
					sceneDrawn = true;
				}
			}
		}
		{
			const std::lock_guard<std::mutex> lock(state.toolsMutex);
			hudResult = state.hudWidget.draw(canvas, state.tools, features, sample, hudKeys.data(), hudCount, hudClick);
			if (canOpen) {
				const auto keys = applyModuleKeys(state.tools, features, input.keys, input.keyCount);
				hudResult.changed |= keys.changed;
				hudResult.toggleMenu |= keys.toggleMenu;
			}
			if (hudResult.changed) {
				publishToolSettings(state.tools, features, source.local());
				state.settings.save(state.tools);
			}
		}
		{
			const std::lock_guard<std::mutex> lock(state.mutex);
			if (state.lastHud == source && state.lastFrame == now) {
				state.hudHits = std::move(hudResult.hits);
				if (hudResult.toggleMenu && canOpen && !state.openOn.local()) state.openRequested = true;
			}
		}
		if (sceneDrawn || compassDrawn || hudResult.drawn) canvas.flush();
		return;
	}
	input.text = typed;
	input.world = world;
	bool editing, capturesKeys, close;
	std::size_t textSession;
	std::string copiedText;
	NativeWorldTools::restoreHotbar(client, world, menuHotbar);
	{
		const std::scoped_lock lock(state.drawMutex, state.toolsMutex);
		const auto keys = !state.menu.capturesKeys() ? applyModuleKeys(state.tools, features, input.keys, input.keyCount) : HudResult{};
		state.menu.draw(canvas, input, state.tools, aim, features);
		publishToolSettings(state.tools, features, source.local());
		editing = state.menu.editing();
		capturesKeys = state.menu.capturesKeys();
		textSession = state.menu.textSession();
		copiedText = state.menu.takeCopiedText();
		close = state.menu.takeCloseRequest() || keys.toggleMenu;
		canvas.flush();
	}
	if (!copiedText.empty()) Clipboard::copy(std::move(copiedText));
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		state.editing = editing && state.openOn == source;
		state.capturesKeys = capturesKeys && state.openOn == source;
		state.textSession = textSession;
		if (close && state.openOn == source) state.closeRequested = true;
	}
	if (firstTrace(TraceDrawn))
		Diagnostics::write("ClickGUI: first frame submitted to the HUD renderer.");
}

int __fastcall onScreenRender(void* view, void*, void* ctx) {
	const int result = clickApi.originalRender(view, ctx);
	if (!isStopping() && clickGuiReady.load(std::memory_order_acquire)) {
		if (firstTrace(TraceRender))
			Diagnostics::write("Native screen render callback reached.");
		try {
			renderClickGui(view, ctx);
		} catch (...) {
			const std::lock_guard<std::mutex> lock(overlay->mutex);
			overlay->closeRequested = true;
			Diagnostics::write("ClickGUI: exception while drawing.");
		}
	}
	return result;
}

void updateClickGui(void* client) {
	auto& state = *overlay;
	const auto now = GetTickCount64();
	std::shared_ptr<ModelLease> retired;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		if (state.lastHud.client == client && !state.fresh(now)) {
			retired = std::move(state.sender);
			state.worldPress.reset();
		}
		if (state.openOn.client != client && !(state.openRequested && state.lastHud.client == client))
			return;
	}
	if (!hasVtable(client, Profile::clientInstanceVtable))
		return;
	const auto world = currentContext(client);
	const HudSource source{client, world.level, world.player, world.dimension};
	const bool grabbed = source.local() && clickApi.mouseGrabbed(client);
	bool release = false, restore = false, closed = false;
	int menuHotbar = -1;
	std::string finishingText;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		const bool liveHud = state.lastHud == source && state.fresh(now);
		if (state.openRequested && state.lastHud.client == client) {
			state.openRequested = false;
			if (!state.openOn.local() && liveHud && state.canOpen && grabbed) {
				state.openOn = source;
				state.closeRequested = false;
				state.editing = state.capturesKeys = false;
				state.menuHotbar = NativeWorldTools::selectedHotbar(world);
				state.worldPress.reset();
				state.clearInput();
				Diagnostics::write("ClickGUI opened on client update.");
			} else {
				Diagnostics::write("ClickGUI open rejected at client update: recent HUD=%d; mouse grabbed=%d.",
				                   int(liveHud), int(grabbed));
			}
		}
		if (state.openOn.client != client)
			return;
		if (state.closeRequested || !liveHud || !(state.openOn == source)) {
			restore = state.releasedMouse && liveHud && state.openOn == source && !grabbed;
			state.releasedMouse = false;
			Diagnostics::write("ClickGUI closed: %s.", state.closeRequested ? "requested" : "HUD or world changed");
			closed = true;
			finishingText.assign(state.typed.data(), state.typedCount);
			state.openOn = {};
			state.closeRequested = false;
			state.editing = state.capturesKeys = false;
			state.editPaste = {};
			if (state.lastHud == source) menuHotbar = state.menuHotbar;
			state.menuHotbar = -1;
			state.clearInput();
		} else {
			menuHotbar = state.menuHotbar;
			release = grabbed;
			state.releasedMouse |= release;
		}
	}
	NativeWorldTools::restoreHotbar(client, world, menuHotbar);
	if (closed) {
		const std::scoped_lock lock(state.drawMutex, state.toolsMutex);
		state.menu.close(finishingText);
		state.settings.save(state.tools);
	}
	if (restore)
		clickApi.grabMouse(client);
	else if (release)
		clickApi.releaseMouse(client);
}

void finishClientShutdown(void* client) {
	auto& state = *overlay;
	HudSource opened;
	MovementInput input;
	std::array<char, 256> finishingText;
	std::size_t typedCount = 0;
	bool restoreMouse = false;
	std::shared_ptr<ModelLease> retired;
	{
		const std::lock_guard<std::mutex> lock(state.mutex);
		if (state.cleanupStarted || (state.openOn.client && state.openOn.client != client))
			return;
		state.cleanupStarted = true;
		opened = std::exchange(state.openOn, {});
		typedCount = state.typedCount;
		std::copy_n(state.typed.begin(), typedCount, finishingText.begin());
		input = movementKeys(state.keysDown);
		restoreMouse = state.releasedMouse && state.fresh(GetTickCount64());
		retired = std::move(state.sender);
	}
	if (opened.client) {
		const std::scoped_lock lock(state.drawMutex, state.toolsMutex);
		state.menu.close({finishingText.data(), typedCount});
	}
	if (hasVtable(client, Profile::clientInstanceVtable)) {
		const auto world = currentContext(client);
		if (retired && world.level && field<const void*>(retired->get(), Profile::screenModelClientOffset) == client) {
			const std::lock_guard lock(state.toolsMutex);
			state.tools.worldChanged(world);
			const auto save = worldSaveKey(state, world);
			const auto cleanup = state.tools.nativeBatch(world, GetTickCount64(), false, {}, save);
			sendConstructionBatch(state, retired->get(), cleanup, !save.empty());
		}
		NativeMovement::releaseLocal(world, input);
		restoreSurvey(state, world, {client, world.level, world.player, world.dimension});
		if (restoreMouse && opened == HudSource{client, world.level, world.player, world.dimension} && !clickApi.mouseGrabbed(client))
			clickApi.grabMouse(client);
		retired.reset();
		try {
			auto* gui = field<void*>(client, Profile::clientGuiOffset);
			if (world.level && hasVtable(gui, Profile::guiDataVtable)) {
				OwnedGameString text;
				api.displayMessage(gui, text.assign("[Horion] Uninjected."));
			}
		} catch (...) { Diagnostics::write("Could not show the native unload notice."); }
	}
	SetEvent(clientStopped);
}

int __fastcall onClientUpdate(void* client, void*, const void* args) {
	const int result = clickApi.originalUpdate(client, args);
	if (clickGuiReady.load(std::memory_order_acquire)) {
		if (firstTrace(TraceUpdate))
			Diagnostics::write("Native client update callback reached.");
		try {
			if (isStopping())
				finishClientShutdown(client);
			else {
				const bool updateClocks = timeScaleReady.load(std::memory_order_acquire) && requestedTickRate.load(std::memory_order_relaxed);
				const bool trackView = skyReady.load(std::memory_order_acquire) || zoomReady.load(std::memory_order_acquire) || NativeVisual::available().day || updateClocks;
				const bool trackMovement = NativeMovement::available() != 0;
				const bool trackPlayer = NativePlayerTools::available() != 0;
				const bool trackMisc = NativeMisc::available() != 0;
				updateClickGui(client);
				if (hasVtable(client, Profile::clientInstanceVtable)) {
					const auto world = currentContext(client);
					NativeModManager::track(world, world.level ? hostedLevel(api.base, world.localServer) : nullptr);
					SchematicQueueResult schematic;
					{
						const std::lock_guard<std::mutex> lock(overlay->toolsMutex);
						trackWaypoints(*overlay, world);
						overlay->tools.worldChanged(world);
						overlay->tools.useWideFill((NativeModManager::available().available & gameModBit(GameMod::Fill)) != 0);
						schematic = SchematicImport::tick(overlay->tools, world, overlay->schematicPicker);
					}
					if (schematic.queued) {
						const std::lock_guard<std::mutex> lock(overlay->mutex);
						if (overlay->openOn == HudSource{client, world.level, world.player, world.dimension}) overlay->closeRequested = true;
					}
					if (!schematic.message.empty()) {
						Diagnostics::write("%s", schematic.message.c_str());
						auto* gui = field<void*>(client, Profile::clientGuiOffset);
						if (hasVtable(gui, Profile::guiDataVtable)) {
							OwnedGameString text;
							api.displayMessage(gui, text.assign(schematic.message));
						}
					}
					if (trackMisc) NativeMisc::track(world);
					const bool grabbed = clickApi.mouseGrabbed(client);
					if (trackView) {
						presentedLevel.store(world.level, std::memory_order_release);
						NativeVisual::trackLevel(world.level);
						if (updateClocks) refreshLocalClocks(client, world);
						if (!grabbed) zoomHeld.store(false, std::memory_order_relaxed);
					}
					if (trackMovement || trackPlayer) {
						bool menuOpen, menuOnHud;
						{
							const std::lock_guard<std::mutex> lock(overlay->mutex);
							menuOpen = overlay->openOn.local() || overlay->openRequested;
							const HudSource source{client, world.level, world.player, world.dimension};
							menuOnHud = overlay->menuOnHud(source, GetTickCount64());
						}
						if (trackMovement && NativeMovement::trackLocal(world, (grabbed && !menuOpen) || menuOnHud)) resetFollowPath(*overlay);
						if (trackPlayer) NativePlayerTools::trackLocal(world, grabbed && !menuOpen);
					}
				}
			}
		} catch (...) {
			const std::lock_guard<std::mutex> lock(overlay->mutex);
			overlay->closeRequested = true;
			Diagnostics::write("ClickGUI: exception during client update.");
		}
	}
	return result;
}

bool isSupportedImage(const std::uint8_t* base) {
	const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
	if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < sizeof(IMAGE_DOS_HEADER) ||
	    dos->e_lfanew > Profile::textRva - sizeof(IMAGE_NT_HEADERS32)) {
		Diagnostics::write("Invalid DOS header in the host image.");
		return false;
	}
	const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
	    nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER32) ||
	    nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC || nt->FileHeader.NumberOfSections == 0 ||
	    static_cast<std::size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) +
	        sizeof(IMAGE_SECTION_HEADER) * nt->FileHeader.NumberOfSections > Profile::textRva) {
		Diagnostics::write("Invalid or unsupported host PE headers; expected PE32/x86.");
		return false;
	}
	Diagnostics::write("Host PE32/x86: timestamp=0x%08lX; SizeOfImage=0x%08lX.",
	                   nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
	bool compatible = true;
	if (nt->FileHeader.TimeDateStamp != Profile::timestamp) {
		Diagnostics::write("PE timestamp mismatch: expected 0x%08X for Minecraft 1.16.40.02 x86.", Profile::timestamp);
		compatible = false;
	}
	if (nt->OptionalHeader.SizeOfImage < Profile::nativeDataEnd) {
		Diagnostics::write("Host PE does not cover the profile's data RVAs through 0x%08X.", Profile::nativeDataEnd - 1);
		compatible = false;
	}
	const auto* section = IMAGE_FIRST_SECTION(nt);
	for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
		if (std::memcmp(section[i].Name, ".text\0\0", IMAGE_SIZEOF_SHORT_NAME) == 0) {
			if (section[i].VirtualAddress != Profile::textRva || section[i].Misc.VirtualSize != Profile::textSize ||
			    !(section[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) {
				Diagnostics::write("PE .text mismatch: RVA=0x%08lX, virtual size=0x%08lX; expected executable .text at 0x%08X, size 0x%08X.",
				                   section[i].VirtualAddress, section[i].Misc.VirtualSize, Profile::textRva, Profile::textSize);
				return false;
			}
			return compatible;
		}
	}
	Diagnostics::write("Host PE has no .text section.");
	return false;
}

bool matches(const std::uint8_t* base, const Profile::Signature& signature) {
	const auto pattern = signature.bytes;
	const auto byteCount = (pattern.size() + 1) / 3;
	if (!base || pattern.empty() || (pattern.size() + 1) % 3 || signature.rva < Profile::textRva || byteCount > Profile::textSize ||
	    signature.rva - Profile::textRva > Profile::textSize - byteCount)
		return false;
	for (std::size_t i = 0; i < byteCount; ++i) {
		const auto j = i * 3;
		if (!matchesSignatureByte(base[signature.rva + i], pattern[j], pattern[j + 1]))
			return false;
	}
	return true;
}

template <typename Fn>
Fn bind(const Profile::Signature& signature) {
	return reinterpret_cast<Fn>(api.base + signature.rva);
}

void logMinHookError(const char* operation, MH_STATUS status) {
	Diagnostics::write("%s: %s", operation, MH_StatusToString(status));
}

void installWin32CraftCursor(HMODULE host) {
	const auto& signature = Profile::uiSceneShowingMenu;
	if (!matches(api.base, signature) ||
	    field<const void*>(api.base + Profile::uiSceneVtable, Profile::uiSceneShowingMenuSlot * sizeof(void*)) != api.base + signature.rva) {
		Diagnostics::write("ClickGUI: Win32Craft cursor check did not match UIScene::isShowingMenu.");
		return;
	}
	auto* target = const_cast<std::uint8_t*>(api.base + signature.rva);
	void* original = nullptr;
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&onWin32CraftSceneMenu), &original); status != MH_OK) {
		logMinHookError("ClickGUI Win32Craft cursor hook", status);
		return;
	}
	clickApi.win32Craft = host;
	clickApi.originalSceneMenu = reinterpret_cast<decltype(clickApi.originalSceneMenu)>(original);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("ClickGUI Win32Craft cursor hook", status);
		return;
	}
	Diagnostics::write("ClickGUI: Win32Craft cursor hook installed.");
}

bool installClickGui(HMODULE win32Craft) {
	for (const auto& signature : {Profile::renderScreenView, Profile::updateClient, Profile::feedKey, Profile::feedMouse,
	                              Profile::drawDebugText, Profile::flushUiText, Profile::fillUiRectangle, Profile::measureUiText,
	                              Profile::isMouseGrabbed, Profile::grabMouse, Profile::releaseMouse}) {
		if (!matches(api.base, signature)) {
			Diagnostics::write("ClickGUI signature mismatch at RVA %08X.", signature.rva);
			return false;
		}
	}
	const auto isSlot = [](std::uint32_t table, unsigned index, const Profile::Signature& method) {
		const bool matches = field<const void*>(api.base + table, index * sizeof(void*)) == api.base + method.rva;
		if (!matches)
			Diagnostics::write("ClickGUI vtable RVA=%08X slot=%u did not match method RVA=%08X.", table, index, method.rva);
		return matches;
	};
	if (!isSlot(Profile::uiContextVtable, 1, Profile::measureUiText) ||
	    !isSlot(Profile::uiContextVtable, 4, Profile::drawDebugText) ||
	    !isSlot(Profile::uiContextVtable, 6, Profile::flushUiText) ||
	    !isSlot(Profile::uiContextVtable, 13, Profile::fillUiRectangle) ||
	    !isSlot(Profile::clientInstanceVtable, 17, Profile::updateClient) ||
	    !isSlot(Profile::clientInstanceVtable, 133, Profile::isMouseGrabbed) ||
	    !isSlot(Profile::clientInstanceVtable, 261, Profile::grabMouse) ||
	    !isSlot(Profile::clientInstanceVtable, 262, Profile::releaseMouse)) {
		return false;
	}

	auto state = std::make_unique<Overlay>();
	const auto folder = win32Craft ? desktopSettingsFolder(DesktopHost::Win32Craft) : Diagnostics::localDataFolder();
	state->settings.load(folder, state->tools);
	if (win32Craft) {
		state->schematicPicker = &SchematicImport::pickDesktopFile;
		state->waypoints = WaypointList(folder);
	}
	state->waypointStorageBound = matches(api.base, Profile::serverLevelIndirection) && matches(api.base, Profile::serverLevelStorageUse) &&
	    matches(api.base, Profile::dbStorageSnapshot) && matches(api.base, Profile::dbStoragePathRead) &&
	    isSlot(Profile::serverLevelVtable, Profile::serverLevelStorageSlot, Profile::serverLevelStorageUse) &&
	    isSlot(Profile::dbStorageVtable, Profile::dbStorageSnapshotSlot, Profile::dbStorageSnapshot);
	Diagnostics::write("Waypoints: world save path %s; storage: %s.", state->waypointStorageBound ? "verified" : "unavailable",
	                   win32Craft ? "Win32Craft Horion folder" : Diagnostics::localDataFolder().empty() ? "session" : "package LocalState");
	clickApi.measureText = bind<decltype(clickApi.measureText)>(Profile::measureUiText);
	clickApi.drawText = bind<decltype(clickApi.drawText)>(Profile::drawDebugText);
	clickApi.flushText = bind<decltype(clickApi.flushText)>(Profile::flushUiText);
	clickApi.fillRect = bind<decltype(clickApi.fillRect)>(Profile::fillUiRectangle);
	clickApi.mouseGrabbed = bind<decltype(clickApi.mouseGrabbed)>(Profile::isMouseGrabbed);
	clickApi.grabMouse = bind<decltype(clickApi.grabMouse)>(Profile::grabMouse);
	clickApi.releaseMouse = bind<decltype(clickApi.releaseMouse)>(Profile::releaseMouse);

	std::array<void*, 4> targets{};
	std::size_t created = 0;
	const auto makeHook = [&](const Profile::Signature& signature, auto detour, auto& callback) {
		auto* target = const_cast<std::uint8_t*>(api.base + signature.rva);
		void* original = nullptr;
		const auto status = HookLifetime::create(target, reinterpret_cast<void*>(detour), &original);
		if (status != MH_OK) {
			Diagnostics::write("ClickGUI MH_CreateHook at RVA=%08X: %s", signature.rva, MH_StatusToString(status));
			return false;
		}
		callback = reinterpret_cast<std::remove_reference_t<decltype(callback)>>(original);
		targets[created++] = target;
		return true;
	};
	if (!makeHook(Profile::renderScreenView, &onScreenRender, clickApi.originalRender) ||
	    !makeHook(Profile::updateClient, &onClientUpdate, clickApi.originalUpdate) ||
	    !makeHook(Profile::feedKey, &onKeyFeed, clickApi.originalKey) ||
	    !makeHook(Profile::feedMouse, &onMouseFeed, clickApi.originalMouse)) {
		for (std::size_t i = 0; i < created; ++i)
			MH_RemoveHook(targets[i]);
		return false;
	}
	for (auto* target : targets) {
		if (const auto status = MH_QueueEnableHook(target); status != MH_OK) {
			logMinHookError("ClickGUI MH_QueueEnableHook", status);
			for (auto* item : targets)
				MH_RemoveHook(item);
			return false;
		}
	}
	if (const auto status = MH_ApplyQueued(); status != MH_OK) {
		logMinHookError("ClickGUI MH_ApplyQueued", status);
		// In case any callback is already in flight, leave its trampoline
		// valid. It only forwards to Minecraft while clickGuiReady is false.
		for (auto* target : targets)
			MH_QueueDisableHook(target);
		MH_ApplyQueued();
		return false;
	}
	overlay = state.release();
	clickGuiReady.store(true, std::memory_order_release);
	if (win32Craft) installWin32CraftCursor(win32Craft);
	return true;
}

bool installLocalTick() {
	const auto& signature = Profile::localPlayerTick;
	if (!matches(api.base, signature) ||
	    field<const void*>(api.base + Profile::localPlayerVtable, Profile::localPlayerTickSlot * sizeof(void*)) != api.base + signature.rva) {
		Diagnostics::write("LocalPlayer::normalTick signature or vtable mismatch.");
		return false;
	}
	void* original = nullptr;
	auto* tick = const_cast<std::uint8_t*>(api.base + signature.rva);
	if (const auto status = HookLifetime::create(tick, reinterpret_cast<void*>(&onLocalTick), &original); status != MH_OK) {
		logMinHookError("Local player tick hook", status);
		return false;
	}
	selectionApi.originalTick = reinterpret_cast<decltype(selectionApi.originalTick)>(original);
	if (const auto status = MH_EnableHook(tick); status != MH_OK) {
		logMinHookError("Local player tick hook", status);
		return false;
	}
	localTickReady.store(true, std::memory_order_release);
	return true;
}

bool installHostedPlayerTick() {
	const auto& signature = Profile::serverPlayerTick;
	if (!matches(api.base, signature) ||
	    field<const void*>(api.base + Profile::serverPlayerVtable, Profile::serverTickSlot * sizeof(void*)) != api.base + signature.rva) return false;
	void* original = nullptr;
	auto* target = const_cast<std::uint8_t*>(api.base + signature.rva);
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&onHostedPlayerTick), &original); status != MH_OK) {
		logMinHookError("Hosted player tick hook", status);
		return false;
	}
	originalServerTick = reinterpret_cast<ServerTick>(original);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("Hosted player tick hook", status);
		return false;
	}
	return true;
}

bool installConstruction() {
	for (const auto& signature : {Profile::renderBlockSelection, Profile::selectionScreenContextLoad, Profile::tessellateBox, Profile::flushWorldTessellator,
	                              Profile::regionGetBlock}) {
		if (!matches(api.base, signature)) {
			Diagnostics::write("Construction signature mismatch at RVA %08X.", signature.rva);
			return false;
		}
	}
	selectionApi.getBlock = bind<decltype(selectionApi.getBlock)>(Profile::regionGetBlock);
	selectionApi.tessellate = bind<decltype(selectionApi.tessellate)>(Profile::tessellateBox);
	selectionApi.flush = api.base + Profile::flushWorldTessellator.rva;
	if (matches(api.base, Profile::playerSelectedItem) && matches(api.base, Profile::isItemStackEmpty)) {
		selectionApi.selectedItem = bind<decltype(selectionApi.selectedItem)>(Profile::playerSelectedItem);
		selectionApi.stackEmpty = bind<decltype(selectionApi.stackEmpty)>(Profile::isItemStackEmpty);
	} else {
		Diagnostics::write("Construction: selected-item lookup unavailable; set Block manually.");
	}
	if (matches(api.base, Profile::setLocalPlayerPosition) && matches(api.base, Profile::setPlayerView) &&
	    field<const void*>(api.base + Profile::localPlayerVtable, 12 * sizeof(void*)) == api.base + Profile::setLocalPlayerPosition.rva &&
	    field<const void*>(api.base + Profile::localPlayerVtable, 18 * sizeof(void*)) == api.base + Profile::setPlayerView.rva) {
		selectionApi.setPosition = bind<decltype(selectionApi.setPosition)>(Profile::setLocalPlayerPosition);
		selectionApi.setRotation = bind<decltype(selectionApi.setRotation)>(Profile::setPlayerView);
	}
	void* original = nullptr;
	auto* render = const_cast<std::uint8_t*>(api.base + Profile::renderBlockSelection.rva);
	if (const auto status = HookLifetime::create(render, reinterpret_cast<void*>(&onWorldSelection), &original); status != MH_OK) {
		logMinHookError("Construction render hook", status);
		return false;
	}
	selectionApi.originalRender = reinterpret_cast<decltype(selectionApi.originalRender)>(original);
	if (const auto status = MH_EnableHook(render); status != MH_OK) {
		logMinHookError("Construction render hook", status);
		return false;
	}
	constructionReady.store(true, std::memory_order_release);
	return true;
}

template <typename Detour1, typename Original1, typename Detour2, typename Original2>
bool installLocalViewPair(const char* name, const Profile::Signature& bound1, Detour1 detour1, Original1& original1,
                          const Profile::Signature& bound2, Detour2 detour2, Original2& original2) {
	auto* target1 = const_cast<std::uint8_t*>(api.base + bound1.rva);
	auto* target2 = const_cast<std::uint8_t*>(api.base + bound2.rva);
	void* trampoline = nullptr;
	if (const auto status = HookLifetime::create(target1, reinterpret_cast<void*>(detour1), &trampoline); status != MH_OK) {
		logMinHookError(name, status);
		return false;
	}
	original1 = reinterpret_cast<Original1>(trampoline);
	if (const auto status = HookLifetime::create(target2, reinterpret_cast<void*>(detour2), &trampoline); status != MH_OK) {
		logMinHookError(name, status);
		MH_RemoveHook(target1);
		return false;
	}
	original2 = reinterpret_cast<Original2>(trampoline);
	for (auto* target : {target1, target2}) {
		if (const auto status = MH_QueueEnableHook(target); status != MH_OK) {
			logMinHookError(name, status);
			MH_RemoveHook(target1);
			MH_RemoveHook(target2);
			return false;
		}
	}
	if (const auto status = MH_ApplyQueued(); status != MH_OK) {
		logMinHookError(name, status);
		// The callbacks keep forwarding to vanilla if either is already in flight.
		MH_QueueDisableHook(target1);
		MH_QueueDisableHook(target2);
		MH_ApplyQueued();
		return false;
	}
	return true;
}

bool installPickFrame() {
	if (!matches(api.base, Profile::playScreenPickFrame) ||
	    field<const void*>(api.base + Profile::playScreenVtable, Profile::playScreenPickSlot * sizeof(void*)) !=
	        api.base + Profile::playScreenPickFrame.rva) {
		Diagnostics::write("Play-screen pick-frame signature or vtable mismatch.");
		return false;
	}
	auto* target = const_cast<std::uint8_t*>(api.base + Profile::playScreenPickFrame.rva);
	void* original = nullptr;
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&onPlayScreenPick), &original); status != MH_OK) {
		logMinHookError("Play-screen pick-frame hook", status);
		return false;
	}
	originalPlayScreenPick = reinterpret_cast<PlayScreenPickMethod>(original);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("Play-screen pick-frame hook", status);
		return false;
	}
	return true;
}

bool installBuildReach() {
	for (const auto& signature : {Profile::regionClip, Profile::playScreenSolidRayCall, Profile::playScreenLiquidRayCall,
	                              Profile::playScreenCursorLimit, Profile::playScreenCursorMiss}) {
		if (!matches(api.base, signature)) {
			Diagnostics::write("Build Reach signature mismatch at RVA %08X.", signature.rva);
			return false;
		}
	}
	auto* limitTarget = const_cast<std::uint8_t*>(api.base + Profile::playScreenCursorLimit.rva);
	void* limitTrampoline = nullptr;
	if (const auto status = HookLifetime::create(limitTarget, reinterpret_cast<void*>(&cursorLimitDetour), &limitTrampoline); status != MH_OK) {
		logMinHookError("Build Reach cursor limit hook", status);
		return false;
	}
	bindCursorLimitBridge(&adjustLocalCursorLimit, limitTrampoline);
	if (const auto status = MH_EnableHook(limitTarget); status != MH_OK) {
		logMinHookError("Build Reach cursor limit hook", status);
		MH_RemoveHook(limitTarget);
		return false;
	}
	auto* clipTarget = const_cast<std::uint8_t*>(api.base + Profile::regionClip.rva);
	void* clipTrampoline = nullptr;
	if (const auto status = HookLifetime::create(clipTarget, reinterpret_cast<void*>(&onRegionClip), &clipTrampoline); status != MH_OK) {
		logMinHookError("Build Reach ray hook", status);
		return false;
	}
	originalRegionClip = reinterpret_cast<NativeCombat::RegionClip>(clipTrampoline);
	if (const auto status = MH_EnableHook(clipTarget); status != MH_OK) {
		logMinHookError("Build Reach ray hook", status);
		return false;
	}
	buildReachReady.store(true, std::memory_order_release);
	return true;
}

bool installBlockActionReach() {
	for (const auto& signature : {Profile::validateBlockAction, Profile::blockActionStockRange, Profile::blockActionDistanceInputs,
	                              Profile::blockActionDistanceLimit, Profile::serverLevelIndirection}) {
		if (!matches(api.base, signature)) {
			Diagnostics::write("Build Reach local action signature mismatch at RVA %08X.", signature.rva);
			return false;
		}
	}
	if (field<const void*>(api.base + Profile::itemUseBlockTransactionVtable, Profile::validateBlockActionSlot * sizeof(void*)) !=
	    api.base + Profile::validateBlockAction.rva) {
		Diagnostics::write("Build Reach: block-action vtable mismatch.");
		return false;
	}
	auto* target = const_cast<std::uint8_t*>(api.base + Profile::blockActionDistanceLimit.rva);
	void* original = nullptr;
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&blockActionLimitDetour), &original); status != MH_OK) {
		logMinHookError("Build Reach local action hook", status);
		return false;
	}
	bindBlockActionLimitBridge(&adjustHostedBlockAction, original);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("Build Reach local action hook", status);
		MH_RemoveHook(target);
		return false;
	}
	blockActionReachReady.store(true, std::memory_order_release);
	return true;
}

bool installFullBright() {
	for (const auto& signature : {Profile::buildBaseLightData, Profile::buildNetherLightData,
	                              Profile::baseLightGammaStore, Profile::netherLightGammaStore}) {
		if (!matches(api.base, signature)) {
			Diagnostics::write("FullBright signature mismatch at RVA %08X.", signature.rva);
			return false;
		}
	}
	constexpr auto slotOffset = Profile::lightDataBuilderSlot * sizeof(void*);
	if (field<const void*>(api.base + Profile::baseLightBuilderVtable, slotOffset) != api.base + Profile::buildBaseLightData.rva ||
	    field<const void*>(api.base + Profile::netherLightBuilderVtable, slotOffset) != api.base + Profile::buildNetherLightData.rva) {
		Diagnostics::write("FullBright: light-data builder vtable mismatch.");
		return false;
	}
	if (!installLocalViewPair("FullBright hooks", Profile::buildBaseLightData, &onBaseLightData, originalBaseLightData,
	                          Profile::buildNetherLightData, &onNetherLightData, originalNetherLightData))
		return false;
	fullBrightReady.store(true, std::memory_order_release);
	return true;
}

bool installSky() {
	if (!matches(api.base, Profile::overworldFogColor) || !matches(api.base, Profile::dimensionLevelStore) ||
	    !matches(api.base, Profile::dimensionClockLevelLoad) ||
	    field<const void*>(api.base + Profile::overworldDimensionVtable, Profile::overworldFogSlot * sizeof(void*)) !=
	        api.base + Profile::overworldFogColor.rva)
		return false;
	auto* target = const_cast<std::uint8_t*>(api.base + Profile::overworldFogColor.rva);
	void* original = nullptr;
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&onOverworldFog), &original); status != MH_OK) {
		logMinHookError("Overworld fog hook", status);
		return false;
	}
	originalFog = reinterpret_cast<FogColor>(original);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("Overworld fog hook", status);
		return false;
	}
	nightSkylightReady.store(fullBrightReady.load(std::memory_order_acquire) && matches(api.base, Profile::baseLightSkylightStore),
	                        std::memory_order_release);
	skyReady.store(true, std::memory_order_release);
	return true;
}

bool installZoom() {
	for (const auto& signature : {Profile::cameraClientStore, Profile::cameraFovCall, Profile::cameraFovResult})
		if (!matches(api.base, signature))
			return false;
	auto* target = const_cast<std::uint8_t*>(api.base + Profile::cameraFovResult.rva);
	void* continuation = nullptr;
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&cameraFovDetour), &continuation); status != MH_OK) {
		logMinHookError("Camera FOV hook", status);
		return false;
	}
	bindCameraFovBridge(&applyCameraZoom, continuation);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("Camera FOV hook", status);
		return false;
	}
	zoomReady.store(true, std::memory_order_release);
	return true;
}

bool installTimeScale() {
	for (const auto& signature : {Profile::clientTimerCalls, Profile::serverTimerCalls, Profile::minecraftTimerStore,
	                              Profile::clientTimerUse, Profile::timerTickInput, Profile::timerTickRemainder})
		if (!matches(api.base, signature))
			return false;
	auto* target = const_cast<std::uint8_t*>(api.base + Profile::timerTickRemainder.rva);
	void* continuation = nullptr;
	if (const auto status = HookLifetime::create(target, reinterpret_cast<void*>(&tickInputDetour), &continuation); status != MH_OK) {
		logMinHookError("Local time scale hook", status);
		return false;
	}
	bindTickInputBridge(&applyTimeScale, continuation);
	if (const auto status = MH_EnableHook(target); status != MH_OK) {
		logMinHookError("Local time scale hook", status);
		return false;
	}
	timeScaleReady.store(true, std::memory_order_release);
	return true;
}

bool waitForUnload(bool win32Craft) {
	if (!win32Craft) return WaitForSingleObject(stopSignal, INFINITE) == WAIT_OBJECT_0;
	const auto process = GetCurrentProcessId();
	bool armed = false;
	DWORD wait;
	while ((wait = WaitForSingleObject(stopSignal, 16)) == WAIT_TIMEOUT) {
		DWORD owner = 0;
		if (const auto foreground = GetForegroundWindow()) GetWindowThreadProcessId(foreground, &owner);
		const bool focused = owner == process;
		const bool pressed = focused && GetAsyncKeyState(VK_CONTROL) < 0 && GetAsyncKeyState('L') < 0;
		if (!pressed) armed = focused;
		else if (armed) {
			requestUnload();
			return WaitForSingleObject(stopSignal, INFINITE) == WAIT_OBJECT_0;
		}
	}
	return wait == WAIT_OBJECT_0;
}

void unloadAfterHotkey(HMODULE self, bool win32Craft) {
	if (!waitForUnload(win32Craft)) return;
	Diagnostics::write("Ctrl+L: stopping Horion.");
	NativeMovement::stop();
	NativePlayerTools::stop();
	NativeCombat::stop();
	NativeMisc::stop();
	NativeWorldTools::stop();
	NativeVisual::stop();
	ItemNbt::stop();
	Clipboard::stop();
	SchematicImport::stop();
	NativeModManager::stop();
	const auto clientWait = WaitForSingleObject(clientStopped, 3000);
	if (clientWait == WAIT_TIMEOUT) {
		Diagnostics::write("Unload is waiting for the next client update to finish cleanup.");
		if (WaitForSingleObject(clientStopped, INFINITE) != WAIT_OBJECT_0) return;
	} else if (clientWait != WAIT_OBJECT_0) return;
	if (const auto status = MH_DisableHook(MH_ALL_HOOKS); status != MH_OK) {
		logMinHookError("Unload: hooks could not be disabled; DLL retained", status);
		return;
	}
	// The parser owns no native objects and may still be reading a large file.
	// Wait after detaching the game hooks so Ctrl+L can retire the worker safely.
	while (!SchematicImport::idle() || !Clipboard::idle()) Sleep(20);
	const auto deadline = GetTickCount64() + 2000;
	bool reported = false;
	while (!HookLifetime::quiescent(self)) {
		if (!reported && GetTickCount64() >= deadline) {
			Diagnostics::write("Unload is waiting for native callbacks to retire.");
			reported = true;
		}
		Sleep(reported ? 100 : 20);
	}
	if (const auto status = MH_Uninitialize(); status != MH_OK) {
		logMinHookError("Unload: MinHook could not be released; DLL retained", status);
		return;
	}
	overlay->settings.save(overlay->tools, true);
	delete overlay;
	overlay = nullptr;
	CloseHandle(clientStopped);
	CloseHandle(stopSignal);
	Diagnostics::write("Detached all hooks; releasing the Horion DLL.");
	Diagnostics::shutdown();
	// Drop the original LoadLibrary reference and then our worker's retained reference.
	FreeLibrary(self);
	FreeLibraryAndExitThread(self, 0);
}

[[noreturn]] void exitStartup(HMODULE self) {
	Diagnostics::shutdown();
	FreeLibraryAndExitThread(self, 0);
}

DWORD WINAPI initialize(void*) {
	const auto self = startupReference.load(std::memory_order_acquire);
	if (!self) return 0;
	Diagnostics::initialize();
	Diagnostics::write("Game adapters built %s %s.", __DATE__, __TIME__);
	char host[MAX_PATH]{};
	const auto hostLength = GetModuleFileNameA(nullptr, host, static_cast<DWORD>(std::size(host)));
	if (hostLength && hostLength < std::size(host)) {
		const auto* name = std::strrchr(host, '\\');
		Diagnostics::write("Host executable: %s.", name ? name + 1 : host);
	}
	const auto* base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
	if (!isSupportedImage(base)) {
		Diagnostics::write("Unsupported Minecraft image; no hook installed.");
		exitStartup(self);
	}
	for (const auto& signature : {Profile::sendChat, Profile::sendCommand, Profile::displayClientMessage,
	                              Profile::assignString, Profile::destroyString, Profile::getClientLevel}) {
		if (!matches(base, signature)) {
			Diagnostics::write("Core signature mismatch at RVA=%08X; no hook installed.", signature.rva);
			exitStartup(self);
		}
	}

	api.base = base;
	api.submitCommand = bind<ChatMethod>(Profile::sendCommand);
	api.displayMessage = bind<DisplayMessage>(Profile::displayClientMessage);
	api.assign = bind<AssignString>(Profile::assignString);
	api.destroy = bind<DestroyString>(Profile::destroyString);
	api.getLevel = bind<GetLevel>(Profile::getClientLevel);
	const auto status = MH_Initialize();
	if (status != MH_OK) {
		logMinHookError("MH_Initialize", status);
		exitStartup(self);
	}
	void* original = nullptr;
	auto* target = const_cast<std::uint8_t*>(base + Profile::sendChat.rva);
	const auto created = HookLifetime::create(target, reinterpret_cast<void*>(&onSendChat), &original);
	if (created != MH_OK) {
		logMinHookError("MH_CreateHook", created);
		MH_Uninitialize();
		exitStartup(self);
	}
	api.originalChat = reinterpret_cast<ChatMethod>(original);

	const auto enabled = MH_EnableHook(target);
	if (enabled != MH_OK) {
		logMinHookError("MH_EnableHook", enabled);
		MH_Uninitialize();
		exitStartup(self);
	}
	stopSignal = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	clientStopped = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!stopSignal || !clientStopped) {
		if (stopSignal)
			CloseHandle(stopSignal);
		if (clientStopped)
			CloseHandle(clientStopped);
		stopSignal = clientStopped = nullptr;
		Diagnostics::write("Ctrl+L unavailable: could not create shutdown events.");
	}
	Diagnostics::write("Core profile confirmed; chat hook installed.");
	auto win32Craft = GetModuleHandleW(L"win32craft.dll");
	if (win32Craft && !GetProcAddress(win32Craft, "Win32Bootstrap")) win32Craft = nullptr;
	bool clickGui = false;
	try {
		clickGui = installClickGui(win32Craft);
	} catch (...) {
		Diagnostics::write("Exception while initializing ClickGUI.");
	}
	Diagnostics::write(clickGui ? "ClickGUI hooks installed. Press Insert during normal play in a local world."
	                           : "ClickGUI inactive; chat controls remain available.");
	if (clickGui) {
		const bool localTick = installLocalTick();
		const bool construction = localTick && installConstruction();
		Diagnostics::write(construction ? "Construction input, tick and native selection hooks installed."
		                                : "Construction profile inactive; chat controls remain available.");
		const bool picking = installPickFrame();
		const bool reach = picking && installBuildReach();
		Diagnostics::write(reach ? "Build Reach: local block rays and final cursor limit installed." : "Build Reach inactive.");
		if (reach)
			Diagnostics::write(installBlockActionReach() ? "Build Reach: local host place/break distance bound installed."
			                                            : "Build Reach: local block actions unchanged; only the cursor can be extended.");
		Diagnostics::write(installFullBright() ? "FullBright: local lightmap hooks installed." : "FullBright inactive.");
		Diagnostics::write(installSky() ? "NightMode/RainbowSky: local Overworld fog hook installed." : "NightMode/RainbowSky inactive.");
		NativeVisual::install(base, &matches, &worldForNativeActions);
		Diagnostics::write(installZoom() ? "Zoom: world camera hook installed; hold C in a local world." : "Zoom inactive.");
		Diagnostics::write(installTimeScale() ? "Timer: local client/server timer binding installed." : "Timer inactive.");
		const bool hostTick = localTick && installHostedPlayerTick();
		const bool itemNbt = hostTick && construction && ItemNbt::install(base, &matches);
		Diagnostics::write(itemNbt ? "Item NBT: local inventory bindings installed." : "Item NBT inactive.");
		Diagnostics::write(itemNbt && picking && ItemNbt::bindActorReader(&matches) ? "Nbt: local actor export bound." : "Nbt: actor export inactive.");
		if (construction) {
			NativeWorldTools::install(base, &matches, &worldForNativeActions);
			const bool probe = hostTick && NativeWorldTools::constructionProbeAvailable();
			constructionProbeReady.store(probe, std::memory_order_release);
			Diagnostics::write("AutoBuilder: dimension terrain probe %s.", probe ? "bound" : "unavailable");
			Diagnostics::write("World: %s.", NativeWorldTools::report().c_str());
		}
		if (localTick) NativeMovement::install(base, &matches);
		if (localTick) NativeModManager::install(base, &matches);
		if (localTick) NativeMisc::install(base, &matches, &worldForNativeActions);
		if (localTick) NativePlayerTools::install(base, &matches, hostTick, picking, construction && NativeVisual::available().actors);
		if (localTick) NativeCombat::install(base, &matches, &worldForNativeActions, picking, reach ? originalRegionClip : nullptr,
		                                     (NativePlayerTools::available() & playerBit(PlayerModule::NoFriends)) != 0);
		if (win32Craft) {
			const std::lock_guard lock(overlay->toolsMutex);
			// These are requested options; native callbacks still check the live local world.
			publishToolSettings(overlay->tools, clickFeatures(), true);
		}
		if (stopSignal)
			unloadAfterHotkey(self, win32Craft != nullptr);
	} else if (stopSignal) {
		CloseHandle(clientStopped);
		CloseHandle(stopSignal);
	}
	return 0;
}

}  // namespace
}  // namespace Horion::Win32

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
	if (reason != DLL_PROCESS_ATTACH)
		return TRUE;
	if (const HANDLE worker = CreateThread(nullptr, 0, &Horion::Win32::initialize, nullptr, 0, nullptr)) {
		// The new thread cannot enter initialize until DLL_PROCESS_ATTACH returns.
		// Keep the DLL mapped even if its caller releases its LoadLibrary reference.
		HMODULE self = nullptr;
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(module), &self))
			Horion::Win32::startupReference.store(self, std::memory_order_release);
		else
			OutputDebugStringA("[Horion Win32] Could not retain the DLL for initialization.\n");
		CloseHandle(worker);
	} else {
		OutputDebugStringA("[Horion Win32] Could not start initialization.\n");
	}
	return TRUE;
}
