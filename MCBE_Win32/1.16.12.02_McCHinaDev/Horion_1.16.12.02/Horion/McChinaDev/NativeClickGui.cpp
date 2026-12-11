#include "NativeClickGui.h"
#include "NativeBuildReach.h"
#include "NativeCamera.h"
#include "NativeCombat.h"
#include "NativeConstruction.h"
#include "NativeInventory.h"
#include "NativeLocalView.h"
#include "NativeMisc.h"
#include "NativeMovement.h"
#include "NativePlayerTools.h"
#include "NativeTime.h"
#include "NativeVisual.h"
#include "NativeWorldTools.h"

#include "../Common/DesktopClipboard.h"
#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"
#include "../Common/Hud.h"
#include "../Common/ItemSnbt.h"
#include "../Common/Settings.h"
#include "../Common/SchematicImport.h"
#include "NativeModManager.h"
#include "../Common/Visual.h"

#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <limits>
#include <mutex>
#include <type_traits>
#include <utility>

namespace Horion::McChinaDev::NativeClickGui {
namespace {

using namespace Win32;

struct TextMeasure {
	float size;
	std::int32_t flags = 0;
	bool shadow = false, preserveFormatting = false;
};
static_assert(sizeof(TextMeasure) == 12 && offsetof(TextMeasure, shadow) == 8);

struct MenuApi {
	const std::uint8_t* base = nullptr;
	Native::GameStrings strings;
	int(__thiscall* originalRender)(void*, void*) = nullptr;
	int(__thiscall* originalUpdate)(void*, const void*) = nullptr;
	WNDPROC originalWindow = nullptr;
	const void*(__thiscall* topOfStack)(const void*) = nullptr;
	bool(__thiscall* mouseGrabbed)(void*) = nullptr;
	void(__thiscall* grabMouse)(void*) = nullptr;
	void(__thiscall* releaseMouse)(void*) = nullptr;
	const void*(__thiscall* getFont)(void*) = nullptr;
	float(__thiscall* measureText)(void*, const void*, const GameString*, float, bool) = nullptr;
	void(__thiscall* drawText)(void*, const float*, const GameString*, const float*, float,
	                           unsigned, const TextMeasure*, const std::uint32_t*) = nullptr;
	void(__thiscall* flushText)(void*, float) = nullptr;
	void(__thiscall* fillRect)(void*, const float*, const float*, float) = nullptr;
};

MenuApi api;
ClickGuiFeatures features;
std::atomic<bool> ready{false};
std::atomic<bool> sawRender{false}, sawLocalHud{false}, sawFirstDraw{false}, sawDrawError{false};
std::atomic<bool> sawConstructionClick{false};

class GameCanvas final : public MenuCanvas {
public:
	GameCanvas(void* context, const void* font) : context(context), font(font) {}
	void rectangle(MenuRect rect, MenuColor color) override {
		const float bounds[]{rect.x, rect.x + rect.w, rect.y, rect.y + rect.h};
		const float rgba[]{color.r, color.g, color.b, color.a};
		api.fillRect(context, bounds, rgba, color.a);
	}
	void text(float x, float y, float size, MenuColor color, std::string_view value) override {
		if (value.empty()) return;
		const float bounds[]{x, x + 2048.f, y, y + 64.f};
		const float rgba[]{color.r, color.g, color.b, color.a};
		const TextMeasure measure{size};
		const std::uint32_t noCaret = 0xFFFFFFFFu;
		const Native::GameText text(api.strings, value);
		api.drawText(context, bounds, text.get(), rgba, color.a, 0, &measure, &noCaret);
	}
	float textWidth(std::string_view value, float size) override {
		if (value.empty()) return 0.f;
		const Native::GameText text(api.strings, value);
		const float width = api.measureText(context, font, text.get(), size, false);
		return std::isfinite(width) && width >= 0.f ? width : static_cast<float>(value.size()) * 6.f * size;
	}
	void flush() { api.flushText(context, 0.f); }

private:
	void* context;
	const void* font;
};

struct HudSource {
	void* client = nullptr;
	const void* scene = nullptr;
	Native::LocalWorld world;
	explicit operator bool() const { return client && scene && world; }
	bool operator==(const HudSource& other) const { return client == other.client && scene == other.scene && world == other.world; }
};

struct MenuSession {
	HudSource source;
	HWND window = nullptr;
};

struct WorldPress {
	const void* scene;
	BuildContext world;
	BuildAim aim;
	ULONGLONG time;
};

struct ActorPress {
	HudSource source;
	BuildContext world;
	ULONGLONG time;
};

enum class UnloadNotice { Idle, Pending, Posting, Complete };

struct Overlay {
	std::mutex mutex;
	std::condition_variable clientIdle;
	HudSource lastHud;
	ULONGLONG lastFrame = 0;
	HWND window = nullptr;
	MenuSession requested, opened;
	int menuHotbar = -1;
	bool canOpen = false, closeRequested = false, changingCursor = false, shuttingDown = false;
	bool constructionCleanup = false;
	UnloadNotice unloadNotice = UnloadNotice::Idle;
	std::array<bool, 256> keys{}, consumedKeys{};
	unsigned consumedButtons = 0;
	POINT click{};
	bool leftPressed = false, rightPressed = false;
	int wheelDelta = 0;
	std::array<char, 256> typed{};
	std::size_t typedCount = 0;
	std::array<MenuKeyPress, 32> keyPresses{};
	std::size_t keyPressCount = 0;
	bool capturesKeys = false, editing = false;
	wchar_t highSurrogate = 0;
	BuildContext lastBuildWorld{};
	BuildAim lastAim;
	std::optional<WorldPress> worldPress;
	std::optional<ActorPress> mobPress, friendPress;
	bool watchesWorldClick = false, suppressesWorldClick = false;
	bool watchesMob = false, watchesFriend = false;
	bool tabGui = false;
	std::array<HudNav, 16> nav{};
	std::size_t navCount = 0;
	RecentPresses leftClicks, rightClicks;
	ULONGLONG fpsSince = 0;
	unsigned frames = 0, fps = 0;

