#include "ClickGui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <type_traits>
#include <utility>

namespace Horion::Win32 {
namespace {

// Layout and input follow Horion/Menu/ClickGui.cpp, restricted to the x86 modules.
constexpr float textPadding = 1.f;
constexpr float textSize = .85f;
constexpr float textHeight = textSize * 10.f;
constexpr float rowHeight = textHeight + 2.f * textPadding;
constexpr float categoryMargin = .5f;
constexpr float paddingRight = 13.5f;
constexpr float scrollStep = 20.f;
constexpr MenuColor moduleColor{13 / 255.f, 29 / 255.f, 48 / 255.f};
constexpr MenuColor selectedModuleColor{28 / 255.f, 107 / 255.f, 201 / 255.f};
constexpr MenuColor background{33 / 255.f, 34 / 255.f, 48 / 255.f, .2f};
constexpr MenuColor white{1.f, 1.f, 1.f};
constexpr MenuColor muted{200 / 255.f, 200 / 255.f, 200 / 255.f};

bool contains(MenuRect rect, float x, float y) {
	return x >= rect.x && y >= rect.y && x < rect.x + rect.w && y < rect.y + rect.h;
}

void border(MenuCanvas& canvas, MenuRect r, MenuColor color, float width = .5f) {
	canvas.rectangle({r.x, r.y, r.w, width}, color);
	canvas.rectangle({r.x, r.y + r.h - width, r.w, width}, color);
	canvas.rectangle({r.x, r.y, width, r.h}, color);
	canvas.rectangle({r.x + r.w - width, r.y, width, r.h}, color);
}

void cross(MenuCanvas& canvas, float x, float y, bool plus) {
	constexpr float length = textHeight / 2.f;
	constexpr float width = .3f;
	canvas.rectangle({x - length / 2.f, y - width / 2.f, length, width}, white);
	if (plus)
		canvas.rectangle({x - width / 2.f, y - length / 2.f, width, length}, white);
}

enum class RowKind { Module, Boolean, Mode, Label, Rule, Text, Slider, Button, Separator, Choice, Keybind };
struct Row {
	std::string_view name;
	RowKind kind;
	bool on = false;
	std::function<void()> activate;
	int moduleIndex = -1;
	bool expandable = false;
	std::string* text = nullptr;
	int* integer = nullptr;
	float* real = nullptr;
	float min = 0.f, max = 1.f;
	bool inlineLabel = false;
	std::array<std::string_view, 4> labels{};
	int choices = 0, choice = 0;
	std::function<void(int)> choose;
	float height() const {
		if (kind == RowKind::Rule) return 8.f;
		if (kind == RowKind::Button) return rowHeight + 4.f;
		return !inlineLabel && (kind == RowKind::Text || kind == RowKind::Slider || kind == RowKind::Choice) ? textHeight + textPadding + rowHeight : rowHeight;
	}
};

}  // namespace

namespace {

bool utf8Trail(char c) { return (static_cast<unsigned char>(c) & 0xc0) == 0x80; }

std::size_t previousChar(std::string_view text, std::size_t position) {
	if (position) --position;
	while (position && utf8Trail(text[position])) --position;
	return position;
}

std::size_t nextChar(std::string_view text, std::size_t position) {
	if (position < text.size()) ++position;
	while (position < text.size() && utf8Trail(text[position])) ++position;
	return position;
}

}  // namespace

void ClickGui::commitText() {
	if (activeText) {
		*activeText = std::move(editBuffer);
		activeText = nullptr;
	}
}

void ClickGui::close(std::string_view keys) {
	applyKeys(keys);
	commitText();
	draggedWindow = -1;
	slider = nullptr;
	bindingModule = {};
}

bool ClickGui::takeCloseRequest() { return std::exchange(closeRequested, false); }
std::string ClickGui::takeCopiedText() { return std::exchange(copiedText, {}); }

void ClickGui::applyKeys(std::string_view text) {
	while (activeText && !text.empty()) {
		const char c = text.front();
		const auto size = nextChar(text, 0);
		const auto first = std::min(caret, selectionAnchor);
		const auto last = std::max(caret, selectionAnchor);
		if (c == '\r') commitText();
		else if (c == '\b') {
			caret = first == last ? previousChar(editBuffer, first) : first;
			editBuffer.erase(caret, last - caret);
			selectionAnchor = caret;
		} else if (static_cast<unsigned char>(c) >= ' ' && c != '\x7f' && !utf8Trail(c) &&
		           editBuffer.size() - (last - first) + size <= 256) {
			editBuffer.replace(first, last - first, text.substr(0, size));
			caret = selectionAnchor = first + size;
		}
		text.remove_prefix(size);
	}
}

void ClickGui::applyKeyPress(KeyChord key, Construction& tools) {
	if (!bindingModule.empty()) {
		if (key.key == 0x1b) bindingModule = {};
		else if (!modifierKey(key.key) && !reserved(key) && key.key) {
			tools.keybinds[std::string(bindingModule)] = key.key == 8 || key.key == 0x2e ? 0 : packedKey(key);
			bindingModule = {};
		}
		return;
	}
	if (!activeText) return;
	const bool control = (key.mods & Ctrl) != 0;
	const auto start = std::min(caret, selectionAnchor);
	const auto finish = std::max(caret, selectionAnchor);
	if (key.key == 0x1b) { activeText = nullptr; return; }
	if (control && key.key == 'A') { selectionAnchor = 0; caret = editBuffer.size(); return; }
	if (control && (key.key == 'C' || key.key == 'X')) {
		if (start != finish) copiedText = editBuffer.substr(start, finish - start);
		if (key.key == 'X' && start != finish) { editBuffer.erase(start, finish - start); caret = selectionAnchor = start; }
		return;
	}
	if (key.key == 0x2e) {
		editBuffer.erase(start, (start == finish ? nextChar(editBuffer, finish) : finish) - start);
		caret = selectionAnchor = start;
		return;
	}
	const auto space = [&](std::size_t i) { return editBuffer[i] == ' ' || editBuffer[i] == '\t'; };
	switch (key.key) {
	case 0x24: caret = 0; break;
	case 0x23: caret = editBuffer.size(); break;
	case 0x25:
		if (control) {
			while (caret && space(previousChar(editBuffer, caret))) caret = previousChar(editBuffer, caret);
			while (caret && !space(previousChar(editBuffer, caret))) caret = previousChar(editBuffer, caret);
		} else caret = !(key.mods & Shift) && start != finish ? start : previousChar(editBuffer, caret);
		break;
	case 0x27:
		if (control) {
			while (caret < editBuffer.size() && !space(caret)) caret = nextChar(editBuffer, caret);
			while (caret < editBuffer.size() && space(caret)) caret = nextChar(editBuffer, caret);
		} else caret = !(key.mods & Shift) && start != finish ? finish : nextChar(editBuffer, caret);
		break;
	default: return;
	}
	if (!(key.mods & Shift)) selectionAnchor = caret;
}

void ClickGui::draw(MenuCanvas& canvas, const MenuInput& input, Construction& tools,
                    const BuildAim& aim, ClickGuiFeatures features) {
	if (input.width <= 0.f || input.height <= 15.f || !std::isfinite(input.width) || !std::isfinite(input.height))
		return;
	bool left = input.leftPressed, right = input.rightPressed;
	int wheel = input.wheel;
	if (!input.leftDown) {
		draggedWindow = -1;
		slider = nullptr;
	}
	if (left && activeText && !contains(activeRect, input.mouseX, input.mouseY))
		commitText();
	std::size_t consumed = 0;
	for (std::size_t i = 0; i < input.keyCount; ++i) {
		const auto& key = input.keys[i];
		const auto end = std::clamp(key.textBefore, consumed, input.text.size());
		applyKeys(input.text.substr(consumed, end - consumed));
		applyKeyPress(key.chord, tools);
		consumed = end;
	}
	applyKeys(input.text.substr(consumed));
	canvas.rectangle({0, 0, input.width, input.height}, background);
	buttonFade *= .82f;

	std::array<std::vector<Row>, toolCategories.size()> settings;
	const auto mod = [](std::vector<Row>& rows, std::string_view name, int index, bool enabled, std::function<void()> action,
	                    bool expandable = true) {
		rows.push_back({name, RowKind::Module, enabled, std::move(action), index, expandable});
	};
	const auto flag = [](std::vector<Row>& rows, std::string_view name, bool value, std::function<void()> action) {
		rows.push_back({name, RowKind::Boolean, value, std::move(action)});
	};
	const auto toggle = [&](std::vector<Row>& rows, std::string_view name, bool& value) {
		flag(rows, name, value, [&value] { value = !value; });
	};
	const auto edit = [](std::vector<Row>& rows, std::string_view name, std::string& value, bool compact = false) {
		Row row{name, RowKind::Text};
		row.text = &value;
		row.inlineLabel = compact;
		rows.push_back(row);
	};
	const auto button = [](std::vector<Row>& rows, std::string_view name, std::function<void()> action) {
		rows.push_back({name, RowKind::Button, false, std::move(action)});
	};
	const auto divider = [](std::vector<Row>& rows, std::string_view name) { rows.push_back({name, RowKind::Separator}); };
	const auto choice = [](std::vector<Row>& rows, std::string_view name, int value, std::initializer_list<std::string_view> labels,
	                       std::function<void(int)> action) {
		Row row{name, RowKind::Choice};
		row.choices = static_cast<int>(labels.size());
		row.choice = value;
		std::copy(labels.begin(), labels.end(), row.labels.begin());
		row.choose = std::move(action);
		rows.push_back(std::move(row));
	};
	const auto modes = [&choice](std::vector<Row>& rows, std::string_view name, auto& value, std::initializer_list<std::string_view> labels) {
		choice(rows, name, static_cast<int>(value), labels, [&value](int next) { value = static_cast<std::remove_reference_t<decltype(value)>>(next); });
	};
	const auto number = [](std::vector<Row>& rows, std::string_view name, auto& value, float min, float max,
	                       std::function<void()> activate = {}) {
		Row row{name, RowKind::Slider};
		using T = std::remove_reference_t<decltype(value)>;
		if constexpr (std::is_same_v<T, int>)
			row.integer = &value;
		else
			row.real = &value;
		row.min = min;
		row.max = max;
		row.activate = std::move(activate);
		rows.push_back(std::move(row));
	};
	auto& visual = settings[0];
	auto& view = tools.localView;
	if (features.fullBright) {
		mod(visual, "FullBright", FullBright, view.fullBright, [&] { view.fullBright = !view.fullBright; }, false);
	}
	mod(visual, "HUD", Hud, tools.hud.enabled, [&] { tools.hud.enabled = !tools.hud.enabled; });
	if (expanded[Hud]) {
		toggle(visual, "Coordinates", tools.hud.coordinates);
		number(visual, "Scale", tools.hud.scale, .5f, 1.5f);
		toggle(visual, "TabGui", tools.hud.tabGui);
		toggle(visual, "ArrayList", tools.hud.arrayList);
		if (features.hudClickToggle)
			toggle(visual, "ClickToggle", tools.hud.clickToggle);
		toggle(visual, "Watermark", tools.hud.watermark);
		toggle(visual, "Show Keybinds", tools.hud.keybinds);
		if (features.armor)
			toggle(visual, "Show ArmorHUD", tools.hud.armor);
		toggle(visual, "Keystrokes", tools.hud.keystrokes);
		toggle(visual, "Show FPS", tools.hud.fps);
		toggle(visual, "Show CPS", tools.hud.cps);
		toggle(visual, "Always show", tools.hud.alwaysShow);
	}
	if (features.compass) {
		auto& compass = tools.compass;
		mod(visual, "Compass", Compass, compass.enabled, [&compass] { compass.enabled = !compass.enabled; });
		if (expanded[Compass]) {
			number(visual, "Opacity", compass.opacity, CompassSettings::minOpacity, CompassSettings::maxOpacity);
			number(visual, "Range", compass.range, CompassSettings::minRange, CompassSettings::maxRange);
			toggle(visual, "Use X/Z labels", compass.useXZ);
			if (features.compassWaypoints)
				toggle(visual, "Show Waypoints", compass.showWaypoints);
		}
	}
	if (features.sky) {
		mod(visual, "NightMode", Night, view.sky == SkyMode::Night, [&] {
			view.sky = view.sky == SkyMode::Night ? SkyMode::Vanilla : SkyMode::Night;
		}, false);
		mod(visual, "RainbowSky", Rainbow, view.sky == SkyMode::Rainbow, [&] {
			view.sky = view.sky == SkyMode::Rainbow ? SkyMode::Vanilla : SkyMode::Rainbow;
		}, false);
	}
	if (features.zoom) {
		mod(visual, "Zoom", Zoom, view.zoom, [&] { view.zoom = !view.zoom; });
		if (expanded[Zoom]) {
			number(visual, "Magnification", view.zoomFactor, LocalViewSettings::minZoom, LocalViewSettings::maxZoom);
			toggle(visual, "Smooth", view.smoothZoom);
		}
	}
	auto& extras = tools.visual;
	const auto visualToggle = [&](std::string_view name, Module index, bool& value, bool expandable = false) {
		mod(visual, name, index, value, [&value] { value = !value; }, expandable);
	};
	if (features.menuSettings) {
		mod(visual, "ClickGUI", Menu, true, [&] { closeRequested = true; });
		if (expanded[Menu])
			toggle(visual, "Show Tooltips", extras.showTooltips);
	}
	if (features.projection && features.actors) {
		visualToggle("ESP", Entities, extras.entityOutline, true);
		if (expanded[Entities]) {
			toggle(visual, "rainbow", extras.outlineRainbow);
			toggle(visual, "MobEsp", extras.mobOutline);
			toggle(visual, "2d", extras.outline2d);
		}
		visualToggle("Tracer", Lines, extras.pathLine);
		visualToggle("NameTags", Names, extras.namePlates, features.armor);
		if (expanded[Names] && features.armor)
			toggle(visual, "Display Armor", extras.displayArmor);
	}
	if (features.projection && features.terrainVisuals) {
		visualToggle("ChestESP", Chests, extras.chestOutline);
		visualToggle("Xray", Ores, extras.oreHighlight);
	}
	if (features.actors) {
		visualToggle("Radar", Map, extras.minimap, true);
		if (expanded[Map]) {
			toggle(visual, "Show Grid", extras.minimapGrid);
			number(visual, "Size", extras.minimapSize, 50, 200);
			number(visual, "Pixel Size", extras.minimapPixel, 2.f, 4.f);
			number(visual, "Zoom", extras.minimapZoom, .25f, 4.f);
			number(visual, "Background Opacity", extras.minimapBackground, .1f, 1.f);
			number(visual, "Pixel Opacity", extras.minimapOpacity, .1f, 1.f);
		}
	}
	if (features.projection) {
		visualToggle("Waypoints", Points, extras.waypoints, true);
		if (expanded[Points]) {
			number(visual, "Size", extras.waypointSize, .3f, 1.6f);
			toggle(visual, "Interdimensional", extras.interdimensional);
			toggle(visual, "Show coordinates", extras.waypointCoords);
		}
	}
	if (features.dayTime) {
		visualToggle("TimeChanger", Day, extras.timeChanger, true);
		if (expanded[Day])
			number(visual, "modifier", extras.dayFraction, .1f, 1.f);
	}
	if (features.freelook)
		visualToggle("Freelook", Look, extras.freelook);
	if (features.shakeControl)
		visualToggle("NoHurtcam", Shake, extras.shakeControl);
	auto& player = settings[1];
	if (features.buildReach) {
		mod(player, "Build Reach", Reach, view.buildReach, [&] { view.buildReach = !view.buildReach; });
		if (expanded[Reach])
			number(player, "Local reach", view.localReach, LocalViewSettings::minReach, LocalViewSettings::maxReach,
			       [&] { view.buildReach = true; });
	}
	if (features.nbt)
		mod(player, "Nbt", Nbt, tools.nbt.inspectMob, [&] { tools.nbt.inspectMob = !tools.nbt.inspectMob; }, false);
	if (features.giveBlockItem)
		mod(player, "NbtReadFix", NbtReadFix, tools.nbt.fullItemRead, [&] { tools.nbt.fullItemRead = !tools.nbt.fullItemRead; }, false);
	auto& playerTools = tools.playerTools;
	constexpr int playerStart = ModuleCount + moveCount;
	constexpr int combatStart = playerStart + playerModuleCount;
	constexpr int miscStart = combatStart + combatCount;
	for (unsigned i = 0; i < playerModuleCount; ++i) {
		const auto id = static_cast<PlayerModule>(i);
		if (!(features.player & playerBit(id))) continue;
		const int index = playerStart + i;
		const bool hasSettings = id == PlayerModule::ChestAura || id == PlayerModule::AntiBot ||
		                         id == PlayerModule::InventoryCleaner || id == PlayerModule::FastEat || id == PlayerModule::StackableItem ||
		                         id == PlayerModule::ChestStealer;
		mod(player, playerEntries[i].name, index, playerTools[id], [&playerTools, id] { playerTools[id] = !playerTools[id]; }, hasSettings);
		if (!expanded[index]) continue;
		switch (id) {
		case PlayerModule::ChestAura: number(player, "Range", playerTools.chestRange, 1, 10); break;
		case PlayerModule::AntiBot:
			toggle(player, "Players only", playerTools.playersOnly);
			toggle(player, "Require name", playerTools.requireName);
			break;
		case PlayerModule::InventoryCleaner:
			toggle(player, "Keep tools", playerTools.keepTools);
			toggle(player, "Keep armor", playerTools.keepArmor);
			toggle(player, "Keep food", playerTools.keepFood);
			toggle(player, "Keep blocks", playerTools.keepBlocks);
			toggle(player, "Keep other", playerTools.keepOther);
			toggle(player, "AutoSort", playerTools.autoSort);
			break;
		case PlayerModule::FastEat: number(player, "Eating ticks", playerTools.eatTicks, 5, 20); break;
		case PlayerModule::StackableItem: number(player, "Merge limit", playerTools.stackLimit, 1, 64); break;
		case PlayerModule::ChestStealer:
			number(player, "Close Delay", playerTools.lootCloseDelay, 0, 20);
			toggle(player, "Useful stacks only", playerTools.lootUsefulOnly);
			break;
		default: break;
		}
	}
	auto& misc = settings[3];
	if (features.timeScale) {
		mod(misc, "Timer", Timer, view.timeScale, [&] { view.timeScale = !view.timeScale; });
		if (expanded[Timer])
			number(misc, "Ticks per second", view.ticksPerSecond, LocalViewSettings::minTickRate, LocalViewSettings::maxTickRate);
	}
	auto& extrasMisc = tools.misc;
	for (unsigned i = 0; i < miscCount; ++i) {
		const auto id = static_cast<MiscModule>(i);
		if (!(features.misc & miscBit(id))) continue;
		const int index = miscStart + i;
		const bool hasSettings = id == MiscModule::Fucker || id == MiscModule::Spammer || id == MiscModule::Derp ||
		                         id == MiscModule::Teleport || id == MiscModule::VanillaPlus;
		mod(misc, miscEntries[i].name, index, extrasMisc[id], [&extrasMisc, id] { extrasMisc[id] = !extrasMisc[id]; }, hasSettings);
		if (!expanded[index]) continue;
		switch (id) {
		case MiscModule::Fucker:
			number(misc, "Range", extrasMisc.autoBreakRange, 1, 10);
			toggle(misc, "Beds", extrasMisc.beds);
			toggle(misc, "Eggs", extrasMisc.eggs);
			toggle(misc, "Cakes", extrasMisc.cakes);
			toggle(misc, "Chests", extrasMisc.chests);
			toggle(misc, "Barrels", extrasMisc.barrels);
			break;
		case MiscModule::Spammer:
			edit(misc, "Text", extrasMisc.chatText);
			number(misc, "Delay (s)", extrasMisc.repeatDelay, 1, 10);
			break;
		case MiscModule::Derp: toggle(misc, "Random", extrasMisc.randomRoll); break;
		case MiscModule::VanillaPlus: toggle(misc, "Fast Item Lerp", extrasMisc.fastItemLerp); break;
		case MiscModule::Teleport: toggle(misc, "Only Hand", extrasMisc.onlyHand); break;
		default: break;
		}
	}
	auto& combat = settings[combatCategory];
	auto& fight = tools.combat;
	for (unsigned i = 0; i < combatCount; ++i) {
		const auto id = static_cast<CombatModule>(i);
		if (!(features.combat & combatBit(id))) continue;
		const int index = combatStart + i;
		mod(combat, combatEntries[i].name, index, fight[id], [&fight, id] { fight[id] = !fight[id]; }, id != CombatModule::Criticals);
		if (!expanded[index]) continue;
		switch (id) {
		case CombatModule::AutoClicker:
			toggle(combat, "Right click", fight.rightClick);
			toggle(combat, "Only weapons", fight.weapons);
			toggle(combat, "Hold", fight.hold);
			number(combat, "Delay", fight.autoDelay, 0, 20);
			break;
		case CombatModule::BowAimbot:
			toggle(combat, "Predict", fight.predict);
			toggle(combat, "Visualize", fight.visualize);
			break;
		case CombatModule::TriggerBot: number(combat, "Delay", fight.clickDelay, 0, 20); break;
		case CombatModule::CrystalAura:
			number(combat, "Range", fight.crystalRange, 1, 10);
			toggle(combat, "Autoplace", fight.autoPlaceCrystal);
			break;
		case CombatModule::Hitbox:
			number(combat, "Height", fight.boxHeight, 1.8f, 10.f);
			number(combat, "Width", fight.boxWidth, .6f, 10.f);
			break;
		case CombatModule::Killaura:
			number(combat, "Range", fight.meleeRange, 2.f, 7.f);
			number(combat, "Delay", fight.meleeDelay, 0, 20);
			toggle(combat, "MultiAura", fight.multiTarget);
			toggle(combat, "AutoWeapon", fight.autoWeapon);
			toggle(combat, "Hurt time", fight.hurtTime);
			break;
		case CombatModule::Reach: number(combat, "Reach Value", fight.reach, 3.f, 7.f); break;
		case CombatModule::Aimbot:
			number(combat, "Range", fight.aimRange, 3.f, 8.f);
			toggle(combat, "Require click", fight.requireClick);
			toggle(combat, "Only swords/axes", fight.requireWeapon);
			toggle(combat, "Vertical", fight.aimVertical);
			number(combat, "Horizontal speed", fight.horizontalSpeed, 10.f, 90.f);
			number(combat, "Vertical speed", fight.verticalSpeed, 10.f, 90.f);
			number(combat, "Horizontal range", fight.horizontalCone, 20.f, 180.f);
			number(combat, "Vertical range", fight.verticalCone, 20.f, 180.f);
			toggle(combat, "Aimlock", fight.aimLock);
			break;
		case CombatModule::Teams:
			toggle(combat, "Same color", fight.sameColor);
			break;
		default: break;
		}
	}
	auto& world = settings[2];
	if (features.mods) {
		auto& manager = tools.modManager;
		mod(world, "ModManager", Mods, manager.enabled, [&manager] { manager.enabled = !manager.enabled; });
		if (expanded[Mods]) {
			const auto present = features.mods.available | features.mods.external;
			const auto group = [&](std::string_view label, unsigned first, unsigned last) {
				if (!(present & ((1u << last) - (1u << first)))) return;
				divider(world, label);
				for (unsigned i = first; i < last; ++i) {
					if (features.mods.available & (1u << i)) toggle(world, gameModNames[i], manager.options[i]);
					else if (features.mods.external & (1u << i)) flag(world, gameModNames[i], true, [] {});
				}
			};
			group("Blocks and dimensions", 0, 4);
			group("Local command limits", 4, 7);
			group("World behavior", 7, gameModCount);
			if (features.mods.external) divider(world, "Patched EXE options stay on");
		}
	}
	if (features.worldTools && features.autoBuilder) {
		auto& b = tools.builder;
		mod(world, "AutoBuilder", Builder, b.enabled, [&] { tools.setBuilderEnabled(!b.enabled); });
		if (expanded[Builder]) {
			if (features.schematics) {
				world.push_back({"Mode:", RowKind::Label});
				constexpr std::string_view labels[]{"Line", "Sticky", "Schematic", "Shapes"};
				for (unsigned i = 0; i < std::size(labels); ++i) {
					const auto mode = static_cast<BuilderMode>(i);
					world.push_back({labels[i], RowKind::Mode, b.mode == mode, [&tools, mode] { tools.setBuilderMode(mode); }});
				}
				world.push_back({{}, RowKind::Rule});
				toggle(world, "Chat messages", b.chatMessages);
				if (features.tickingAreas) {
					toggle(world, "Ticking area", b.tickingArea);
					toggle(world, "Probe far end", b.probeFarEnd);
				}
				world.push_back({{}, RowKind::Rule});
				number(world, "Commands/tick", b.commandsPerTick, 1, 100);
			}
			if (!features.schematics || b.mode == BuilderMode::Line) {
				edit(world, "Block length", b.blockLengthText);
				number(world, "Repeat", b.repeat, 1, 1000);
				edit(world, "Repeat text", b.repeatText);
				number(world, "Gap", b.gap, 0, 64);
				if (!features.schematics) flag(world, "Sticky mode", b.mode == BuilderMode::Sticky, [&] { tools.setStickyMode(b.mode != BuilderMode::Sticky); });
				flag(world, "Lock direction", b.lockDirection, [&] { tools.setDirectionLock(!b.lockDirection, aim.view); });
				toggle(world, "Vertical direction", b.verticalDirection);
			} else if (b.mode == BuilderMode::Sticky) {
				modes(world, "Sticky type", b.stickyType, {"Solid", "Hollow", "Frame"});
				toggle(world, "Corner on face side", b.stickyFaceOffset);
				toggle(world, "No block place", b.noBlockPlace);
			} else if (b.mode == BuilderMode::Schematic) {
				auto& s = b.schematic;
				button(world, "Import schematic", [&] { tools.schematicRequest = SchematicRequest{aim.hit, input.world, b.schematic}; });
				toggle(world, "Schematic optimize", s.optimize);
				toggle(world, "Paste air", s.includeAir);
				toggle(world, "Paste water", s.includeWater);
				toggle(world, "Dry waterlogged", s.dryWaterlogged);
				toggle(world, "Paste lava", s.includeLava);
				toggle(world, "Paste void", s.includeVoid);
				toggle(world, "Schematic at aim", s.atAim);
				edit(world, "X", s.x, true);
				edit(world, "Y", s.y, true);
				edit(world, "Z", s.z, true);
			} else {
				modes(world, "Shape", b.shape, {"Cube", "Sphere"});
				if (b.shape == BuilderShape::Cube) {
					modes(world, "Cube type", b.cubeType, {"Solid", "Hollow", "Frame"});
					edit(world, "Cube length", b.cubeLengthText);
					edit(world, "Cube width", b.cubeWidthText);
					edit(world, "Cube height", b.cubeHeightText);
				} else {
					modes(world, "Sphere type", b.sphereType, {"Solid", "Hollow"});
					edit(world, "Sphere radius", b.sphereRadiusText);
					number(world, "Sphere squash %", b.sphereSquash, 0, 100);
					modes(world, "Squash axis", b.sphereSquashAxis, {"X", "Y", "Z"});
					modes(world, "Squash axis 2", b.sphereSquashAxis2, {"None", "X", "Y", "Z"});
				}
			}
			if (b.mode != BuilderMode::Schematic) {
				edit(world, "Block", b.blockText);
				if (features.schematics) {
					edit(world, "Block data / direction", b.blockDataText);
					toggle(world, "Air when no block", b.airWhenNoBlock);
				}
				toggle(world, "Use block data", b.useBlockData);
				number(world, "Block data", b.blockData, 0, 255);
			}
			if (features.schematics) divider(world, "Build buffer");
			toggle(world, "Undo hotkeys", b.undoHotkeys);
			button(world, "Undo", [&] { tools.undo(); });
			button(world, "Redo", [&] { tools.redo(); });
			button(world, "Reset buffer", [&] { tools.resetBuffer(true); });
			if (!features.schematics) number(world, "Commands/tick", b.commandsPerTick, 1, 100);
			if (features.constructionSelection) {
				toggle(world, "Render selection", b.renderSelection);
				number(world, "Render alpha", b.renderAlpha, .05f, 1.f);
			}
		}
	}
	if (features.worldTools && features.autoCords) {
		auto& ac = tools.cords;
		mod(world, "AutoCords", Cords, ac.enabled, [&] { tools.setCordsEnabled(!ac.enabled); });
		if (expanded[Cords]) {
			const auto mode = [&](std::string_view name, CordsMode value) {
				flag(world, name, ac.mode == value, [&, value] { tools.setCordsMode(value); });
			};
			mode("SetBlock", CordsMode::SetBlock);
			mode("Fill", CordsMode::Fill);
			mode("Clone", CordsMode::Clone);
			if (ac.mode == CordsMode::Clone) {
				const auto mask = [&](std::string_view name, CloneMask value) {
					flag(world, name, ac.cloneMask == value, [&, value] { tools.setCloneMask(ac.cloneMask == value ? CloneMask::None : value); });
				};
				mask("~ filtered", CloneMask::Filtered);
				mask("~ masked", CloneMask::Masked);
				mask("~ replace", CloneMask::Replace);
				if (ac.cloneMask != CloneMask::None) {
					const auto move = [&](std::string_view name, CloneMove value) {
						flag(world, name, ac.cloneMove == value, [&, value] { tools.setCloneMove(ac.cloneMove == value ? CloneMove::None : value); });
					};
					move("  ~ force", CloneMove::Force);
					move("  ~ move", CloneMove::Move);
					move("  ~ normal", CloneMove::Normal);
				}
			}
			mode("TickingArea", CordsMode::TickingArea);
			mode("TestForBlocks", CordsMode::TestForBlocks);
			if (features.restorePose)
				toggle(world, "TP back", ac.teleportBackToOrigin);
			if (features.heldItem)
				toggle(world, "Axe tool mode", ac.axeToolMode);
			if (features.giveBlockItem)
				toggle(world, "Give block item", ac.giveBlockItem);
			if (features.constructionSelection) {
				toggle(world, "Render selection", ac.renderSelection);
				number(world, "Render alpha", ac.renderAlpha, .05f, 1.f);
			}
			flag(world, "Struct LOAD", ac.structure == StructureMode::Load, [&] {
				tools.setStructureMode(ac.structure == StructureMode::Load ? StructureMode::None : StructureMode::Load);
			});
			flag(world, "Struct SAVE", ac.structure == StructureMode::Save, [&] {
				tools.setStructureMode(ac.structure == StructureMode::Save ? StructureMode::None : StructureMode::Save);
			});
		}
	}
	auto& helpers = tools.worldTools;
	if (features.autoBridge) {
		mod(world, "Scaffold", Bridge, helpers.bridge, [&] { helpers.bridge = !helpers.bridge; }, features.bridgeSpoof);
		if (features.bridgeSpoof && expanded[Bridge])
			toggle(world, "Spoof", helpers.bridgeSpoof);
	}
	if (features.autoPillar) {
		mod(world, "Tower", Pillar, helpers.pillar, [&] { helpers.pillar = !helpers.pillar; });
		if (expanded[Pillar])
			number(world, "Motion", helpers.pillarMotion, .3f, 1.f);
	}
	if (features.areaBreak) {
		mod(world, "Nuker", Area, helpers.area, [&] { helpers.area = !helpers.area; });
		if (expanded[Area]) {
			number(world, "Radius", helpers.radius, 1, WorldToolSettings::maxRadius);
			toggle(world, "Auto destroy", helpers.autoDestroy);
			if (!helpers.autoDestroy)
				toggle(world, "Veinminer", helpers.veinMiner);
		}
	}
	if (features.fastBreak) {
		mod(world, "InstaBreak", Fast, helpers.fastBreak, [&] { helpers.fastBreak = !helpers.fastBreak; });
		if (expanded[Fast])
			number(world, "Mining speed (x)", helpers.breakSpeed, 2, WorldToolSettings::maxBreakSpeed);
	}
	auto& movement = settings[movementCategory];
	auto& motion = tools.movement;
	for (unsigned i = 0; i < moveCount; ++i) {
		const auto id = static_cast<MoveModule>(i);
		if (!(features.movement & moveBit(id))) continue;
		const int index = ModuleCount + static_cast<int>(i);
		const bool hasSettings = id == MoveModule::AutoSprint || id == MoveModule::CubeGlide || id == MoveModule::Bhop ||
		                         id == MoveModule::AirJump || id == MoveModule::HighJump || id == MoveModule::Glide ||
		                         id == MoveModule::Speed || id == MoveModule::Step || id == MoveModule::Jetpack ||
		                         id == MoveModule::Velocity || id == MoveModule::AntiVoid || id == MoveModule::Spider;
		mod(movement, moveEntries[i].name, index, motion[id], [&motion, id] { motion[id] = !motion[id]; }, hasSettings);
		if (!expanded[index]) continue;
		switch (id) {
		case MoveModule::AutoSprint: toggle(movement, "All directions", motion.sprintAllDirections); break;
		case MoveModule::CubeGlide: number(movement, "Slide speed (x)", motion.slideSpeed, 1.f, 3.f); break;
		case MoveModule::Bhop: number(movement, "Hop speed", motion.hopSpeed, .1f, .8f); break;
		case MoveModule::AirJump: toggle(movement, "Hold to repeat", motion.legacyJump); break;
		case MoveModule::HighJump: number(movement, "Jump power", motion.jumpHeight, .5f, 5.f); break;
		case MoveModule::Glide: number(movement, "Descent speed", motion.fallSpeed, -2.f, 1.f); break;
		case MoveModule::Speed: number(movement, "Ground speed (x)", motion.sprintSpeed, .1f, 3.f); break;
		case MoveModule::Step: number(movement, "Step height", motion.stepHeight, 1.f, 10.f); break;
		case MoveModule::Jetpack: number(movement, "Jetpack speed", motion.thrustSpeed, .2f, 3.f); break;
		case MoveModule::Velocity:
			number(movement, "Linear Modifier", motion.knockbackLinear, 0.f, 1.f);
			number(movement, "Height Modifier", motion.knockbackHeight, 0.f, 1.f);
			break;
		case MoveModule::AntiVoid: number(movement, "Fall distance", motion.voidDistance, 1, 20); break;
		case MoveModule::Spider:
			number(movement, "Climb speed", motion.climbSpeed, .1f, 1.f);
			toggle(movement, "Avoid Overshooting", motion.avoidOvershooting);
			break;
		default: break;
		}
	}

	if (features.keybinds) {
		for (auto& rows : settings) {
			std::vector<Row> withBinds;
			std::string_view expandedModule;
			for (auto& row : rows) {
				if (row.kind == RowKind::Module) {
					if (!expandedModule.empty()) withBinds.push_back({expandedModule, RowKind::Keybind});
					row.expandable = true;
					expandedModule = expanded[row.moduleIndex] ? row.name : std::string_view{};
				}
				withBinds.push_back(std::move(row));
			}
			if (!expandedModule.empty()) withBinds.push_back({expandedModule, RowKind::Keybind});
			rows = std::move(withBinds);
		}
	}

	constexpr std::string_view tooltips[ModuleCount] = {"", "Builds lines and cuboids with /fill and /setblock",
	    "Auto coordinates helper for command blocks", "Extends block reach in a locally hosted world", "Adjusts world brightness",
	    "Shows the direction you face at the top of the screen", "Darkens the local environment", "Cycles the local sky and fog color",
	    "Narrows the camera view; hold C while playing to zoom temporarily", "Changes the tick rate of the locally hosted world",
	    "Right-click a mob to copy its SNBT in a local world", "Export a complete stack with .nbt read instead of just its tag",
	    "Place the held block at an edge while moving", "Hold Jump with a block in hand to build a pillar",
	    "Break nearby blocks after mining one in local Creative", "Accelerate native mining progress in the local world",
	    "Close ClickGUI or change its tooltips", "Outline nearby entities", "Outline nearby containers", "Draw lines toward nearby entities",
	    "Highlight ore in loaded terrain", "Show nearby name plates", "Show nearby entities and chunk boundaries",
	    "Show markers created with .wp add", "Change the local renderer's time of day", "Look around without changing the player's heading",
	    "Reduce camera shake", "Verified local world limits and patches"};
	constexpr std::array<float, toolCategories.size()> categoryColumns{1.f, 3.f, 4.f, 5.5f, 0.f, 2.f};
	struct WindowLayout {
		float contentHeight = 0.f, width = 0.f;
		MenuRect header{};
	};
	std::array<WindowLayout, toolCategories.size()> layouts{};
	const float bottom = input.height - 5.f;
	int hoveredWindow = -1;
	for (std::size_t index = 0; index < settings.size(); ++index) {
		const auto& rows = settings[index];
		if (rows.empty())
			continue;
		auto& window = windows[index];
		if (window.x < 0.f)
			window.x = features.movement ? 4.f + std::max(0.f, input.width - 8.f) * index / (features.combat ? settings.size() : combatCategory) :
			           input.width / 7.f * categoryColumns[index];
		auto& layout = layouts[index];
		for (const auto& row : rows) {
			const bool hasSquare = row.kind == RowKind::Boolean || row.kind == RowKind::Mode;
			window.width = std::max(window.width, canvas.textWidth(row.name, textSize) + (hasSquare ? 10.f : 0.f));
			if (row.kind == RowKind::Keybind) {
				const auto binding = tools.keybinds.find(row.name);
					const auto label = binding == tools.keybinds.end() ? std::string("Keybind: None") : "Keybind: " + keybindLabel(binding->second);
				window.width = std::max(window.width, canvas.textWidth(label, textSize));
			}
			if (row.kind == RowKind::Choice) {
				float longest = 0.f;
				for (int i = 0; i < row.choices; ++i) longest = std::max(longest, canvas.textWidth(row.labels[i], textSize));
				window.width = std::max(window.width, (longest + 4.f) * row.choices);
			}
			layout.contentHeight += row.height();
		}
		layout.width = window.width + paddingRight;
		if (draggedWindow == static_cast<int>(index)) {
			window.x = input.mouseX - dragX;
			window.y = input.mouseY - dragY;
		}
		window.x = std::clamp(window.x, 0.f, std::max(0.f, input.width - layout.width));
		window.y = std::clamp(window.y, 0.f, std::max(0.f, input.height - rowHeight));
		layout.header = {window.x - categoryMargin, window.y - categoryMargin, layout.width + 2 * categoryMargin, rowHeight + categoryMargin};
		const float top = window.y + rowHeight;
		const MenuRect body{window.x, top, layout.width, std::min(layout.contentHeight, std::max(0.f, bottom - top))};
		// Later windows are drawn above the earlier ones when a small viewport makes them overlap.
		if (contains(layout.header, input.mouseX, input.mouseY) || (window.extended && contains(body, input.mouseX, input.mouseY)))
			hoveredWindow = static_cast<int>(index);
	}

	std::string_view tooltip;
	for (std::size_t index = 0; index < settings.size(); ++index) {
		const auto& rows = settings[index];
		if (rows.empty()) continue;
		auto& window = windows[index];
		const auto& [contentHeight, width, header] = layouts[index];
		const auto x = window.x;
		const auto y = window.y;
		const bool hovered = hoveredWindow == static_cast<int>(index) && draggedWindow < 0;
		if (hovered && contains(header, input.mouseX, input.mouseY)) {
			if (right) {
				window.extended = !window.extended;
				window.scrollY = 0.f;
				right = false;
				for (const Row& row : rows)
					if (row.moduleIndex >= 0)
						expanded[row.moduleIndex] = false;
				commitText();
			} else if (left) {
				draggedWindow = static_cast<int>(index);
				dragX = input.mouseX - x;
				dragY = input.mouseY - y;
				left = false;
			}
		}
		window.animation = window.extended ? window.animation * .85f : 1.f - (1.f - window.animation) * .85f;
		const float top = y + rowHeight;
		const float viewHeight = std::max(0.f, bottom - top);
		const float maxScroll = std::max(0.f, contentHeight - viewHeight);
		if (hovered && window.extended && wheel) {
			window.scrollY += wheel * scrollStep;
			wheel = 0;
		}
		window.scrollY = std::clamp(window.scrollY, 0.f, maxScroll);
		float cy = top - window.scrollY - window.animation * contentHeight;
		if (window.extended || window.animation < .999f) {
			for (const auto& row : rows) {
				const float rowY = cy;
				cy += row.height();
				if (rowY < top - .01f || cy > bottom + .01f)
					continue;
				const MenuRect r{x, rowY, width, row.height()};
				if (row.kind == RowKind::Rule) {
					canvas.rectangle({x, rowY, width, 1.f}, selectedModuleColor);
					continue;
				}
				const bool over = hovered && window.extended && draggedWindow < 0 && contains(r, input.mouseX, input.mouseY);
				canvas.rectangle(r, row.kind == RowKind::Module && over ? selectedModuleColor : moduleColor);
				if (row.kind == RowKind::Module) {
					if (over && row.moduleIndex > 0) {
						const auto index = static_cast<unsigned>(row.moduleIndex);
						if (index < ModuleCount) tooltip = tooltips[index];
						else if (index < playerStart) tooltip = moveEntries[index - ModuleCount].help;
						else if (index < combatStart) tooltip = playerEntries[index - playerStart].help;
						else if (index < miscStart) tooltip = combatEntries[index - combatStart].help;
						else tooltip = miscEntries[index - miscStart].help;
					}
					canvas.text(x + textPadding, rowY + textPadding, textSize, row.on ? white : muted, row.name);
					if (row.expandable)
						cross(canvas, x + width - textHeight / 4.f - 1.f, rowY + rowHeight / 2.f, !expanded[row.moduleIndex]);
					if (over && left) {
						row.activate();
						left = false;
					} else if (over && right && row.expandable) {
						expanded[row.moduleIndex] = !expanded[row.moduleIndex];
						right = false;
						commitText();
					}
				} else if (row.kind == RowKind::Boolean || row.kind == RowKind::Mode) {
					const MenuRect check{x + 7.f, rowY + 2.f, textHeight - 2.f, textHeight - 2.f};
					if (row.on && row.kind == RowKind::Mode) canvas.rectangle(check, selectedModuleColor);
					border(canvas, check, over ? white : MenuColor{1.f, 1.f, 1.f, .8f});
					if (row.on && row.kind == RowKind::Boolean)
						for (int p = 1; p < static_cast<int>(check.w); ++p) {
							canvas.rectangle({check.x + p, check.y + p, .65f, .65f}, selectedModuleColor);
							canvas.rectangle({check.x + check.w - p, check.y + p, .65f, .65f}, selectedModuleColor);
						}
					canvas.text(x + 6.f + rowHeight, rowY + textPadding, textSize, over || (row.kind == RowKind::Mode && row.on) ? white : muted, row.name);
					if (over && left && (row.kind == RowKind::Mode || input.mouseX >= check.x)) {
						row.activate();
						left = false;
					}
				} else if (row.kind == RowKind::Keybind) {
					const auto binding = tools.keybinds.find(row.name);
					const auto key = binding == tools.keybinds.end() ? (row.name == "ClickGUI" ? "Insert" : std::string{}) : keybindLabel(binding->second);
					const auto label = bindingModule == row.name ? "Press key..." : "Keybind: " + (key.empty() ? "None" : key);
					canvas.text(x + 5.f, rowY + 1.f, textSize, over ? white : muted, label);
					if (over && left) {
						commitText();
						if (bindingModule == row.name) { tools.keybinds[std::string(row.name)] = 0; bindingModule = {}; }
						else bindingModule = row.name;
						left = false;
					}
				} else if (row.kind == RowKind::Label) {
					canvas.text(x + 6.f, rowY + textPadding, textSize, white, row.name);
				} else if (row.kind == RowKind::Separator) {
					canvas.rectangle({x + 1, rowY + 1, width - 2, rowHeight - 2}, selectedModuleColor);
					canvas.text(x + 4, rowY + 1, textSize, white, row.name);
				} else if (row.kind == RowKind::Button) {
					if (over && left) {
						row.activate();
						pressedButton = row.name;
						buttonFade = 1.f;
						left = false;
					}
					const MenuColor color{.12f, .26f, .40f};
					canvas.rectangle({x + 3, rowY + 2, width - 6, r.h - 4}, pressedButton == row.name && buttonFade > .15f ? selectedModuleColor : color);
					canvas.text(x + 6, rowY + 3, textSize, white, row.name);
				} else if (row.kind == RowKind::Choice) {
					canvas.text(x + 4, rowY + 1, textSize, white, row.name);
					const float segmentWidth = (width - 6.f) / row.choices;
					for (int i = 0; i < row.choices; ++i) {
						const MenuRect segment{x + 3.f + i * segmentWidth, rowY + rowHeight, segmentWidth - 1.f, r.h - rowHeight - 1.f};
						border(canvas, segment, muted);
						if (row.choice == i) canvas.rectangle(segment, selectedModuleColor);
						canvas.text(segment.x + 2, segment.y - .2f, textSize, white, row.labels[i]);
						if (over && left && contains(segment, input.mouseX, input.mouseY)) { row.choose(i); left = false; }
					}
				} else {
					canvas.text(x + 6.f, rowY + textPadding, textSize, white, std::string(row.name) + ':');
					const float inset = row.inlineLabel ? 9.f + canvas.textWidth(row.name, textSize) : 6.f;
					const MenuRect field{x + inset, rowY + (row.inlineLabel ? 1.f : rowHeight), width - inset - 1.f, textHeight - 2.f};
					border(canvas, field, white);
					const bool focused = over && contains(field, input.mouseX, input.mouseY);
					if (row.text) {
						if (focused && left) {
							if (activeText != row.text) {
								commitText();
								activeText = row.text;
								++editSession;
								editBuffer = *activeText;
								caret = selectionAnchor = editBuffer.size();
							}
							left = false;
						}
						if (activeText == row.text)
							activeRect = field;
						auto value = std::string_view(activeText == row.text ? editBuffer : *row.text);
						std::size_t leftEdge = 0;
						const auto cursor = activeText == row.text ? caret : value.size();
						while (leftEdge < cursor && canvas.textWidth(value.substr(leftEdge, cursor - leftEdge), textSize) > field.w - 4.f)
							leftEdge = nextChar(value, leftEdge);
						value.remove_prefix(leftEdge);
						while (value.size() > 1 && canvas.textWidth(value, textSize) > field.w - 4.f)
							value = value.substr(0, previousChar(value, value.size()));
						if (activeText == row.text) {
							if (focused && input.leftPressed) {
								std::size_t offset = 0;
								while (offset < value.size()) {
									const auto end = nextChar(value, offset);
									const float midpoint = (canvas.textWidth(value.substr(0, offset), textSize) +
									                        canvas.textWidth(value.substr(0, end), textSize)) * .5f;
									if (input.mouseX < field.x + 2.f + midpoint) break;
									offset = end;
								}
								caret = selectionAnchor = leftEdge + offset;
							}
							const auto widthAt = [&](std::size_t i) { return canvas.textWidth(value.substr(0, i > leftEdge ? i - leftEdge : 0), textSize); };
							const auto caretX = widthAt(caret), selectionX = widthAt(selectionAnchor);
							canvas.rectangle({field.x + 2.f + std::min(caretX, selectionX), field.y + 1.f,
							                  std::abs(caretX - selectionX), field.h - 2.f}, selectedModuleColor);
							canvas.rectangle({field.x + 2.f + caretX, field.y + 1.f, .5f, field.h - 2.f}, white);
						}
						canvas.text(field.x + 2.f, field.y - .2f, textSize, activeText == row.text ? white : muted, value);
					} else {
						const void* id = row.integer ? static_cast<void*>(row.integer) : static_cast<void*>(row.real);
						const bool picked = over && left;
						if (picked) {
							slider = input.leftDown ? id : nullptr;
							left = false;
						}
						// The native feed can deliver both edges before the next frame.
						// Apply the click once even when the button is already up.
						if ((picked || (slider == id && input.leftDown)) && field.w > 0.f) {
							const float p = std::clamp((input.mouseX - field.x) / field.w, 0.f, 1.f);
							const float v = row.min + p * (row.max - row.min);
							if (row.integer) *row.integer = static_cast<int>(std::round(v));
							else *row.real = v;
							if (row.activate)
								row.activate();
						}
						const float value = row.integer ? static_cast<float>(*row.integer) : *row.real;
						const float progress = std::clamp((value - row.min) / (row.max - row.min), 0.f, 1.f);
						if (progress > 0.f)
							canvas.rectangle({field.x, field.y, field.w * progress, field.h}, selectedModuleColor);
						char printed[24]{};
						if (row.integer) std::snprintf(printed, sizeof(printed), "%d", *row.integer);
						else std::snprintf(printed, sizeof(printed), "%.2f", value);
						canvas.text(field.x + (field.w - canvas.textWidth(printed, textSize)) / 2.f, field.y - .2f, textSize, white, printed);
					}
				}
			}
		}
		if (window.extended && maxScroll > 0.f && viewHeight > 10.f) {
			const float thumb = std::max(6.f, viewHeight * viewHeight / contentHeight);
			canvas.rectangle({x + width - 1.f, top, .5f, viewHeight}, {1.f, 1.f, 1.f, .25f});
			canvas.rectangle({x + width - 1.f, top + (viewHeight - thumb) * window.scrollY / maxScroll, 1.f, thumb}, {1.f, 1.f, 1.f, .7f});
		}
		canvas.rectangle(header, moduleColor);
		canvas.rectangle({header.x, header.y + header.h - 1.f, header.w, 1.f},
		                 {selectedModuleColor.r, selectedModuleColor.g, selectedModuleColor.b, 1.f - window.animation});
		canvas.text(x + textPadding, y + textPadding, textSize, white, toolCategories[index]);
		cross(canvas, x + width - textHeight / 4.f - 1.f, y + rowHeight / 2.f, !window.extended);
	}
	if (tools.visual.showTooltips && !tooltip.empty()) {
		const MenuRect r{3.f, input.height - 17.f, canvas.textWidth(tooltip, textSize) + 6.f, textHeight + 4.f};
		canvas.rectangle(r, moduleColor);
		border(canvas, r, white);
		canvas.text(6.f, input.height - 15.f, textSize, white, tooltip);
	}
}

void drawCoordinates(MenuCanvas& canvas, const HudSettings& hud, Position position) {
	if (!hud.enabled || !hud.coordinates || !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
		return;
	const float scale = hud.scale;
	const float width = canvas.textWidth("Movement", scale) + 7.f;
	canvas.rectangle({2.5f, 5.f * scale, width - 2.5f, 30.f * scale}, moduleColor);
	const float axes[] = {position.x, position.y, position.z};
	for (int i = 0; i < 3; ++i) {
		char label[40]{};
		std::snprintf(label, sizeof(label), "%c: %.0f", "XYZ"[i], std::floor(axes[i]));
		canvas.text(4.f, (5.f + 10.f * i) * scale + 1.f, scale, muted, label);
	}
}

}  // namespace Horion::Win32
