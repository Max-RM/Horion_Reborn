#pragma once

#include "Construction.h"

namespace Horion::Win32 {

struct MenuRect {
	float x, y, w, h;
};

struct MenuColor {
	float r, g, b, a = 1.f;
};

class MenuCanvas {
public:
	virtual ~MenuCanvas() = default;
	virtual void rectangle(MenuRect rect, MenuColor color) = 0;
	virtual void text(float x, float y, float size, MenuColor color, std::string_view value) = 0;
	virtual float textWidth(std::string_view value, float size) = 0;
};

struct MenuKeyPress {
	KeyChord chord;
	std::size_t textBefore;
};

struct MenuInput {
	float width, height, mouseX, mouseY;
	bool leftPressed, rightPressed, leftDown;
	int wheel;
	std::string_view text;
	const MenuKeyPress* keys = nullptr;
	std::size_t keyCount = 0;
	BuildContext world{};
};

struct ClickGuiFeatures {
	bool worldTools = false;
	bool heldItem = false;
	bool restorePose = false;
	bool buildReach = false;
	bool fullBright = false;
	bool giveBlockItem = false;
	bool nbt = false;
	bool sky = false;
	bool zoom = false;
	bool timeScale = false;
	bool autoBridge = false;
	bool autoPillar = false;
	bool areaBreak = false;
	bool fastBreak = false;
	bool bridgeSpoof = false;
	bool menuSettings = false, armor = false, actors = false, projection = false;
	bool terrainVisuals = false, dayTime = false, freelook = false, shakeControl = false;
	std::uint32_t movement = 0;
	std::uint32_t player = 0;
	std::uint32_t combat = 0, misc = 0;
	bool compass = true, compassWaypoints = true, hudClickToggle = true;
	bool autoBuilder = true, autoCords = true, constructionSelection = true;
	bool schematics = false, tickingAreas = false;
	bool keybinds = false;
	ModManagerFeatures mods;
};

inline constexpr std::array<std::string_view, 6> toolCategories{"Visual", "Player", "World", "Misc", "Movement", "Combat"};
inline constexpr std::size_t movementCategory = 4, combatCategory = 5;

class ClickGui {
public:
	void draw(MenuCanvas& canvas, const MenuInput& input, Construction& tools,
	          const BuildAim& aim, ClickGuiFeatures features);
	void close(std::string_view keys = {});
	bool editing() const { return activeText != nullptr; }
	bool capturesKeys() const { return editing() || !bindingModule.empty(); }
	std::size_t textSession() const { return editSession; }
	bool takeCloseRequest();
	std::string takeCopiedText();

private:
	enum Module { Hud, Builder, Cords, Reach, FullBright, Compass, Night, Rainbow, Zoom, Timer, Nbt, NbtReadFix,
	              Bridge, Pillar, Area, Fast, Menu, Entities, Chests, Lines, Ores, Names, Map, Points, Day, Look, Shake, Mods, ModuleCount };
	struct Window {
		float x = -1.f, y = 4.f, scrollY = 0.f;
		float width = 30.f;
		float animation = 0.f;
		bool extended = true;
	};
	std::array<Window, toolCategories.size()> windows;
	std::array<bool, ModuleCount + moveCount + playerModuleCount + combatCount + miscCount> expanded{};
	int draggedWindow = -1;
	float dragX = 0.f, dragY = 0.f;
	const void* slider = nullptr;
	std::string* activeText = nullptr;
	std::string editBuffer;
	std::size_t caret = 0, selectionAnchor = 0;
	std::size_t editSession = 0;
	std::string copiedText;
	std::string_view bindingModule;
	MenuRect activeRect{};
	bool closeRequested = false;
	void commitText();
	void applyKeys(std::string_view text);
	void applyKeyPress(KeyChord key, Construction& tools);
	std::string_view pressedButton;
	float buttonFade = 0.f;
};

void drawCoordinates(MenuCanvas& canvas, const HudSettings& hud, Position position);

}  // namespace Horion::Win32