	bool fresh(ULONGLONG now) const { return lastHud && now - lastFrame <= 750; }
	void clearEdges() {
		leftPressed = rightPressed = false;
		wheelDelta = 0;
		navCount = typedCount = keyPressCount = 0;
		highSurrogate = 0;
		worldPress.reset();
		mobPress.reset();
		friendPress.reset();
	}
};

Overlay state;
std::mutex drawMutex;
ClickGui menu;
Construction tools;
SettingsStore settingsStore;
WaypointList waypoints;
HudWidget hud;
BuildContext constructionWorld{};
ConstructionTerrain constructionTerrain;
std::string lastExport;
std::string_view exportPrefix;

void configureModules() {
	NativeModManager::configure(tools.modManager);
	NativeLocalView::configure(tools.localView);
	NativeBuildReach::configure(tools.localView);
	NativeCamera::configure(tools.visual);
	NativeCombat::configure(tools.combat);
	NativeTime::configure(tools.localView, tools.visual);
	NativeMovement::configure(tools.movement);
	NativeMisc::configure(tools.misc);
	NativePlayerTools::configure(tools.playerTools);
	NativeWorldTools::configure(tools.worldTools, tools.playerTools[PlayerModule::NoSwing]);
}

MovementInput movementInput(const std::array<bool, 256>& keys) {
	return {keys['W'], keys['S'], keys['A'], keys['D'], keys[VK_SPACE], keys[VK_SHIFT] || keys[VK_LSHIFT] || keys[VK_RSHIFT],
	        keys['F'], keys[VK_CONTROL] || keys[VK_LCONTROL] || keys[VK_RCONTROL]};
}

const void* topScene(const void* client) {
	const auto* stack = field<const void*>(client, Profile::clientSceneStackOffset);
	if (!hasNativeVtable(api.base, stack, Profile::sceneStackVtable)) return nullptr;
	if (field<const void*>(stack, Profile::sceneStackBeginOffset) == field<const void*>(stack, Profile::sceneStackEndOffset)) {
		const auto* game = field<const void*>(client, Profile::clientGameOffset);
		stack = field<const void*>(game, Profile::gameMainSceneStackOffset);
		if (!hasNativeVtable(api.base, stack, Profile::sceneStackVtable)) return nullptr;
	}
	return api.topOfStack(stack);
}

void updateConstructionWorld(const BuildContext& world) {
	tools.useWideFill(((features.mods.available | features.mods.external) & gameModBit(GameMod::Fill)) != 0);
	if (!waypoints.inWorld(world)) waypoints.worldChanged(world, NativeVisual::worldSaveKey(world));
	if (NativeConstruction::sameWorld(constructionWorld, world)) return;
	constructionTerrain.clear();
	if (world.level && constructionWorld.localServer != world.localServer) tools.worldChanged({});
	tools.worldChanged(world);
	constructionWorld = world;
	lastExport.clear();
}

void observeHostedPlayer(const void* player) noexcept {
	NativeCombat::observeHost(player);
	if (!hasNativeVtable(api.base, player, Profile::serverPlayerVtable)) return;
	const auto* level = field<const void*>(player, Profile::actorLevelOffset);
	const auto* region = Native::actorRegion(api.base, player);
	const auto* dimension = Native::regionDimension(api.base, region);
	if (!dimension || field<const void*>(dimension, Profile::dimensionLevelOffset) != level) return;
	constructionTerrain.observe(level, field<std::uint64_t>(player, Profile::actorUniqueIdOffset),
	    field<int>(dimension, Profile::dimensionIdOffset), [&](const auto& bounds) {
		return NativeWorldTools::constructionReadiness(dimension, bounds);
	});
}

bool exportText(const BuildContext& world, std::string_view prefix, std::string_view text) {
	{
		const std::lock_guard lock(drawMutex);
		if (!NativeConstruction::sameWorld(world, constructionWorld)) return false;
		lastExport = text;
		exportPrefix = prefix;
	}
	return NativeConstruction::copyExport(text);
}

// Called with state.mutex held. The cached HUD must still be the active scene.
bool atPlayingHud(const void* client, const void* scene, HWND window, ULONGLONG now) {
	return !state.shuttingDown && scene && state.lastHud.client == client && state.lastHud.scene == scene &&
	       !state.opened.window && !state.requested.window && state.window && state.window == window && state.fresh(now);
}

bool atClickGuiHud(void* client, const void* scene, Native::LocalWorld world) {
	const HudSource source{client, scene, world};
	return !state.shuttingDown && source && state.lastHud == source &&
	       ((state.opened.window && state.opened.source == source) || (state.requested.window && state.requested.source == source));
}

bool isPlayingHud(const void* client) {
	if (!available()) return false;
	const auto* scene = topScene(client);
	const auto window = GetForegroundWindow();
	{
		const std::lock_guard lock(state.mutex);
		if (!atPlayingHud(client, scene, window, GetTickCount64())) return false;
	}
	return api.mouseGrabbed(const_cast<void*>(client));
}

BuildContext playingWorld(const void* player) {
	if (!available()) return {};
	auto* client = Native::localPlayerClient(api.base, player);
	if (!client) return {};
	const auto world = NativeConstruction::currentWorld(client);
	return world.level && isPlayingHud(client) ? world : BuildContext{};
}

void inspectPickedActor(void* client, const NativeBuildReach::CursorRay* ray) {
	if (!available()) return;
	try {
		std::optional<ActorPress> mob, friendPress;
		{
			const std::lock_guard lock(state.mutex);
			if (state.mobPress && state.mobPress->source.client == client) mob = std::exchange(state.mobPress, std::nullopt);
			if (state.friendPress && state.friendPress->source.client == client) friendPress = std::exchange(state.friendPress, std::nullopt);
		}
		const bool combat = NativeCombat::wantsPick();
		if ((!combat && !mob && !friendPress) || !isPlayingHud(client)) return;
		const auto world = NativeConstruction::currentWorld(client);
		if (combat && !NativeMisc::surveying(client)) NativeCombat::pick(client, world, ray);
		if (!mob && !friendPress) return;
		const auto* scene = topScene(client);
		const auto now = GetTickCount64();
		const auto valid = [&](const std::optional<ActorPress>& press) {
			return press && now - press->time <= 250 && press->source.scene == scene && NativeConstruction::sameWorld(world, press->world);
		};
		if (valid(friendPress)) {
			const auto answer = NativePlayerTools::togglePickedFriend(world);
			if (!answer.empty()) Native::showMessage(client, "[Friends] " + answer);
		}
		if (!valid(mob)) return;
		const auto snbt = NativeInventory::readPickedActor(world);
		if (!snbt.empty())
			Native::showMessage(client, exportText(world, "[Nbt] ", snbt) ? "[Nbt] Mob SNBT copied to clipboard."
			                    : "[Nbt] Mob SNBT ready. Use .bh copy to retry the clipboard.");
	} catch (...) {
		Diagnostics::write("Could not process the picked actor.");
	}
}

// Called with drawMutex held, so the journal and queue are consistent with the native submission.
std::size_t sendConstructionBatch(void* sender, void* client, const BuildContext& world,
                                  const ConstructionBatch& batch, bool persistentSave) {
	if (batch.commands.empty()) return 0;
	const bool add = batch.kind == ConstructionBatch::Kind::AddArea;
	const bool remove = batch.kind == ConstructionBatch::Kind::RemoveArea;
	std::size_t sent = 0;
	if (!add || !persistentSave || settingsStore.save(tools)) {
		if (add || remove) Diagnostics::write("AutoBuilder: %s", batch.commands.front().c_str());
		if (!remove) NativeModManager::track(world, Native::hostedLevel(api.base, world.localServer));
		sent = remove ? NativeConstruction::removeTickingArea(sender, client, world, batch.commands.front()) :
		                NativeConstruction::sendCommands(sender, client, world, batch.commands,
		                                                 add ? std::string_view{batch.areaName} : std::string_view{});
	}
	tools.commandsSent(batch, sent, GetTickCount64());
	if (add || remove) {
		constructionTerrain.clear();
		if (persistentSave && (sent || add)) settingsStore.save(tools);
	}
	return sent;
}

void tickLocalPlayer(void* client, const BuildContext& world) {
	if (!available()) return;
	const auto* scene = world.level ? topScene(client) : nullptr;
	const auto window = GetForegroundWindow();
	const auto now = GetTickCount64();
	std::optional<WorldPress> press;
	bool atHud = false, menuOnHud = false, undo = false, redo = false, inventoryAlt = false, blockUseAllowed = false;
	MovementInput movementKeys;
	{
		const std::lock_guard lock(state.mutex);
		if (state.shuttingDown || state.lastHud.client != client) return;
		press = std::exchange(state.worldPress, std::nullopt);
		atHud = atPlayingHud(client, scene, window, now);
		menuOnHud = atClickGuiHud(client, scene, {world.localServer, world.player});
		blockUseAllowed = !state.watchesWorldClick;
		const bool ctrl = state.keys[VK_CONTROL] || state.keys[VK_LCONTROL] || state.keys[VK_RCONTROL];
		undo = ctrl && state.keys['Z'];
		redo = ctrl && state.keys['Y'];
		movementKeys = movementInput(state.keys);
		inventoryAlt = window && window == state.window && !state.opened.window && !state.requested.window &&
		               (state.keys[VK_MENU] || state.keys[VK_LMENU] || state.keys[VK_RMENU]);
	}
	const bool hudPlaying = atHud && api.mouseGrabbed(client);
	const bool freshClick = hudPlaying && press && press->scene == scene && NativeConstruction::sameWorld(press->world, world) && now - press->time <= 250;
	void* sender = features.autoBuilder && world.level ? NativeConstruction::hudModel(scene, client) : nullptr;
	WorldToolSettings worldTools;
	MovementSettings movement;
	MiscSettings misc;
	int chestRange = 0;
	{
		const std::lock_guard lock(drawMutex);
		updateConstructionWorld(world);
		worldTools = tools.worldTools;
		movement = tools.movement;
		if (features.misc) misc = tools.misc;
		if (tools.playerTools[PlayerModule::ChestAura]) chestRange = tools.playerTools.chestRange;
	}
	const auto picked = freshClick && press->aim.hit ? std::optional{press->aim.hit->block} : std::nullopt;
	const bool survey = features.misc && NativeMisc::tick(client, world, sender, hudPlaying, picked, movementKeys, misc, now);
	const bool playing = hudPlaying && !survey;
	const bool clicked = freshClick && !survey;
	if (features.movement) {
		const bool inventory = inventoryAlt && !hudPlaying && NativeMovement::inventoryScreen(scene);
		const auto result = NativeMovement::tick(client, world, playing || (menuOnHud && !survey), inventory,
		                                         menuOnHud ? MovementInput{} : movementKeys, movement);
		if (result.routeEnded) {
			const std::lock_guard lock(drawMutex);
			tools.movement[MoveModule::FollowPath] = false;
			NativeMovement::configure(tools.movement);
		}
		if (!result.notice.empty()) Native::showMessage(client, result.notice);
	}
	NativeWorldTools::tick(world, playing, movementKeys.jump, worldTools, chestRange, misc);
	if (features.combat) {
		const bool combatPlaying = playing && isPlayingHud(client);
		const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
		const bool left = combatPlaying && GetAsyncKeyState(swapped ? VK_RBUTTON : VK_LBUTTON) < 0;
		const bool right = combatPlaying && GetAsyncKeyState(swapped ? VK_LBUTTON : VK_RBUTTON) < 0;
		NativeCombat::tick(client, world, combatPlaying, left, right, blockUseAllowed);
	}
	if (!world.level) return;

	if ((sender || clicked) && !NativeConstruction::sameWorld(world, NativeConstruction::currentWorld(client))) return;
	ConstructionFeedback feedback;
	std::vector<std::string> notices;
	bool interrupted = false;
	{
		const std::lock_guard lock(drawMutex);
		if (!NativeConstruction::sameWorld(world, constructionWorld)) return;
		tools.updateUndoHotkeys(playing && sender, undo, redo);
		if (sender) {
			ConstructionBatch batch;
			const auto save = NativeVisual::worldSaveKey(world);
			if (features.tickingAreas) {
				auto origin = world;
				origin.feet.y = field<float>(world.player, Profile::actorFeetYOffset);
				const auto* host = Native::hostedLevel(api.base, world.localServer);
				const auto id = field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset);
				batch = tools.nativeBatch(origin, now, playing, [&](const ConstructionArea& bounds) {
					return constructionTerrain.request(host, id, world.dimension, bounds);
				}, save);
			} else batch = tools.nativeBatch(world, now, playing, {}, save);
			interrupted = sendConstructionBatch(sender, client, world, batch, !save.empty()) < batch.commands.size() &&
			              batch.kind == ConstructionBatch::Kind::Build;
		}
		if (clicked) feedback = tools.rightClick(press->aim, playing && sender);
		notices = tools.takeNotices();
	}
	if (clicked && !sawConstructionClick.exchange(true, std::memory_order_relaxed))
		Diagnostics::write("Construction: right-button press reached the local tick (command model=%d).", int(sender != nullptr));
	if (interrupted)
		feedback.messages.emplace_back("[AutoBuilder] Build stopped before all commands were sent.");
	if (!feedback.clipboard.empty()) {
		feedback.messages.emplace_back(exportText(world, "[AutoCords] ", feedback.clipboard) ? "[AutoCords] Copied to clipboard."
		                              : "[AutoCords] Could not copy. Use .bh copy while the game is in focus.");
	}
	if (!feedback.itemSnbt.empty()) {
		const auto message = NativeInventory::submit(world, NativeInventory::Operation::GiveBlock, {}, feedback.itemSnbt);
		if (!message.empty()) feedback.messages.push_back("[AutoCords] " + message);
	}
	if (feedback.restore) NativeConstruction::restorePose(client, world, *feedback.restore);
	for (const auto& text : notices) Native::showMessage(client, text);
	for (const auto& text : feedback.messages) Native::showMessage(client, text);
}

std::vector<SelectionBox> constructionSelection(void* client, const BuildContext& world, const BuildAim& aim) {
	if (!available()) return {};
	const auto* scene = topScene(client);
	{
		const std::lock_guard lock(state.mutex);
		if (state.shuttingDown || state.opened.window || !state.canOpen || state.lastHud.client != client || state.lastHud.scene != scene ||
		    !NativeConstruction::sameWorld(world, state.lastBuildWorld)) return {};
	}
	const std::lock_guard lock(drawMutex);
	return NativeConstruction::sameWorld(world, constructionWorld) ? tools.selection(aim) : std::vector<SelectionBox>{};
}

struct ScreenSize {
	float width, height;
	bool valid() const { return width >= 1.f && width <= 65536.f && height >= 1.f && height <= 65536.f; }
};

void renderHud(void* view, void* context) {
	if (!view || !hasNativeVtable(api.base, context, Profile::uiContextVtable) || !field<void*>(context, Profile::uiContextScreenOffset)) return;
	const auto* scene = field<const void*>(context, Profile::uiContextSceneOffset);
	if (!hasNativeVtable(api.base, scene, Profile::uiSceneVtable) || field<const void*>(scene, Profile::uiSceneViewOffset) != view ||
	    !hasNativeVtable(api.base, field<const void*>(view, Profile::uiViewControllerOffset), Profile::hudControllerVtable)) return;
	auto* client = field<void*>(context, Profile::uiContextClientOffset);
	const HudSource source{client, scene, Native::localWorld(api.base, client)};
	if (!source) return;
	const auto* gui = field<const void*>(client, Profile::clientGuiOffset);
	if (!hasNativeVtable(api.base, gui, Profile::guiDataVtable)) return;
	const auto raw = field<ScreenSize>(gui, Profile::guiRawSizeOffset);
	const auto scaled = field<ScreenSize>(gui, Profile::guiScaledSizeOffset);
	if (!raw.valid() || !scaled.valid() || scaled.height <= 15.f) return;
	auto* handle = static_cast<std::uint8_t*>(context) + Profile::uiContextFontHandleOffset;
	if (!field<const void*>(handle, 0) || !field<const void*>(handle, Profile::fontHandleDefaultFontOffset)) return;
	const auto* font = api.getFont(handle);
	if (!font) return;

	const bool activeHud = topScene(client) == scene;
	const bool playing = activeHud && api.mouseGrabbed(client);
	const auto now = GetTickCount64();
	const auto nan = std::numeric_limits<float>::quiet_NaN();
	HudSample sample{scaled.width, scaled.height, playing, Native::actorPosition(source.world.player).value_or(Position{nan, nan, nan})};
	MenuInput input{scaled.width, scaled.height};
	std::array<HudNav, 16> nav;
	std::size_t navCount;
	std::array<char, 256> typed;
	std::array<MenuKeyPress, 32> keyPresses;
	std::size_t typedCount = 0;
	int menuHotbar = -1;
	HWND menuWindow = nullptr;
	POINT click{};
	{
		const std::lock_guard lock(state.mutex);
		if (state.shuttingDown) return;
		if (!(state.lastHud == source)) {
			state.fpsSince = now;
			state.frames = state.fps = 0;
			state.leftClicks = state.rightClicks = {};
			state.navCount = 0;
			state.keyPressCount = 0;
			state.worldPress.reset();
			state.watchesWorldClick = false;
		}
		state.lastHud = source;
		state.lastFrame = now;
		state.canOpen = playing;
		if (!playing) NativeLocalView::holdZoom(false);
		++state.frames;
		if (now - state.fpsSince >= 500) {
			state.fps = static_cast<unsigned>(1000ull * state.frames / (now - state.fpsSince));
			state.frames = 0;
			state.fpsSince = now;
		}
		sample.fps = state.fps;
		sample.leftCps = state.leftClicks.count(now);
		sample.rightCps = state.rightClicks.count(now);
		sample.keys = {state.keys['W'], state.keys['A'], state.keys['S'], state.keys['D'], state.keys[VK_SPACE]};
		navCount = std::exchange(state.navCount, 0);
		input.keyCount = std::exchange(state.keyPressCount, 0);
		std::copy_n(state.keyPresses.begin(), input.keyCount, keyPresses.begin());
		input.keys = keyPresses.data();
		std::copy_n(state.nav.begin(), navCount, nav.begin());
		if (activeHud && !state.closeRequested && !state.changingCursor && state.opened.source == source) {
			menuWindow = state.opened.window;
			menuHotbar = state.menuHotbar;
			click = state.click;
			input.leftPressed = std::exchange(state.leftPressed, false);
			input.rightPressed = std::exchange(state.rightPressed, false);
			input.leftDown = (state.consumedButtons & MK_LBUTTON) != 0;
			input.wheel = state.wheelDelta / WHEEL_DELTA;
			state.wheelDelta %= WHEEL_DELTA;
			typedCount = std::exchange(state.typedCount, 0);
			std::copy_n(state.typed.begin(), typedCount, typed.begin());
		}
	}
	if (!sawLocalHud.exchange(true, std::memory_order_relaxed))
		Diagnostics::write("ClickGUI: verified local HUD, UI %.0fx%.0f, top HUD=%d, ready for Insert=%d.",
		                   scaled.width, scaled.height, int(activeHud), int(playing));

	GameCanvas canvas(context, font);
	bool close = false, tabGui = false, toggleMenu = false, capturesKeys = false, editing = false;
	std::string copiedText;
	const auto world = NativeConstruction::currentWorld(client);
	if (menuWindow) NativeWorldTools::restoreHotbar(client, world, menuHotbar);
	BuildAim aim;
	bool watchesWorldClick = false, suppressesWorldClick = false, watchesMob = false, watchesFriend = false;
	{
		const std::lock_guard lock(drawMutex);
		updateConstructionWorld(world);
		const bool warp = (features.misc & miscBit(MiscModule::Teleport)) && tools.misc[MiscModule::Teleport];
		const bool surveying = features.misc && NativeMisc::surveying(client);
		if (features.worldTools || warp) {
			if (playing || menuWindow) aim = NativeConstruction::sampleAim(world, playing && (tools.cords.enabled || tools.builder.enabled));
		}
		if (menuWindow && GetForegroundWindow() == menuWindow) {
			RECT bounds{};
			if (GetClientRect(menuWindow, &bounds) && bounds.right > 0 && bounds.bottom > 0) {
				POINT pointer = click;
				if (!input.leftPressed && !input.rightPressed && (!GetCursorPos(&pointer) || !ScreenToClient(menuWindow, &pointer)))
					pointer = {-1, -1};
				input.mouseX = static_cast<float>(pointer.x) * scaled.width / bounds.right;
				input.mouseY = static_cast<float>(pointer.y) * scaled.height / bounds.bottom;
				if (input.leftDown) {
					const int primaryButton = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
					input.leftDown = GetAsyncKeyState(primaryButton) < 0;
				}
				input.text = {typed.data(), typedCount};
				input.world = world;
				if (world.player) input.world.feet.y = field<float>(world.player, Profile::actorFeetYOffset);
				const auto keys = !menu.capturesKeys() ? applyModuleKeys(tools, features, input.keys, input.keyCount) : HudResult{};
				menu.draw(canvas, input, tools, aim, features);
				capturesKeys = menu.capturesKeys();
				editing = menu.editing();
				copiedText = menu.takeCopiedText();
				configureModules();
				close = menu.takeCloseRequest() || keys.toggleMenu;
				canvas.flush();
				if (!sawFirstDraw.exchange(true, std::memory_order_relaxed))
					Diagnostics::write("ClickGUI: first menu frame drawn in the native HUD.");
			}
		} else {
			tabGui = playing && tools.hud.enabled && tools.hud.tabGui;
			const auto& graphics = NativeVisual::sample(playing ? world : BuildContext{}, tools, now);
			sample.armor = graphics.armor;
			bool visualDrawn = false, compass = false;
			if (playing && world.level) {
				const auto yaw = field<float>(world.player, Profile::actorYawOffset);
				const auto& visual = tools.visual;
				const auto bow = surveying ? std::nullopt : NativeCombat::marker(world, now);
				const bool projected = visual.entityOutline || visual.pathLine || visual.namePlates || visual.chestOutline ||
				                       visual.oreHighlight || visual.waypoints || bow;
				const auto camera = projected ? NativeVisual::cameraFrame(client, world) : CameraFrame{};
				visualDrawn = drawVisualScene(canvas, visual, world, yaw, scaled.width, scaled.height, now, camera,
				                             graphics.actors, graphics.blocks, waypoints.points());
				if (bow) {
					const auto point = projectPoint(camera, *bow, scaled.width, scaled.height);
					if (point && point->x > 4 && point->x < scaled.width - 4 && point->y > 4 && point->y < scaled.height - 4) {
						const MenuColor color{.95f, .7f, .15f};
						canvas.rectangle({point->x - 3, point->y - .5f, 6, 1}, color);
						canvas.rectangle({point->x - .5f, point->y - 3, 1, 6}, color);
						visualDrawn = true;
					}
				}
			}
			if (features.compass && playing) {
				const BuildContext compassWorld{world.level, source.world.player, world.dimension, sample.position, source.world.server};
				compass = drawCompass(canvas, tools.compass, scaled.width, scaled.height,
				    field<float>(source.world.player, Profile::actorYawOffset), compassWorld, waypoints.points());
			}
			auto result = hud.draw(canvas, tools, features, sample, nav.data(), navCount);
			if (playing && !surveying) {
				const auto keys = applyModuleKeys(tools, features, input.keys, input.keyCount);
				result.changed |= keys.changed;
				result.toggleMenu |= keys.toggleMenu;
			}
			if (result.changed) {
				configureModules();
				settingsStore.save(tools);
			}
			toggleMenu = result.toggleMenu;
			if (result.drawn || visualDrawn || compass) canvas.flush();
		}
		const bool constructionClick = playing && !surveying && aim.hit && (tools.builder.enabled || tools.cords.enabled);
		watchesWorldClick = constructionClick || (playing && !surveying && aim.hit && warp);
		watchesMob = playing && !surveying && world.level && features.nbt && tools.nbt.inspectMob;
		watchesFriend = playing && world.level && (features.player & playerBit(PlayerModule::MidClick)) && tools.playerTools[PlayerModule::MidClick];
		// The selection tool owns clicks on command/structure blocks. Without
		// this the native editor would take focus before the next player tick.
		const bool selectsOrigin = constructionClick && tools.cords.enabled && !tools.cords.axeToolMode && aim.hit->kind != HitBlockKind::Other;
		suppressesWorldClick = selectsOrigin || (constructionClick && tools.shouldBlockVanillaClick(aim));
	}
	if (!copiedText.empty()) NativeConstruction::copyExport(copiedText);
	const std::lock_guard lock(state.mutex);
	if (state.lastHud == source && !state.shuttingDown) {
		state.tabGui = tabGui;
		state.capturesKeys = capturesKeys;
		state.editing = editing;
		if (close && state.opened.source == source) state.closeRequested = true;
		if (toggleMenu && state.window && !state.opened.window) state.requested = {source, state.window};
		state.lastBuildWorld = world;
		state.lastAim = std::move(aim);
		state.watchesWorldClick = watchesWorldClick;
		state.suppressesWorldClick = suppressesWorldClick;
		state.watchesMob = watchesMob;
		state.watchesFriend = watchesFriend;
	}
}

enum class CursorAction { None, Release, Restore };

void updateMenu(void* client) {
	{
		const std::lock_guard lock(state.mutex);
		if (state.changingCursor || (state.opened.source.client != client && state.requested.source.client != client)) return;
	}
	const auto world = Native::localWorld(api.base, client);
	const auto buildWorld = world ? Native::buildWorld(api.base, client) : BuildContext{};
	const HudSource source{client, world ? topScene(client) : nullptr, world};
	const bool grabbed = source && api.mouseGrabbed(client);
	const auto now = GetTickCount64();
	const auto foreground = GetForegroundWindow();
	CursorAction action = CursorAction::None;
	bool opened = false, closed = false;
	int menuHotbar = -1;
	std::array<char, 256> typed;
	std::size_t typedCount = 0;
	{
		const std::lock_guard lock(state.mutex);
		if (state.changingCursor) return;
		if (state.opened.source.client == client) {
			const bool sameHud = source && state.opened.source == source;
			if (sameHud) menuHotbar = state.menuHotbar;
			const bool focused = state.opened.window == foreground;
			if (state.shuttingDown || state.closeRequested || !sameHud || (focused && !state.fresh(now))) {
				if (sameHud && focused && !grabbed) action = CursorAction::Restore;
				state.opened = {};
				state.menuHotbar = -1;
				state.capturesKeys = state.editing = false;
				state.closeRequested = false;
				typedCount = state.typedCount;
				std::copy_n(state.typed.begin(), typedCount, typed.begin());
				state.clearEdges();
				closed = true;
			} else if (focused && grabbed) {
				action = CursorAction::Release;
			}
		} else if (state.requested.source.client == client) {
			const auto request = std::exchange(state.requested, {});
			if (!state.shuttingDown && grabbed && state.fresh(now) && source == request.source && request.window == foreground) {
				state.opened = request;
				state.menuHotbar = NativeWorldTools::selectedHotbar(buildWorld);
				state.clearEdges();
				NativeLocalView::holdZoom(false);
				action = CursorAction::Release;
				opened = true;
			} else {
				Diagnostics::write("ClickGUI: queued open skipped after a focus, HUD or mouse state change.");
			}
		}
		state.changingCursor = action != CursorAction::None || closed;
	}

	NativeWorldTools::restoreHotbar(client, buildWorld, menuHotbar);
	if (action == CursorAction::None && !closed) return;
	if (action == CursorAction::Release) api.releaseMouse(client);
	if (action == CursorAction::Restore) api.grabMouse(client);
	const bool released = action == CursorAction::Release && !api.mouseGrabbed(client);
	const bool restored = action == CursorAction::Restore && api.mouseGrabbed(client);
	if (closed) {
		const std::lock_guard lock(drawMutex);
		menu.close({typed.data(), typedCount});
		settingsStore.save(tools);
	}
	{
		const std::lock_guard lock(state.mutex);
		if (action == CursorAction::Release && !released) state.closeRequested = true;
		state.changingCursor = false;
		state.clientIdle.notify_all();
	}
	if (opened) Diagnostics::write(released ? "ClickGUI opened; native mouse released." : "ClickGUI: native mouse release did not take effect.");
	if (closed) Diagnostics::write("ClickGUI closed%s.", restored ? "; native mouse returned" : "");
}

bool keyInput(UINT message, WPARAM key, LPARAM flags, bool capture, bool canOpen, ULONGLONG now) {
	if (key >= state.keys.size()) return false;
	if (message == WM_KEYUP || message == WM_SYSKEYUP) {
		state.keys[key] = false;
		if (key == 'C') NativeLocalView::holdZoom(false);
		return std::exchange(state.consumedKeys[key], false);
	}
	state.keys[key] = true;
	const bool repeated = (flags & (1L << 30)) != 0;
	const KeyChord chord{normalizeKey(static_cast<unsigned>(key)), keyModifiers(state.keys)};
	const bool insertKey = key == VK_INSERT && !chord.mods && !(capture && state.capturesKeys);
	const bool editRepeat = capture && state.editing && (key == VK_LEFT || key == VK_RIGHT || key == VK_DELETE);
	if ((capture || canOpen) && (!repeated || editRepeat) && !reserved(chord) && !insertKey && state.keyPressCount < state.keyPresses.size())
		state.keyPresses[state.keyPressCount++] = {chord, state.typedCount};
	if (state.consumedKeys[key]) return true;
	// Let Windows keep its system shortcuts, including Alt+F4.
	if (reserved(chord) || (message == WM_SYSKEYDOWN && (!capture || key == VK_MENU || key == VK_TAB || key == VK_SPACE))) return false;
	if (key == 'C' && !capture && canOpen && !repeated && features.zoom &&
	    !state.keys[VK_CONTROL] && !state.keys[VK_LCONTROL] && !state.keys[VK_RCONTROL]) NativeLocalView::holdZoom(true);
	bool consume = capture;
	if (insertKey && !repeated && !state.shuttingDown) {
		if (capture) state.closeRequested = true;
		else if (canOpen) {
			state.requested = {state.lastHud, state.window};
			consume = true;
		}
		Diagnostics::write("ClickGUI: Insert %s.", capture ? "close queued" : consume ? "open queued" :
		                   state.fresh(now) ? "ignored; HUD has no native mouse grab" : "ignored; no recent local HUD");
	} else if (capture && key == VK_ESCAPE && !state.capturesKeys) {
		state.closeRequested = true;
	} else if (!capture && canOpen && state.tabGui && key >= VK_LEFT && key <= VK_DOWN) {
		constexpr HudNav directions[]{HudNav::Left, HudNav::Up, HudNav::Right, HudNav::Down};
		if (!repeated && state.navCount < state.nav.size()) state.nav[state.navCount++] = directions[key - VK_LEFT];
		consume = true;
	}
	if (consume && !repeated) state.consumedKeys[key] = true;
	return consume;
}

bool mouseInput(UINT message, WPARAM buttons, LPARAM point, bool capture, bool canOpen, ULONGLONG now) {
	unsigned button = 0;
	switch (message) {
	case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP: button = MK_LBUTTON; break;
	case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_RBUTTONUP: button = MK_RBUTTON; break;
	case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MBUTTONUP: button = MK_MBUTTON; break;
	case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
		button = GET_XBUTTON_WPARAM(buttons) == XBUTTON1 ? MK_XBUTTON1 : MK_XBUTTON2;
		break;
	case WM_MOUSEWHEEL:
		if (capture && !state.closeRequested)
			state.wheelDelta = std::clamp(state.wheelDelta - GET_WHEEL_DELTA_WPARAM(buttons), -8 * WHEEL_DELTA, 8 * WHEEL_DELTA);
		return capture;
	default: return capture;
	}
	const bool release = message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP || message == WM_XBUTTONUP;
	if (release) {
		const bool consumed = (state.consumedButtons & button) != 0;
		state.consumedButtons &= ~button;
		return consumed;
	}
	if (capture) {
		state.consumedButtons |= button;
		if (!state.closeRequested && (button == MK_LBUTTON || button == MK_RBUTTON)) {
			state.click = {GET_X_LPARAM(point), GET_Y_LPARAM(point)};
			(button == MK_LBUTTON ? state.leftPressed : state.rightPressed) = true;
		}
	} else {
		// A release outside the window may not have been delivered. A new
		// vanilla press always owns its following release.
		state.consumedButtons &= ~button;
		if (canOpen && (button == MK_LBUTTON || button == MK_RBUTTON))
			(button == MK_LBUTTON ? state.leftClicks : state.rightClicks).record(now);
		if (canOpen && !state.requested.window && now - state.lastFrame <= 250) {
			if (message == WM_RBUTTONDOWN && state.watchesMob) state.mobPress = ActorPress{state.lastHud, state.lastBuildWorld, now};
			if (message == WM_MBUTTONDOWN && state.watchesFriend) state.friendPress = ActorPress{state.lastHud, state.lastBuildWorld, now};
		}
		if (canOpen && !state.requested.window && button == MK_RBUTTON && state.watchesWorldClick && now - state.lastFrame <= 250) {
			if (!state.worldPress) state.worldPress = WorldPress{state.lastHud.scene, state.lastBuildWorld, state.lastAim, now};
			if (state.suppressesWorldClick) {
				state.consumedButtons |= button;
				return true;
			}
		}
	}
	return capture;
}

void menuText(WPARAM value) {
	const auto append = [](std::wstring_view text) {
		if (text.empty() || text.size() > 256) return;
		if (state.typedCount == state.typed.size()) return;
		const auto written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
		    state.typed.data() + state.typedCount, static_cast<int>(state.typed.size() - state.typedCount), nullptr, nullptr);
		state.typedCount += written;
	};
	if (value == 0x16) {
		auto copied = Clipboard::readDesktopText(state.typed.size());
		const auto end = copied.find_first_of(L"\r\n");
		if (end != copied.npos) copied.resize(end);
		append(copied);
	} else if (value >= 0xD800 && value <= 0xDBFF) {
		state.highSurrogate = static_cast<wchar_t>(value);
	} else if (value >= 0xDC00 && value <= 0xDFFF) {
		const wchar_t pair[]{std::exchange(state.highSurrogate, 0), static_cast<wchar_t>(value)};
		if (pair[0]) append({pair, std::size(pair)});
	} else if (value <= 0xffff && (value == '\r' || value == '\b' || value >= ' ')) {
		state.highSurrogate = 0;
		const auto character = static_cast<wchar_t>(value);
		append({&character, 1});
	}
}

