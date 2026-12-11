#include "../Horion/Common/ClickGui.h"
#include "../Horion/Common/Hud.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>

using namespace Horion::Win32;

namespace {

struct TestCanvas : MenuCanvas {
	std::vector<std::string> labels;
	void rectangle(MenuRect, MenuColor) override {}
	void text(float, float, float, MenuColor, std::string_view value) override { labels.emplace_back(value); }
	float textWidth(std::string_view value, float size) override { return value.size() * 6.f * size; }
	bool has(std::string_view value) const { return std::find(labels.begin(), labels.end(), value) != labels.end(); }
};

struct PositionedCanvas : TestCanvas {
	std::map<std::string, std::array<float, 2>, std::less<>> positions;
	std::vector<std::pair<MenuRect, MenuColor>> fills;
	void rectangle(MenuRect rect, MenuColor color) override { fills.emplace_back(rect, color); }
	void text(float x, float y, float size, MenuColor color, std::string_view value) override {
		TestCanvas::text(x, y, size, color, value);
		positions[std::string(value)] = {x, y};
	}
};

void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}

}  // namespace

int main() {
	Construction tools;
	ClickGui menu;
	TestCanvas canvas;
	const BuildAim aim{BlockHit{{1, 64, 4}, 1}, ViewAngles{0, 90}, "stone"};
	auto draw = [&](float x = 0, float y = 0, bool left = false, bool right = false, bool held = false,
	                std::string_view keys = {}, bool world = true, bool localFeatures = false) {
		canvas.labels.clear();
		menu.draw(canvas, {480, 252, x, y, left, right, held, 0, keys}, tools, aim,
		          {world, true, true, localFeatures, localFeatures});
	};
	const float worldX = 480.f / 7.f * 4.f;
	const float visualX = 480.f / 7.f;
	draw();
	check(canvas.has("Visual") && canvas.has("World") && canvas.has("HUD") && canvas.has("AutoCords") && canvas.has("AutoBuilder"),
	      "Keep the original module/category names");
	check(!canvas.has("Create plan") && !canvas.has("Block length:"), "Do not show the temporary planner or expanded settings by default");
	draw(worldX + 3, 18, true);
	check(tools.builder.enabled, "Left click toggles AutoBuilder");
	draw(worldX + 3, 18, false, true);
	draw();
	check(canvas.has("Block length:") && canvas.has("Sticky mode"), "Right click reveals original settings");
	draw(worldX + 12, 38, true);
	check(menu.editing(), "Activate the block length field");
	draw(0, 0, false, false, false, "32");
	check(tools.builder.blockLengthText.empty(), "Do not apply a partially edited value");
	menu.close("\r");
	check(tools.builder.blockLengthText == "32" && !menu.editing(), "Commit text on Enter or menu close");

	draw(visualX + 2, 18, false, true);
	draw(visualX + 12, 28, true);
	check(tools.hud.coordinates, "Coordinates are a HUD setting, not a separate tab");
	canvas.labels.clear();
	drawCoordinates(canvas, tools.hud, {-0.1f, 64.6f, 40.1f});
	check(canvas.has("X: -1") && canvas.has("Y: 64") && canvas.has("Z: 40"), "Draw the original XYZ readout");

	draw(worldX + 3, 8, false, true);
	for (int i = 0; i < 60; ++i)
		draw();
	check(canvas.has("World") && !canvas.has("AutoBuilder"), "Right click on a category header collapses the window");
	draw(0, 0, false, false, false, {}, false);
	check(!canvas.has("World"), "Do not list modules when the world bindings failed validation");
	check(!canvas.has("Build Reach") && !canvas.has("FullBright"), "Do not list unbound local-view modules");
	draw(0, 0, false, false, false, {}, true, true);
	check(canvas.has("Player") && canvas.has("Build Reach") && canvas.has("FullBright"), "Show validated local-view modules");
	const float playerX = 480.f / 7.f * 3.f;
	draw(playerX + 3, 18, true, false, false, {}, true, true);
	check(tools.localView.buildReach, "Toggle Build Reach in Player");
	draw(playerX + 3, 18, true, false, false, {}, true, true);
	check(!tools.localView.buildReach, "Build Reach can still be switched off from its label");
	draw(playerX + 3, 18, false, true, false, {}, true, true);
	draw(0, 0, false, false, false, {}, true, true);
	check(canvas.has("Local reach:") && !canvas.has("Server reach:"), "Only show a local reach setting");
	draw(playerX + 30, 28, true, false, false, {}, true, true);
	check(tools.localView.buildReach && tools.localView.localReach > LocalViewSettings::minReach &&
	      tools.localView.localReach < LocalViewSettings::maxReach,
	      "Changing Local reach activates Build Reach just like the chat command, even if release arrives before render");
	draw(playerX + 30, 38, true, false, true, {}, true, true);
	draw(playerX + 110, 44, false, false, true, {}, true, true);
	check(tools.localView.localReach == LocalViewSettings::maxReach, "Keep updating a dragged reach slider outside the row");
	draw(visualX + 3, 18, true, false, false, {}, true, true);
	check(tools.localView.fullBright, "Toggle FullBright in Visual");

	ClickGui inventoryMenu;
	inventoryMenu.draw(canvas, {480, 252, worldX + 3, 28, false, true, false, 0, {}}, tools, aim, {true});
	canvas.labels.clear();
	inventoryMenu.draw(canvas, {480, 252, 0, 0, false, false, false, 0, {}}, tools, aim, {true});
	check(canvas.has("SetBlock") && !canvas.has("Give block item"), "Do not show Give block item without verified inventory bindings");
	check(!canvas.has("~ masked") && !canvas.has("  ~ move"), "Clone choices are not actionable in SetBlock mode");
	canvas.labels.clear();
	inventoryMenu.draw(canvas, {480, 252, 0, 0, false, false, false, 0, {}}, tools, aim, {true, true, true, true, true, true});
	check(canvas.has("Give block item") && !tools.cords.giveBlockItem, "Show the original item option, off by default");
	tools.setCordsMode(CordsMode::Clone);
	canvas.labels.clear();
	inventoryMenu.draw(canvas, {480, 252, 0, 0, false, false, false, 0, {}}, tools, aim, {true});
	check(canvas.has("~ masked") && !canvas.has("  ~ move"), "Only offer movement once Clone has an active mask");
	tools.setCloneMask(CloneMask::Masked);
	canvas.labels.clear();
	inventoryMenu.draw(canvas, {480, 252, 0, 0, false, false, false, 0, {}}, tools, aim, {true});
	check(canvas.has("~ masked") && canvas.has("  ~ move"), "Offer move choices for Clone with a mask");

	ClickGui compassMenu;
	Construction compassTools;
	auto drawCompassMenu = [&](float x = 0.f, float y = 0.f, bool left = false, bool right = false) {
		canvas.labels.clear();
		compassMenu.draw(canvas, {480, 252, x, y, left, right, false, 0, {}}, compassTools, aim, {});
	};
	drawCompassMenu();
	check(canvas.has("Compass") && !compassTools.compass.enabled && !canvas.has("Range:"), "Compass is listed but disabled by default");
	drawCompassMenu(visualX + 3.f, 28.f, true);
	check(compassTools.compass.enabled, "Left click toggles Compass separately from HUD");
	drawCompassMenu(visualX + 3.f, 28.f, false, true);
	drawCompassMenu();
	check(canvas.has("Opacity:") && canvas.has("Range:") && canvas.has("Use X/Z labels") && canvas.has("Show Waypoints"),
	      "Right click opens the compass settings");
	drawCompassMenu(visualX + 12.f, 40.f, true);
	drawCompassMenu(visualX + 12.f, 60.f, true);
	drawCompassMenu(visualX + 12.f, 80.f, true);
	check(compassTools.compass.opacity < .5f && compassTools.compass.range < 90 && !compassTools.compass.useXZ,
	      "Change opacity, angular range and label mode from ClickGUI");
	drawCompassMenu(visualX + 3.f, 18.f, true);
	check(!compassTools.hud.enabled && compassTools.compass.enabled, "The coordinates HUD switch does not disable Compass");

	ClickGui extraMenu;
	Construction extras;
	ClickGuiFeatures extraFeatures;
	extraFeatures.nbt = extraFeatures.giveBlockItem = extraFeatures.sky = extraFeatures.zoom = extraFeatures.timeScale = true;
	auto drawExtras = [&](float x = 0.f, float y = 0.f, bool left = false, bool right = false) {
		canvas.labels.clear();
		extraMenu.draw(canvas, {480, 252, x, y, left, right, false, 0, {}}, extras, aim, extraFeatures);
	};
	drawExtras();
	check(canvas.has("Nbt") && canvas.has("NbtReadFix") && canvas.has("NightMode") && canvas.has("RainbowSky") &&
	      canvas.has("Zoom") && canvas.has("Misc") && canvas.has("Timer"), "List each validated optional module in its original category");
	const auto collapsedLabels = canvas.labels;
	check(!extras.nbt.inspectMob && extras.nbt.fullItemRead && !extras.localView.zoom && !extras.localView.timeScale,
	      "Keep camera, speed and mob export opt-in, while still reading full item stacks by default");
	drawExtras(playerX + 2.f, 18.f, false, true);
	drawExtras(playerX + 2.f, 28.f, false, true);
	drawExtras();
	check(!extraMenu.editing() && canvas.labels == collapsedLabels, "NBT modules are switches without expandable settings");
	drawExtras(playerX + 2.f, 18.f, true);
	drawExtras(playerX + 2.f, 28.f, true);
	check(extras.nbt.inspectMob && !extras.nbt.fullItemRead, "Mob inspection and item export format are independent");
	drawExtras(visualX + 2.f, 38.f, true);
	check(extras.localView.sky == SkyMode::Night, "NightMode selects the dark environment");
	drawExtras(visualX + 2.f, 48.f, true);
	check(extras.localView.sky == SkyMode::Rainbow, "RainbowSky replaces NightMode instead of layering both");
	drawExtras(visualX + 2.f, 59.f, false, true);
	drawExtras();
	check(canvas.has("Magnification:") && canvas.has("Smooth"), "Zoom exposes magnification and smooth transition settings");
	drawExtras(480.f / 7.f * 5.5f + 3.f, 18.f, false, true);
	drawExtras();
	check(canvas.has("Ticks per second:"), "Timer exposes a numeric rate instead of altering world time of day");

	ClickGui worldMenu;
	Construction worlds;
	ClickGuiFeatures worldFeatures;
	worldFeatures.worldTools = true;
	worldFeatures.autoBridge = worldFeatures.autoPillar = worldFeatures.areaBreak = worldFeatures.fastBreak = true;
	auto drawWorld = [&](float y = 0.f, bool left = false, bool right = false) {
		canvas.labels.clear();
		worldMenu.draw(canvas, {480, 252, worldX + 3.f, y, left, right, false, 0, {}}, worlds, aim, worldFeatures);
	};
	drawWorld();
	for (const auto name : {"AutoBuilder", "AutoCords", "Scaffold", "Tower", "Nuker", "InstaBreak"})
		check(canvas.has(name), "The World window contains all six original modules when bound");
	check(!worlds.worldTools.bridge && !worlds.worldTools.pillar && !worlds.worldTools.area && !worlds.worldTools.autoDestroy &&
	      !worlds.worldTools.fastBreak, "Placement and excavation remain opt-in");
	drawWorld(38.f, true);
	drawWorld(48.f, true);
	check(worlds.worldTools.bridge && worlds.worldTools.pillar, "Bridge and pillar toggle independently");
	drawWorld(48.f, false, true);
	drawWorld();
	check(canvas.has("Motion:"), "Pillar retains its motion setting");
	drawWorld(48.f, false, true);
	drawWorld(59.f, false, true);
	drawWorld();
	check(canvas.has("Radius:") && canvas.has("Veinminer") && canvas.has("Auto destroy"), "Expose the manual and automatic clearing settings");
	drawWorld(59.f, false, true);
	drawWorld(70.f, false, true);
	drawWorld();
	check(canvas.has("Mining speed (x):"), "InstaBreak adjusts native mining speed");
	worldFeatures.areaBreak = false;
	drawWorld();
	check(canvas.has("Scaffold") && canvas.has("InstaBreak") && !canvas.has("Nuker"), "Hide only the World helper with an unverified binding");
	worldFeatures.bridgeSpoof = true;
	drawWorld(70.f, false, true);
	drawWorld(38.f, false, true);
	drawWorld();
	check(canvas.has("Spoof") && !worlds.worldTools.bridgeSpoof, "Scaffold restores its Spoof checkbox, off by default");
	canvas.labels.clear();
	worldMenu.draw(canvas, {480, 252, worldX + 12.f, 48.f, true, false, false, 0, {}}, worlds, aim, worldFeatures);
	check(worlds.worldTools.bridgeSpoof, "The Spoof checkbox changes the actual hotbar setting");

	ClickGui visualMenu;
	Construction presentation;
	ClickGuiFeatures visuals;
	visuals.menuSettings = visuals.fullBright = visuals.sky = visuals.zoom = visuals.armor = visuals.actors = true;
	visuals.projection = visuals.terrainVisuals = visuals.dayTime = visuals.freelook = visuals.shakeControl = true;
	const auto drawVisual = [&](float y, bool l = false, bool r = false) {
		canvas.labels.clear();
		visualMenu.draw(canvas, {480, 480, visualX + 4.f, y, l, r, false, 0, {}}, presentation, aim, visuals);
	};
	drawVisual(0);
	for (const auto name : {"FullBright", "HUD", "Compass", "NightMode", "RainbowSky", "Zoom", "ClickGUI", "ESP",
	                       "Tracer", "NameTags", "ChestESP", "Xray", "Radar", "Waypoints", "TimeChanger", "Freelook", "NoHurtcam"})
		check(canvas.has(name), "List all 17 Visual modules with validated bindings");
	drawVisual(28, false, true);
	drawVisual(0);
	for (const auto name : {"TabGui", "ArrayList", "ClickToggle", "Watermark", "Coordinates", "Show Keybinds", "Show ArmorHUD",
	                       "Keystrokes", "Show FPS", "Show CPS", "Always show", "Scale:"})
		check(canvas.has(name), "Expose every native HUD setting");
	drawVisual(28, false, true);
	drawVisual(82, true);
	check(visualMenu.takeCloseRequest(), "ClickGUI can close its own window without losing the Insert binding");

	ClickGui movementMenu;
	Construction moving;
	ClickGuiFeatures moves;
	moves.movement = allMoveModules;
	const float movementX = 4.f + 592.f * movementCategory / (movementCategory + 1);
	const auto drawMovement = [&](float y = 0, bool l = false, bool r = false, int scroll = 0, float height = 330) {
		canvas.labels.clear();
		movementMenu.draw(canvas, {600, height, movementX + 3.f, y, l, r, false, scroll, {}}, moving, aim, moves);
	};
	drawMovement();
	check(canvas.has("Movement"), "Show the fifth ClickGUI window when any movement binding is available");
	constexpr std::string_view registered[]{"AirStuck", "AirSwim", "AutoSneak", "AutoSprint", "CubeGlide", "NoFall", "FollowPath",
	    "Bhop", "Fly", "InventoryMove", "AirJump", "HighJump", "FastLadder", "Glide", "Spectator", "NoSlowDown", "Speed",
	    "Step", "Jetpack", "Velocity", "AntiVoid", "Spider", "Jesus", "NoWeb"};
	check(std::size(registered) == moveCount, "Use the registered original Movement catalog");
	for (const auto name : registered) check(canvas.has(name), "Show each of the 24 registered Movement modules");
	check(!canvas.has("Phase") && !canvas.has("AutoGapple"), "Do not add modules that the original manager never registered");
	drawMovement(18, true);
	check(moving.movement[MoveModule::AirStuck], "ClickGUI toggles the real Movement settings");
	drawMovement(49, false, true);
	drawMovement();
	check(canvas.has("All directions"), "Right-click exposes the module's settings");
	drawMovement(49, false, true);
	drawMovement(120, false, false, 20, 180);
	check(canvas.has("NoWeb") && !canvas.has("AirStuck"), "Scroll the 24-module Movement window to the last row");
	moves.movement = moveBit(MoveModule::AirStuck);
	drawMovement();
	check(canvas.has("Movement") && canvas.has("AirStuck") && !canvas.has("NoWeb"), "Gate modules separately on their native bindings");
	moves.movement = 0;
	drawMovement();
	check(!canvas.has("Movement") && !canvas.has("AirStuck"), "Do not show an empty Movement window");

	ClickGui playerMenu;
	Construction helpers;
	ClickGuiFeatures playerFeatures;
	playerFeatures.player = allPlayerModules;
	playerFeatures.buildReach = playerFeatures.nbt = playerFeatures.giveBlockItem = true;
	const auto drawPlayer = [&](float y = 0.f, bool left = false, bool right = false) {
		canvas.labels.clear();
		playerMenu.draw(canvas, {480, 350, playerX + 4, y, left, right, false, 0, {}}, helpers, aim, playerFeatures);
	};
	drawPlayer();
	for (const auto name : {"Player", "Build Reach", "Nbt", "NbtReadFix", "AutoArmor", "ChestAura", "AntiBot", "NoFriends",
	                       "InventoryCleaner", "MidClick", "FastEat", "StackableItem", "NoSwing", "AutoTotem"})
		check(canvas.has(name), "Keep existing Player tools and show the new bound rows");
	check(canvas.has("ChestStealer") && !helpers.playerTools[PlayerModule::ChestStealer], "Show the transfer module only when bound; leave it off by default");
	drawPlayer(60, true);
	check(helpers.playerTools[PlayerModule::ChestAura], "ClickGUI toggles ChestAura without enabling another Player tool");
	drawPlayer(60, false, true);
	drawPlayer();
	check(canvas.has("Range:"), "Player module settings expand on right-click");
	playerFeatures.player = playerBit(PlayerModule::NoSwing);
	drawPlayer();
	check(canvas.has("NoSwing") && !canvas.has("ChestAura") && canvas.has("Build Reach"), "Unavailable Player options do not affect existing tools");
	check(!canvas.has("ChestStealer"), "Hide ChestStealer when the chest bindings are unavailable");

	ClickGui finalMenus;
	Construction finalTools;
	ClickGuiFeatures ports;
	ports.player = playerBit(PlayerModule::ChestStealer);
	for (unsigned i = 0; i < combatCount; ++i) ports.combat |= combatBit(static_cast<CombatModule>(i));
	for (unsigned i = 0; i < miscCount; ++i) ports.misc |= miscBit(static_cast<MiscModule>(i));
	canvas.labels.clear();
	finalMenus.draw(canvas, {720, 300, 0, 0, false, false, false, 0, {}}, finalTools, aim, ports);
	check(canvas.has("Combat") && canvas.has("Misc") && canvas.has("ChestStealer") &&
	      canvas.has("BowAimbot") && canvas.has("NoPaintingCrash") && canvas.has("Vanilla+"), "Show the remaining bound gameplay modules");
	finalMenus.draw(canvas, {720, 300, 720.f / 7.f * 2.f + 3, 18, true, false, false, 0, {}}, finalTools, aim, ports);
	check(finalTools.combat[CombatModule::AutoClicker] && !finalTools.misc[MiscModule::Fucker], "The Combat window has independent controls");

	ClickGui fullMenu;
	ports.movement = allMoveModules;
	ports.worldTools = true;
	const float combatX = 4.f + 712.f * combatCategory / toolCategories.size();
	fullMenu.draw(canvas, {720, 300, combatX + 3, 18, true, false, false, 0, {}}, finalTools, aim, ports);
	check(!finalTools.combat[CombatModule::AutoClicker] && !finalTools.movement[MoveModule::AirStuck],
	      "Combat also receives mouse clicks when all six categories are visible");

	ClickGui compactMenu;
	ports.player = allPlayerModules;
	ports.buildReach = true;
	const float compactWorld = 4.f + 392.f * 2 / toolCategories.size();
	const float compactCombat = 4.f + 392.f * combatCategory / toolCategories.size();
	compactMenu.draw(canvas, {400, 250, compactWorld + 4, 18, false, true, false, 0, {}}, finalTools, aim, ports);
	canvas.labels.clear();
	compactMenu.draw(canvas, {400, 250, 0, 0, false, false, false, 0, {}}, finalTools, aim, ports);
	check(canvas.has("Block length:") && !canvas.has("Local reach:"), "The visible World row receives a right-click over the Player panel");
	compactMenu.draw(canvas, {400, 250, compactCombat + 3, 18, true, false, false, 0, {}}, finalTools, aim, ports);
	check(finalTools.combat[CombatModule::AutoClicker] && !finalTools.movement[MoveModule::AirStuck],
	      "The visible Combat row receives a click over the Movement panel");

	Construction bindings;
	ClickGuiFeatures shortcuts;
	shortcuts.keybinds = shortcuts.fullBright = true;
	check(bindModule(bindings, shortcuts, "fullbright shift+ctrl+k", false).find("Ctrl+Shift+K") != std::string::npos,
	      "A case-insensitive bind accepts either modifier order and prints a normalized label");
	const MenuKeyPress wrong[]{{{'K', Ctrl}, 0}, {{'K', Ctrl | Shift | Alt}, 0}};
	check(!applyModuleKeys(bindings, shortcuts, wrong, std::size(wrong)).changed, "A keybind needs the exact modifier mask");
	const MenuKeyPress right[]{{{'K', Ctrl | Shift}, 0}};
	check(applyModuleKeys(bindings, shortcuts, right, 1).changed && bindings.localView.fullBright, "A matching chord toggles once");
	bindModule(bindings, shortcuts, "FullBright", true);
	check(!applyModuleKeys(bindings, shortcuts, right, 1).changed, "Unbind clears both key and modifiers");
	bindModule(bindings, shortcuts, "FullBright alt", false);
	const MenuKeyPress alt[]{{{0x12, Alt}, 0}};
	check(applyModuleKeys(bindings, shortcuts, alt, 1).changed && !bindings.localView.fullBright, "A legacy modifier-only bind still works");

	ClickGui editor;
	Construction text;
	editor.draw(canvas, {480, 252, worldX + 3, 18, false, true, false, 0, {}}, text, aim, {true});
	editor.draw(canvas, {480, 252, worldX + 12, 38, true, false, false, 0, {}}, text, aim, {true});
	check(editor.editing(), "Open a text field to edit it");
	const MenuKeyPress edits[]{{{0x25, Shift}, 3}, {{'X', Ctrl}, 3}, {{0x24, 0}, 3}};
	editor.draw(canvas, {480, 252, 0, 0, false, false, false, 0, "1234\r", edits, std::size(edits)}, text, aim, {true});
	check(text.builder.blockLengthText == "412" && editor.takeCopiedText() == "3", "Process text, caret moves and cut in native event order");

	ClickGui importMenu;
	PositionedCanvas importCanvas;
	Construction importer;
	importer.setBuilderMode(BuilderMode::Schematic);
	ClickGuiFeatures importFeatures;
	importFeatures.worldTools = importFeatures.schematics = importFeatures.timeScale = true;
	importFeatures.tickingAreas = true;
	importFeatures.mods.available = gameModBit(GameMod::Fill);
	const auto drawImport = [&](float x = 0, float y = 0, bool right = false) {
		importCanvas.labels.clear();
		importCanvas.positions.clear();
		importCanvas.fills.clear();
		importMenu.draw(importCanvas, {720, 360, x, y, false, right, false, 0, {}}, importer, aim, importFeatures);
	};
	drawImport();
	const auto manager = importCanvas.positions.at("ModManager");
	check(manager[0] >= importCanvas.positions.at("World")[0] && manager[0] < importCanvas.positions.at("Misc")[0],
	      "ModManager belongs to World in ClickGUI");
	const auto builder = importCanvas.positions.at("AutoBuilder");
	drawImport(builder[0] + 2, builder[1] + 2, true);
	drawImport();
	const auto firstMode = importCanvas.positions.at("Line");
	auto previousY = firstMode[1];
	for (const auto mode : {"Sticky", "Schematic", "Shapes"}) {
		const auto p = importCanvas.positions.at(mode);
		check(p[0] == firstMode[0] && p[1] > previousY, "Render every AutoBuilder mode on its own row");
		previousY = p[1];
	}
	const auto filledBlue = [&](const auto& predicate) {
		return std::any_of(importCanvas.fills.begin(), importCanvas.fills.end(), [&](const auto& shape) {
			return shape.second.b > .7f && shape.second.r < .25f && predicate(shape.first);
		});
	};
	const auto selectedY = importCanvas.positions.at("Schematic")[1];
	check(filledBlue([&](MenuRect r) { return r.w == r.h && r.w > 5.f && r.y > selectedY && r.y < selectedY + 3.f; }),
	      "Draw the active mode as a solid blue square");
	const auto hasRule = [&](std::string_view above, std::string_view below) {
		const auto top = importCanvas.positions.at(std::string(above))[1];
		const auto bottom = importCanvas.positions.at(std::string(below))[1];
		return filledBlue([&](MenuRect r) { return r.w > 30.f && r.h == 1.f && r.y > top && r.y < bottom; });
	};
	check(hasRule("Shapes", "Chat messages") && hasRule("Probe far end", "Commands/tick:"), "Draw blue rules between the AutoBuilder setting groups");
	check(std::count(importCanvas.labels.begin(), importCanvas.labels.end(), "Import schematic") == 1 &&
	      !importCanvas.has("Schematic path:") && !importCanvas.has("Open file picker") && !importCanvas.has("Browse schematics"),
	      "Use a single explicit schematic import action");
}
