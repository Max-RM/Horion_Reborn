#include "ClickGui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <type_traits>
#include <utility>

namespace BuildHelper::Win32 {
namespace {

// Layout and input follow Source/Menu/ClickGui.cpp, restricted to the x86 modules.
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

enum class RowKind { Module, Boolean, Text, Slider };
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
	float height() const { return kind == RowKind::Text || kind == RowKind::Slider ? textHeight + textPadding + rowHeight : rowHeight; }
};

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
}

bool ClickGui::takeCloseRequest() { return std::exchange(closeRequested, false); }

void ClickGui::applyKeys(std::string_view text) {
	for (const char c : text) {
		if (!activeText)
			break;
		if (c == '\r')
			commitText();
		else if (c == '\b') {
			if (!editBuffer.empty())
				editBuffer.pop_back();
		} else if (c >= ' ' && c < '\x7F' && editBuffer.size() < 256) {
			editBuffer.push_back(c);
		}
	}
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
	applyKeys(input.text);
	canvas.rectangle({0, 0, input.width, input.height}, background);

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
	const auto edit = [](std::vector<Row>& rows, std::string_view name, std::string& value) {
		Row row{name, RowKind::Text};
		row.text = &value;
		rows.push_back(row);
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
	auto& compass = tools.compass;
	mod(visual, "Compass", Compass, compass.enabled, [&compass] { compass.enabled = !compass.enabled; });
	if (expanded[Compass]) {
		number(visual, "Opacity", compass.opacity, CompassSettings::minOpacity, CompassSettings::maxOpacity);
		number(visual, "Range", compass.range, CompassSettings::minRange, CompassSettings::maxRange);
		toggle(visual, "Use X/Z labels", compass.useXZ);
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
		visualToggle("EntityOutline", Entities, extras.entityOutline, true);
		if (expanded[Entities]) {
			toggle(visual, "rainbow", extras.outlineRainbow);
			toggle(visual, "MobOutline", extras.mobOutline);
			toggle(visual, "2d", extras.outline2d);
		}
		visualToggle("PathLine", Lines, extras.pathLine);
		visualToggle("NamePlates", Names, extras.namePlates, features.armor);
		if (expanded[Names] && features.armor)
			toggle(visual, "Display Armor", extras.displayArmor);
	}
	if (features.projection && features.terrainVisuals) {
		visualToggle("ChestOutline", Chests, extras.chestOutline);
		visualToggle("OreHighlight", Ores, extras.oreHighlight);
	}
	if (features.actors) {
		visualToggle("Minimap", Map, extras.minimap, true);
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
		visualToggle("ShakeControl", Shake, extras.shakeControl);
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
	for (unsigned i = 0; i < playerModuleCount; ++i) {
		const auto id = static_cast<PlayerModule>(i);
		if (!(features.player & playerBit(id))) continue;
		const int index = ModuleCount + moveCount + i;
		const bool hasSettings = id == PlayerModule::ChestAssist || id == PlayerModule::EntityFilter ||
		                         id == PlayerModule::InventoryCleaner || id == PlayerModule::QuickEat || id == PlayerModule::StackLimit;
		mod(player, playerEntries[i].name, index, playerTools[id], [&playerTools, id] { playerTools[id] = !playerTools[id]; }, hasSettings);
		if (!expanded[index]) continue;
		switch (id) {
		case PlayerModule::ChestAssist: number(player, "Range", playerTools.chestRange, 1, 10); break;
		case PlayerModule::EntityFilter:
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
		case PlayerModule::QuickEat: number(player, "Eating ticks", playerTools.eatTicks, 5, 20); break;
		case PlayerModule::StackLimit: number(player, "Merge limit", playerTools.stackLimit, 1, 64); break;
		default: break;
		}
	}
	if (features.timeScale) {
		auto& misc = settings[3];
		mod(misc, "TimeScale", TimeScale, view.timeScale, [&] { view.timeScale = !view.timeScale; });
		if (expanded[TimeScale])
			number(misc, "Ticks per second", view.ticksPerSecond, LocalViewSettings::minTickRate, LocalViewSettings::maxTickRate);
	}
	auto& world = settings[2];
	if (features.worldTools) {
		auto& b = tools.builder;
		mod(world, "AutoBuilder", Builder, b.enabled, [&] { tools.setBuilderEnabled(!b.enabled); });
		if (expanded[Builder]) {
			edit(world, "Block length", b.blockLengthText);
			number(world, "Repeat", b.repeat, 1, 1000);
			edit(world, "Repeat text", b.repeatText);
			number(world, "Gap", b.gap, 0, 64);
			flag(world, "Sticky mode", b.stickyMode, [&] { tools.setStickyMode(!b.stickyMode); });
			flag(world, "Lock direction", b.lockDirection, [&] { tools.setDirectionLock(!b.lockDirection, aim.view); });
			toggle(world, "Vertical direction", b.verticalDirection);
			edit(world, "Block", b.blockText);
			toggle(world, "Use block data", b.useBlockData);
			number(world, "Block data", b.blockData, 0, 255);
			toggle(world, "Undo hotkeys", b.undoHotkeys);
			flag(world, "Undo", false, [&] { tools.undo(); });
			flag(world, "Redo", false, [&] { tools.redo(); });
			flag(world, "Reset buffer", false, [&] { tools.resetBuffer(true); });
			number(world, "Commands/tick", b.commandsPerTick, 1, 20);
			toggle(world, "Render selection", b.renderSelection);
			number(world, "Render alpha", b.renderAlpha, .05f, 1.f);
		}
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
			toggle(world, "Render selection", ac.renderSelection);
			number(world, "Render alpha", ac.renderAlpha, .05f, 1.f);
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
		mod(world, "AutoBridge", Bridge, helpers.bridge, [&] { helpers.bridge = !helpers.bridge; }, features.bridgeSpoof);
		if (features.bridgeSpoof && expanded[Bridge])
			toggle(world, "Spoof", helpers.bridgeSpoof);
	}
	if (features.autoPillar) {
		mod(world, "AutoPillar", Pillar, helpers.pillar, [&] { helpers.pillar = !helpers.pillar; });
		if (expanded[Pillar])
			number(world, "Motion", helpers.pillarMotion, .3f, 1.f);
	}
	if (features.areaBreak) {
		mod(world, "AreaBreak", Area, helpers.area, [&] { helpers.area = !helpers.area; });
		if (expanded[Area]) {
			number(world, "Radius", helpers.radius, 1, WorldToolSettings::maxRadius);
			toggle(world, "Auto destroy", helpers.autoDestroy);
			if (!helpers.autoDestroy)
				toggle(world, "Veinminer", helpers.veinMiner);
		}
	}
	if (features.fastBreak) {
		mod(world, "FastBreak", Fast, helpers.fastBreak, [&] { helpers.fastBreak = !helpers.fastBreak; });
		if (expanded[Fast])
			number(world, "Mining speed (x)", helpers.breakSpeed, 2, WorldToolSettings::maxBreakSpeed);
	}
	auto& movement = settings[movementCategory];
	auto& motion = tools.movement;
	for (unsigned i = 0; i < moveCount; ++i) {
		const auto id = static_cast<MoveModule>(i);
		if (!(features.movement & moveBit(id))) continue;
		const int index = ModuleCount + static_cast<int>(i);
		const bool hasSettings = id == MoveModule::AutoSprint || id == MoveModule::CubeSlide || id == MoveModule::HopAssist ||
		                         id == MoveModule::JumpBoost || id == MoveModule::JumpHeight || id == MoveModule::SlowFall ||
		                         id == MoveModule::SprintPlus || id == MoveModule::Step || id == MoveModule::Thrust ||
		                         id == MoveModule::VelocityTune || id == MoveModule::VoidGuard || id == MoveModule::WallClimb;
		mod(movement, moveEntries[i].name, index, motion[id], [&motion, id] { motion[id] = !motion[id]; }, hasSettings);
		if (!expanded[index]) continue;
		switch (id) {
		case MoveModule::AutoSprint: toggle(movement, "All directions", motion.sprintAllDirections); break;
		case MoveModule::CubeSlide: number(movement, "Slide speed (x)", motion.slideSpeed, 1.f, 3.f); break;
		case MoveModule::HopAssist: number(movement, "Hop speed", motion.hopSpeed, .1f, .8f); break;
		case MoveModule::JumpBoost: toggle(movement, "Hold to repeat", motion.legacyJump); break;
		case MoveModule::JumpHeight: number(movement, "Jump power", motion.jumpHeight, .5f, 5.f); break;
		case MoveModule::SlowFall: number(movement, "Descent speed", motion.fallSpeed, -2.f, 1.f); break;
		case MoveModule::SprintPlus: number(movement, "Ground speed (x)", motion.sprintSpeed, .1f, 3.f); break;
		case MoveModule::Step: number(movement, "Step height", motion.stepHeight, 1.f, 10.f); break;
		case MoveModule::Thrust: number(movement, "Thrust speed", motion.thrustSpeed, .2f, 3.f); break;
		case MoveModule::VelocityTune:
			number(movement, "Linear Modifier", motion.knockbackLinear, 0.f, 1.f);
			number(movement, "Height Modifier", motion.knockbackHeight, 0.f, 1.f);
			break;
		case MoveModule::VoidGuard: number(movement, "Fall distance", motion.voidDistance, 1, 20); break;
		case MoveModule::WallClimb:
			number(movement, "Climb speed", motion.climbSpeed, .1f, 1.f);
			toggle(movement, "Avoid Overshooting", motion.avoidOvershooting);
			break;
		default: break;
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
	    "Reduce camera shake"};
	constexpr std::array<float, toolCategories.size()> categoryColumns{1.f, 3.f, 4.f, 5.5f, 0.f};
	std::string_view tooltip;
	for (std::size_t index = 0; index < settings.size(); ++index) {
		const auto& rows = settings[index];
		if (rows.empty())
			continue;
		auto& window = windows[index];
		if (window.x < 0.f)
			window.x = features.movement ? 4.f + std::max(0.f, input.width - 8.f) * index / settings.size() :
			           input.width / 7.f * categoryColumns[index];
		float contentHeight = 0.f;
		for (const auto& row : rows) {
			window.width = std::max(window.width, canvas.textWidth(row.name, textSize) + (row.kind == RowKind::Boolean ? 10.f : 0.f));
			contentHeight += row.height();
		}
		const float width = window.width + paddingRight;
		if (draggedWindow == static_cast<int>(index)) {
			window.x = input.mouseX - dragX;
			window.y = input.mouseY - dragY;
		}
		window.x = std::clamp(window.x, 0.f, std::max(0.f, input.width - width));
		window.y = std::clamp(window.y, 0.f, std::max(0.f, input.height - rowHeight));
		const auto x = window.x;
		const auto y = window.y;
		const MenuRect header{x - categoryMargin, y - categoryMargin, width + 2 * categoryMargin, rowHeight + categoryMargin};
		if (contains(header, input.mouseX, input.mouseY) && draggedWindow < 0) {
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
		const float bottom = input.height - 5.f;
		const float viewHeight = std::max(0.f, bottom - top);
		const float maxScroll = std::max(0.f, contentHeight - viewHeight);
		if (window.extended && wheel && contains({x, y, width, rowHeight + std::min(contentHeight, viewHeight)}, input.mouseX, input.mouseY)) {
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
				const bool over = window.extended && draggedWindow < 0 && contains(r, input.mouseX, input.mouseY);
				canvas.rectangle(r, row.kind == RowKind::Module && over ? selectedModuleColor : moduleColor);
				if (row.kind == RowKind::Module) {
					if (over && row.moduleIndex > 0) {
						const auto index = static_cast<unsigned>(row.moduleIndex);
						tooltip = index < ModuleCount ? tooltips[index] : index < ModuleCount + moveCount ?
						          moveEntries[index - ModuleCount].help : playerEntries[index - ModuleCount - moveCount].help;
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
				} else if (row.kind == RowKind::Boolean) {
					const MenuRect check{x + 7.f, rowY + 2.f, textHeight - 2.f, textHeight - 2.f};
					border(canvas, check, over ? white : MenuColor{1.f, 1.f, 1.f, .8f});
					if (row.on)
						for (int p = 1; p < static_cast<int>(check.w); ++p) {
							canvas.rectangle({check.x + p, check.y + p, .65f, .65f}, selectedModuleColor);
							canvas.rectangle({check.x + check.w - p, check.y + p, .65f, .65f}, selectedModuleColor);
						}
					canvas.text(x + 6.f + rowHeight, rowY + textPadding, textSize, over ? white : muted, row.name);
					if (over && left && input.mouseX >= check.x) {
						row.activate();
						left = false;
					}
				} else {
					canvas.text(x + 6.f, rowY + textPadding, textSize, white, std::string(row.name) + ':');
					const MenuRect field{x + 6.f, rowY + rowHeight, width - 7.f, textHeight - 2.f};
					border(canvas, field, white);
					const bool focused = over && contains(field, input.mouseX, input.mouseY);
					if (row.text) {
						if (focused && left) {
							if (activeText != row.text) {
								commitText();
								activeText = row.text;
								editBuffer = *activeText;
							}
							left = false;
						}
						if (activeText == row.text)
							activeRect = field;
						auto value = std::string_view(activeText == row.text ? editBuffer : *row.text);
						while (value.size() > 1 && canvas.textWidth(value, textSize) > field.w - 4.f)
							value.remove_prefix(1);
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

}  // namespace BuildHelper::Win32