bool handleWindowInput(HWND window, UINT message, WPARAM w, LPARAM l) {
	const bool key = message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP;
	const bool mouse = message >= WM_MOUSEFIRST && message <= WM_MOUSELAST;
	const bool focusLost = message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && !w) || message == WM_DESTROY;
	if (!key && !mouse && !focusLost && message != WM_INPUT && message != WM_CHAR && message != WM_SYSCHAR && message != WM_UNICHAR)
		return false;
	const bool focused = GetForegroundWindow() == window;
	const auto now = GetTickCount64();
	const std::lock_guard lock(state.mutex);
	if (focusLost && state.window == window) {
		state.window = nullptr;
		state.keys = state.consumedKeys = {};
		NativeLocalView::holdZoom(false);
		state.consumedButtons = 0;
		state.requested = {};
		if (message == WM_DESTROY && state.opened.window == window) state.closeRequested = true;
		state.clearEdges();
	}
	if (focusLost || !focused) return false;
	state.window = window;
	const bool capture = state.opened.window == window;
	const bool canOpen = !state.shuttingDown && state.canOpen && state.fresh(now);
	if (key) return keyInput(message, w, l, capture, canOpen, now);
	if (mouse) return mouseInput(message, w, l, capture, canOpen, now);
	if (capture && state.editing && message == WM_CHAR && !state.closeRequested && !state.shuttingDown) menuText(w);
	return capture;
}

