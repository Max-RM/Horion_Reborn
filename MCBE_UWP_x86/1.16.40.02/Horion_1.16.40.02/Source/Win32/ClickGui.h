#pragma once

#include "Construction.h"

namespace BuildHelper::Win32 {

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

struct MenuInput {
	float width, height, mouseX, mouseY;
	bool leftPressed, rightPressed, leftDown;
	int wheel;
	std::string_view text;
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
};

inline constexpr std::array<std::string_view, 5> toolCategories{"Visual", "Player", "World", "Misc", "Movement"};
inline constexpr std::size_t movementCategory = toolCategories.size() - 1;

class ClickGui {
public:
	void draw(MenuCanvas& canvas, const MenuInput& input, Construction& tools,
	          const BuildAim& aim, ClickGuiFeatures features);
	void close(std::string_view keys = {});
	bool editing() const { return activeText != nullptr; }
	bool takeCloseRequest();

private:
	enum Module { Hud, Builder, Cords, Reach, FullBright, Compass, Night, Rainbow, Zoom, TimeScale, Nbt, NbtReadFix,
	              Bridge, Pillar, Area, Fast, Menu, Entities, Chests, Lines, Ores, Names, Map, Points, Day, Look, Shake, ModuleCount };
	struct Window {
		float x = -1.f, y = 4.f, scrollY = 0.f;
		float width = 30.f;
		float animation = 0.f;
		bool extended = true;
	};
	std::array<Window, toolCategories.size()> windows;
	std::array<bool, ModuleCount + moveCount + playerModuleCount> expanded{};
	int draggedWindow = -1;
	float dragX = 0.f, dragY = 0.f;
	const void* slider = nullptr;
	std::string* activeText = nullptr;
	std::string editBuffer;
	MenuRect activeRect{};
	bool closeRequested = false;
	void commitText();
	void applyKeys(std::string_view text);
};

void drawCoordinates(MenuCanvas& canvas, const HudSettings& hud, Position position);

}  // namespace BuildHelper::Win32