LRESULT CALLBACK onWindow(HWND window, UINT message, WPARAM w, LPARAM l) {
	bool consumed = false;
	if (available()) {
		try { consumed = handleWindowInput(window, message, w, l); }
		catch (...) { Diagnostics::write("Horion: could not process window input."); }
	}
	if (consumed) {
		// DefWindowProc owns foreground raw-input cleanup even when the game
		// does not receive the movement events.
		if (message == WM_INPUT) return DefWindowProcW(window, message, w, l);
		return message >= WM_XBUTTONDOWN && message <= WM_XBUTTONDBLCLK ? TRUE : 0;
	}
	return api.originalWindow(window, message, w, l);
}

int __fastcall onRender(void* view, void*, void* context) {
	const auto result = api.originalRender(view, context);
	if (available()) {
		if (!sawRender.exchange(true, std::memory_order_relaxed)) Diagnostics::write("Native ClickGUI render callback reached.");
		try {
			renderHud(view, context);
		} catch (...) {
			const std::lock_guard lock(state.mutex);
			state.closeRequested = state.opened.window != nullptr;
			if (!sawDrawError.exchange(true, std::memory_order_relaxed)) Diagnostics::write("ClickGUI: native HUD drawing failed.");
		}
	}
	return result;
}

bool finishClientShutdown(void* client) {
	std::unique_lock lock(state.mutex);
	if (!state.shuttingDown) return false;
	if (state.constructionCleanup && state.lastHud.client == client) {
		lock.unlock();
		try {
			const auto world = Native::buildWorld(api.base, client);
			if (world.level) {
				auto* sender = NativeConstruction::hudModel(topScene(client), client);
				const std::lock_guard drawLock(drawMutex);
				updateConstructionWorld(world);
				if (sender) {
					const auto save = NativeVisual::worldSaveKey(world);
					const auto cleanup = tools.nativeBatch(world, GetTickCount64(), false, {}, save);
					sendConstructionBatch(sender, client, world, cleanup, !save.empty());
				}
			}
		} catch (...) { Diagnostics::write("AutoBuilder: could not clear the ticking area during shutdown."); }
		lock.lock();
		state.constructionCleanup = false;
		state.clientIdle.notify_all();
	}
	if (state.unloadNotice != UnloadNotice::Pending || state.lastHud.client != client) return true;
	const auto owner = state.lastHud.world;
	state.unloadNotice = UnloadNotice::Posting;
	lock.unlock();
	// Only use the client and GuiData from this live update, never from the worker.
	try {
		if (Native::localWorld(api.base, client) == owner)
			Native::showMessage(client, "[Horion McChinaDev] Uninjected.");
	} catch (...) {
		Diagnostics::write("Could not show the native unload notice.");
	}
	lock.lock();
	state.unloadNotice = UnloadNotice::Complete;
	state.clientIdle.notify_all();
	return true;
}

const void* lootScreen(void* client) {
	const auto foreground = GetForegroundWindow();
	{
		const std::lock_guard lock(state.mutex);
		if (!foreground || state.window != foreground || state.lastHud.client != client || state.shuttingDown ||
		    state.opened.window || state.requested.window) return nullptr;
	}
	return api.mouseGrabbed(client) ? nullptr : topScene(client);
}

int __fastcall onUpdate(void* client, void*, const void* frame) {
	const auto result = api.originalUpdate(client, frame);
	if (!available()) return result;
	updateMenu(client);
	if (features.buildReach) NativeBuildReach::updateClient(client);
	if (features.freelook) NativeCamera::updateClient(client);
	if (features.dayTime) NativeTime::updateClient(client);
	const bool hudPlaying = isPlayingHud(client);
	if (features.misc) NativeMisc::updateClient(client, hudPlaying);
	const bool surveying = features.misc && NativeMisc::surveying(client);
	const bool playing = hudPlaying && !surveying;
	if (features.combat && !playing) NativeCombat::pause(client);
	if (NativeMovement::trackingClient(client)) {
		MovementInput input;
		const auto* scene = topScene(client);
		const auto local = Native::localWorld(api.base, client);
		bool menuOnHud;
		{
			const std::lock_guard lock(state.mutex);
			menuOnHud = atClickGuiHud(client, scene, local);
			if (!menuOnHud) input = movementInput(state.keys);
		}
		NativeMovement::updateClient(client, playing || (menuOnHud && !surveying), input);
	}
	if (finishClientShutdown(client)) return result;
	if (features.mods.available) {
		const auto world = Native::buildWorld(api.base, client);
		const auto* scene = world.level && (features.mods.available & gameModBit(GameMod::Structure)) ? topScene(client) : nullptr;
		const auto* view = hasNativeVtable(api.base, scene, Profile::uiSceneVtable) ? field<const void*>(scene, Profile::uiSceneViewOffset) : nullptr;
		const auto* controller = view ? field<const void*>(view, Profile::uiViewControllerOffset) : nullptr;
		NativeModManager::track(world, world.level ? Native::hostedLevel(api.base, world.localServer) : nullptr, controller);
	}
	if (features.worldTools || features.nbt || features.giveBlockItem || features.player || features.projection || features.compassWaypoints) {
		const auto world = NativeConstruction::currentWorld(client);
		if (features.giveBlockItem || features.player) {
			PlayerSettings settings;
			{
				const std::lock_guard lock(drawMutex);
				settings = tools.playerTools;
			}
			try {
				const auto* scene = world.level && !hudPlaying && settings[PlayerModule::ChestStealer] &&
				                    (features.player & playerBit(PlayerModule::ChestStealer)) ? lootScreen(client) : nullptr;
				if (auto reply = NativeInventory::updateClient(client, world, world.level && playing, settings, scene)) {
					const auto prefix = reply->prefix;
					Native::showMessage(client, std::string(prefix) + reply->message);
					if (!reply->snbt.empty())
						Native::showMessage(client, std::string(prefix) + (exportText(world, prefix, reply->snbt) ?
						                    "Copied to clipboard." : "Could not copy. Use .bh copy to retry."));
				}
			} catch (...) {
				Diagnostics::write("Inventory: client completion failed.");
			}
		}
		{
			const std::lock_guard lock(state.mutex);
			if (state.shuttingDown || state.lastHud.client != client) return result;
			if (!NativeConstruction::sameWorld(world, state.lastBuildWorld)) {
				state.worldPress.reset();
				state.mobPress.reset();
				state.friendPress.reset();
				state.watchesWorldClick = false;
				state.watchesMob = false;
				state.watchesFriend = false;
			}
		}
		NativePlayerTools::trackWorld(world);
		// A level can disappear between player ticks when leaving the world.
		SchematicQueueResult schematic;
		{
			const std::lock_guard lock(drawMutex);
			updateConstructionWorld(world);
			if (features.schematics) schematic = SchematicImport::tick(tools, world, &SchematicImport::pickDesktopFile);
		}
		if (schematic.queued) {
			const std::lock_guard lock(state.mutex);
			if (state.opened.source.client == client && state.opened.source.world == Native::LocalWorld{world.localServer, world.player})
				state.closeRequested = true;
		}
		if (!schematic.message.empty()) {
			Diagnostics::write("%s", schematic.message.c_str());
			Native::showMessage(client, schematic.message);
		}
	}
	return result;
}

}  // namespace

bool available() { return ready.load(std::memory_order_acquire); }

bool install(const std::uint8_t* base, Native::GameStrings strings) {
	using namespace Profile;
	for (const auto& signature : {renderScreenView, windowProc, windowProcRegistration, uiContextFields, uiContextSceneStore,
	                              uiSceneRenderPath, uiHudControllerLoad, guiViewportStore, getFont, mainSceneStackLoad,
	                              mouseGrabState, mouseGrabStore, mouseReleaseStore})
		if (!Native::matches(base, signature)) return false;
	struct VirtualBinding { std::uint32_t table, slot; const Signature& signature; };
	const VirtualBinding bindings[]{
		{clientInstanceVtable, clientGuiSlot, getGuiData}, {clientInstanceVtable, clientUpdateSlot, updateClient},
		{clientInstanceVtable, clientTopSceneSlot, clientTopScene}, {clientInstanceVtable, clientSceneStackSlot, clientSceneStack},
		{clientInstanceVtable, clientMainSceneStackSlot, clientMainSceneStack}, {sceneStackVtable, sceneStackTopSlot, sceneStackTop},
		{clientInstanceVtable, isMouseGrabbedSlot, isMouseGrabbed}, {clientInstanceVtable, grabMouseSlot, grabMouse},
		{clientInstanceVtable, releaseMouseSlot, releaseMouse}, {uiContextVtable, measureTextSlot, measureUiText},
		{uiContextVtable, drawTextSlot, drawUiText}, {uiContextVtable, flushTextSlot, flushUiText},
		{uiContextVtable, fillRectangleSlot, fillUiRectangle}
	};
	for (const auto& binding : bindings)
		if (!Native::matchesVirtual(base, binding.table, binding.slot, binding.signature)) return false;
	features.menuSettings = true;
	features.keybinds = true;
	features.compass = Native::matchesVirtual(base, localPlayerVtable, actorRotationSlot, setActorRotation);
	features.compassWaypoints = features.compass;
	features.hudClickToggle = false;
	api.base = base;
	api.strings = strings;
	api.topOfStack = reinterpret_cast<decltype(api.topOfStack)>(base + sceneStackTop.rva);
	api.mouseGrabbed = reinterpret_cast<decltype(api.mouseGrabbed)>(base + isMouseGrabbed.rva);
	api.grabMouse = reinterpret_cast<decltype(api.grabMouse)>(base + grabMouse.rva);
	api.releaseMouse = reinterpret_cast<decltype(api.releaseMouse)>(base + releaseMouse.rva);
	api.getFont = reinterpret_cast<decltype(api.getFont)>(base + getFont.rva);
	api.measureText = reinterpret_cast<decltype(api.measureText)>(base + measureUiText.rva);
	api.drawText = reinterpret_cast<decltype(api.drawText)>(base + drawUiText.rva);
	api.flushText = reinterpret_cast<decltype(api.flushText)>(base + flushUiText.rva);
	api.fillRect = reinterpret_cast<decltype(api.fillRect)>(base + fillUiRectangle.rva);

	const auto makeHook = [base](const Signature& signature, auto detour, auto& original) {
		void* trampoline = nullptr;
		const auto status = HookLifetime::create(const_cast<std::uint8_t*>(base + signature.rva), reinterpret_cast<void*>(detour), &trampoline);
		if (status == MH_OK) {
			original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(trampoline);
			return true;
		}
		Diagnostics::write("ClickGUI: hook creation failed at RVA 0x%08X: %s.", signature.rva, MH_StatusToString(status));
		return false;
	};
	if (!makeHook(renderScreenView, &onRender, api.originalRender) || !makeHook(updateClient, &onUpdate, api.originalUpdate) ||
	    !makeHook(windowProc, &onWindow, api.originalWindow)) return false;
	for (auto rva : {renderScreenView.rva, updateClient.rva, windowProc.rva}) {
		const auto status = MH_QueueEnableHook(const_cast<std::uint8_t*>(base + rva));
		if (status != MH_OK) {
			Diagnostics::write("ClickGUI: could not queue hook at RVA 0x%08X: %s.", rva, MH_StatusToString(status));
			return false;
		}
	}
	if (const auto status = MH_ApplyQueued(); status != MH_OK) {
		Diagnostics::write("ClickGUI: could not enable native hooks: %s.", MH_StatusToString(status));
		return false;
	}
	const auto localView = NativeLocalView::install(base);
	features.fullBright = localView.fullBright;
	features.sky = localView.sky;
	features.zoom = localView.zoom;
	Diagnostics::write("Visual bindings: FullBright=%d; NightMode/RainbowSky=%d; Zoom=%d.", int(features.fullBright), int(features.sky), int(features.zoom));
	const auto camera = NativeCamera::install(base, &isPlayingHud);
	features.freelook = camera.freelook;
	features.shakeControl = camera.shakeControl;
	Diagnostics::write("Camera bindings: Freelook=%d; NoHurtcam=%d.", int(features.freelook), int(features.shakeControl));
	const auto time = NativeTime::install(base);
	features.timeScale = time.timeScale;
	features.dayTime = time.dayTime;
	Diagnostics::write("Time bindings: Timer=%d; TimeChanger=%d.", int(features.timeScale), int(features.dayTime));
	const auto inventory = NativeInventory::install(base, strings, &observeHostedPlayer);
	features.giveBlockItem = inventory.items;
	features.player = inventory.player;
	features.buildReach = NativeBuildReach::install(base, &inspectPickedActor);
	features.nbt = inventory.mobs && NativeBuildReach::pickingAvailable();
	Diagnostics::write("Inventory bindings: item SNBT=%d; mob SNBT=%d; tools=0x%X.",
	                   int(inventory.items), int(features.nbt), features.player);
	Diagnostics::write("Build Reach bindings: %s.", features.buildReach ? "local cursor and block actions verified" : "unavailable");
	const auto construction = NativeConstruction::install(base, strings, &tickLocalPlayer, &constructionSelection);
	const auto player = NativePlayerTools::install(base, &playingWorld, NativeBuildReach::pickingAvailable());
	features.player |= player.player;
	features.combat = construction.playerTick ? NativeCombat::install(base, inventory.hostTick, player.attack, camera.freelook) : 0;
	Diagnostics::write("Combat bindings: 0x%03X.", features.combat);
	features.worldTools = construction.builder || construction.cords;
	features.autoBuilder = construction.builder;
	features.schematics = construction.builder;
	features.autoCords = construction.cords;
	features.heldItem = construction.axe;
	features.restorePose = construction.restorePose;
	features.constructionSelection = construction.selection;
	features.movement = construction.playerTick ? NativeMovement::install(base) : 0;
	Diagnostics::write("Movement bindings: 0x%06X.", features.movement);
	Diagnostics::write("Construction bindings: AutoBuilder=%d; AutoCords=%d; axe=%d; TP back=%d; selection=%d.", int(construction.builder),
	                   int(construction.cords), int(construction.axe), int(construction.restorePose), int(construction.selection));
	const auto world = construction.playerTick ? NativeWorldTools::install(base, &playingWorld) : NativeWorldTools::Features{};
	features.tickingAreas = construction.builder && inventory.hostTick && NativeWorldTools::constructionProbeAvailable();
	Diagnostics::write("AutoBuilder: dimension terrain probe %s.", features.tickingAreas ? "bound" : "unavailable");
	NativeModManager::install(base, &Native::matches);
	features.mods = NativeModManager::available();
	features.misc = NativeMisc::install(base, strings, &playingWorld, construction, world, camera.freelook);
	Diagnostics::write("Misc bindings: 0x%02X.", features.misc);
	features.autoBridge = world.bridge;
	features.autoPillar = world.pillar;
	features.areaBreak = world.area;
	features.fastBreak = world.fast;
	features.bridgeSpoof = world.bridgeSpoof;
	if (world.chestAssist) features.player |= playerBit(PlayerModule::ChestAura);
	if (world.swingAnim) features.player |= playerBit(PlayerModule::NoSwing);
	const auto visual = NativeVisual::install(base);
	features.projection = visual.projection;
	features.actors = visual.actors;
	features.armor = visual.armor;
	features.terrainVisuals = visual.terrain;
	if (visual.actors) features.player |= playerBit(PlayerModule::AntiBot);
	Diagnostics::write("Visual markers: projection=%d; actors=%d; terrain=%d; armor=%d; waypoint storage=%d.",
	                   int(visual.projection), int(visual.actors), int(visual.terrain), int(visual.armor), int(visual.waypointStorage));
	Diagnostics::write("World bindings: Scaffold=%d; Spoof=%d; Tower=%d; Nuker=%d; InstaBreak=%d.",
	                   int(world.bridge), int(world.bridgeSpoof), int(world.pillar), int(world.area), int(world.fast));
	Diagnostics::write("Player bindings: 0x%03X.", features.player);
	const auto folder = desktopSettingsFolder(DesktopHost::McChinaDev);
	settingsStore.load(folder, tools);
	waypoints = WaypointList(folder);
	tools.builder.enabled &= features.autoBuilder;
	tools.cords.enabled &= features.autoCords;
	configureModules();
	ready.store(true, std::memory_order_release);
	Diagnostics::write("Native ClickGUI installed; press Insert in a locally hosted world. Compass=%s.", features.compass ? "verified" : "unavailable");
	return true;
}

bool prepareUnload(bool chatFeedback) {
	if (!available()) return true;
	{
		std::unique_lock lock(state.mutex);
		state.shuttingDown = true;
		state.requested = {};
		if (!state.clientIdle.wait_for(lock, std::chrono::seconds(2), [] { return !state.opened.window && !state.changingCursor; }))
			return false;
	}
	bool cleanup;
	{
		const std::lock_guard lock(drawMutex);
		cleanup = !tools.pendingAreaRemovals.empty() || tools.hasActiveTickingArea();
	}
	if (cleanup) {
		std::unique_lock lock(state.mutex);
		if (state.lastHud.client) {
			state.constructionCleanup = true;
			if (!state.clientIdle.wait_for(lock, std::chrono::seconds(2), [] { return !state.constructionCleanup; })) return false;
		}
	}
	if (!NativeCamera::prepareUnload() || !NativeMovement::prepareUnload() || !NativeMisc::prepareUnload() || !SchematicImport::idle()) return false;
	{
		const std::lock_guard lock(drawMutex);
		settingsStore.save(tools, true);
	}
	if (chatFeedback) {
		std::unique_lock lock(state.mutex);
		if (state.lastHud && state.unloadNotice == UnloadNotice::Idle) {
			state.unloadNotice = UnloadNotice::Pending;
			state.clientIdle.wait_for(lock, std::chrono::milliseconds(300), [] { return state.unloadNotice == UnloadNotice::Complete; });
			if (state.unloadNotice == UnloadNotice::Pending) state.unloadNotice = UnloadNotice::Idle;
		}
	}
	return true;
}

std::string copyLastExport(void* client) {
	if (!available() || (!features.autoCords && !features.nbt && !features.giveBlockItem)) return "[Horion] Clipboard export is unavailable.";
	const auto world = NativeConstruction::currentWorld(client);
	std::string text;
	std::string_view prefix;
	{
		const std::lock_guard lock(drawMutex);
		if (world.level && NativeConstruction::sameWorld(world, constructionWorld)) {
			text = lastExport;
			prefix = exportPrefix;
		}
	}
	if (text.empty()) return "[Horion] No text has been exported in this world yet.";
	return std::string(prefix) + (NativeConstruction::copyExport(text) ? "Copied to clipboard." :
	                             "Could not copy. Keep the game in focus and retry .bh copy.");
}

std::string pathCommand(void* client, std::string_view args) {
	if (!available()) return "[Movement] The local movement adapter is unavailable.";
	const auto world = NativeConstruction::currentWorld(client);
	const std::lock_guard lock(drawMutex);
	return "[Movement] " + NativeMovement::command(client, world, args, tools.movement);
}

std::string waypointCommand(void* client, std::string_view args) {
	if (!available() || (!features.projection && !features.compassWaypoints)) return "[Waypoints] Visual markers are unavailable.";
	auto world = NativeConstruction::currentWorld(client);
	if (world.player) world.feet.y = field<float>(world.player, Profile::actorFeetYOffset);
	const std::lock_guard lock(drawMutex);
	updateConstructionWorld(world);
	return "[Waypoints] " + waypoints.command(args, world);
}

std::string itemCommand(void* client, std::string_view args) {
	using Operation = NativeInventory::Operation;
	constexpr std::string_view whitespace = " \t\r\n";
	const auto trim = [whitespace](std::string_view value) {
		return value.substr(std::min(value.find_first_not_of(whitespace), value.size()));
	};
	args = trim(args);
	std::string verb(args.substr(0, args.find_first_of(whitespace)));
	for (auto& ch : verb) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
	args = trim(args.substr(verb.size()));
	Operation op = Operation::ReadFull;
	if (verb == "read") {
		const std::lock_guard lock(drawMutex);
		op = tools.nbt.fullItemRead ? Operation::ReadFull : Operation::ReadTag;
	} else if (verb == "load") op = Operation::Replace;
	else if (verb == "give") op = Operation::Give;
	else if (verb != "save") return "[NBT] .nbt read/save [slot] | .nbt load [slot] [SNBT] | .nbt give [SNBT]";
	if (!available() || !features.giveBlockItem) return "[NBT] The native item editor is unavailable.";
	const auto world = NativeConstruction::currentWorld(client);
	if (!world.level) return "[NBT] Join a locally hosted world first.";
	std::optional<int> slot;
	if (op != Operation::Give && !args.empty() && args.front() != '{') {
		const auto word = args.substr(0, args.find_first_of(whitespace));
		int value = -1;
		const auto end = word.data() + word.size();
		const auto parsed = std::from_chars(word.data(), end, value);
		if (parsed.ec != std::errc{} || parsed.ptr != end || value < 0 || value >= 36)
			return "[NBT] Slot must be 0-35; omit it to use the selected hotbar slot.";
		slot = value;
		args = trim(args.substr(word.size()));
	}
	const bool read = op == Operation::ReadFull || op == Operation::ReadTag;
	if (read && !args.empty()) return "[NBT] Usage: .nbt read/save [slot]";
	std::string clipboard;
	if (!read && args.empty()) {
		const auto wide = Clipboard::readDesktopText(itemSnbtLimit);
		const int length = static_cast<int>(wide.size());
		const int size = length ? WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, nullptr, 0, nullptr, nullptr) : 0;
		if (!size || size > static_cast<int>(itemSnbtLimit)) return "[NBT] No readable SNBT in the clipboard (limit 32 KiB).";
		clipboard.resize(size);
		if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, clipboard.data(), size, nullptr, nullptr) != size)
			return "[NBT] Could not read the clipboard as UTF-8.";
		args = clipboard;
	}
	{
		const std::lock_guard lock(drawMutex);
		updateConstructionWorld(world);
	}
	const auto error = NativeInventory::submit(world, op, slot, args);
	return error.empty() ? "[NBT] Inventory request queued." : "[NBT] " + error;
}

std::string inventoryCommand(void* client, std::string_view args) {
	if (!available()) return "[InventoryCleaner] Native inventory bindings are unavailable.";
	const auto world = NativeConstruction::currentWorld(client);
	PlayerSettings settings;
	{
		const std::lock_guard lock(drawMutex);
		settings = tools.playerTools;
	}
	return "[InventoryCleaner] " + std::string(NativeInventory::cleanerCommand(world, args, settings));
}

std::string settingsCommand(void* client, std::string_view args, bool clear, bool save) {
	if (!available() || !NativeConstruction::currentWorld(client).level) return "[Horion] Join a locally hosted world first.";
	const std::lock_guard lock(drawMutex);
	if (save) {
		return settingsStore.save(tools, true) ? "[Horion] Config saved." : "[Horion] Config could not be saved.";
	}
	return "[Horion] " + bindModule(tools, features, args, clear);
}

std::string friendCommand(void* client, std::string_view args) {
	if (!available()) return "[Friends] Native player bindings are unavailable.";
	return "[Friends] " + NativePlayerTools::friendCommand(NativeConstruction::currentWorld(client), args);
}

std::string buildReachCommand(const void* client, bool update, std::optional<float> requested) {
	if (!available() || !features.buildReach) return "[Build Reach] Native block bindings are unavailable.";
	if (!NativeBuildReach::local(client)) return "[Build Reach] Join a locally hosted world first.";
	if (update && !requested) return "[Build Reach] Use .bh reach <7-200|off>.";
	const std::lock_guard lock(drawMutex);
	auto& settings = tools.localView;
	if (update) {
		settings.buildReach = *requested > 0.f;
		if (settings.buildReach) settings.localReach = *requested;
		NativeBuildReach::configure(settings);
		settingsStore.save(tools);
	}
	if (!settings.buildReach) return "[Build Reach] Off; vanilla block range. Use .bh reach <7-200>.";
	char text[100];
	std::snprintf(text, sizeof(text), "[Build Reach] Local block range: %.1f blocks.", double(settings.localReach));
	return text;
}

}  // namespace Horion::McChinaDev::NativeClickGui
