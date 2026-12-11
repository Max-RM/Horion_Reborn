#pragma once

#include "BuildCommands.h"
#include "Compass.h"
#include "Movement.h"
#include "PlayerTools.h"
#include "WorldTools.h"

namespace BuildHelper::Win32 {

struct ViewAngles {
	float pitch, yaw;
};

struct PlayerPose {
	Position position;
	ViewAngles view;
};

enum class HitBlockKind { Other, Command, Structure };

struct BlockHit {
	BlockPosition block;
	unsigned face;
	HitBlockKind kind = HitBlockKind::Other;
};

struct BuildAim {
	std::optional<BlockHit> hit;
	std::optional<ViewAngles> view;
	std::string heldBlock;
	bool woodenAxe = false;
	std::optional<Position> position;
};

enum class CordsMode { SetBlock, Fill, Clone, TickingArea, TestForBlocks };
enum class CloneMask { None, Filtered, Masked, Replace };
enum class CloneMove { None, Force, Move, Normal };
enum class StructureMode { None, Load, Save };

struct AutoCordsSettings {
	bool enabled = false;
	CordsMode mode = CordsMode::SetBlock;
	CloneMask cloneMask = CloneMask::None;
	CloneMove cloneMove = CloneMove::None;
	bool teleportBackToOrigin = false;
	bool axeToolMode = false;
	bool renderSelection = true;
	float renderAlpha = .35f;
	StructureMode structure = StructureMode::None;
	bool giveBlockItem = false;
};

struct AutoBuilderSettings {
	bool enabled = false;
	std::string blockLengthText, repeatText, blockText;
	int repeat = 4, gap = 3;
	bool stickyMode = false, lockDirection = false, verticalDirection = false;
	bool useBlockData = false;
	bool undoHotkeys = false;
	int blockData = 0;
	int commandsPerTick = 10;
	bool renderSelection = true;
	float renderAlpha = .35f;
};

struct HudSettings {
	bool enabled = true;
	bool coordinates = false;
	float scale = 1.f;
	bool tabGui = false, arrayList = false, clickToggle = false, watermark = false;
	bool keybinds = true, armor = false, keystrokes = false, fps = false, cps = false, alwaysShow = false;
};

struct VisualSettings {
	bool showTooltips = true;
	bool entityOutline = false, outlineRainbow = false, mobOutline = false, outline2d = false;
	bool pathLine = false, namePlates = false, displayArmor = false;
	bool minimap = false, minimapGrid = true;
	int minimapSize = 100;
	float minimapPixel = 2.5f, minimapZoom = 1.f, minimapBackground = .2f, minimapOpacity = 1.f;
	bool chestOutline = false, oreHighlight = false;
	bool waypoints = false, interdimensional = false, waypointCoords = false;
	float waypointSize = 1.f;
	bool timeChanger = false;
	float dayFraction = .5f;
	bool freelook = false, shakeControl = false;
};

enum class SkyMode { Vanilla, Night, Rainbow };

struct LocalViewSettings {
	static constexpr float minReach = 7.f;
	static constexpr float maxReach = 200.f;
	static constexpr float minZoom = 1.5f, maxZoom = 8.f;
	static constexpr int minTickRate = 1, maxTickRate = 100, vanillaTickRate = 20;
	bool buildReach = false;
	float localReach = minReach;
	bool fullBright = false;
	SkyMode sky = SkyMode::Vanilla;
	bool zoom = false, smoothZoom = true;
	float zoomFactor = 3.f;
	bool timeScale = false;
	int ticksPerSecond = vanillaTickRate;
};

struct NbtSettings {
	bool inspectMob = false;
	bool fullItemRead = true;  // Preserve the previous Win32 .nbt read behavior.
};

struct SelectionBox {
	BlockPosition minimum, maximum;  // Inclusive block coordinates, as in the original modules.
	float red, green, blue, alpha;
};

struct ConstructionFeedback {
	std::vector<std::string> messages;
	std::string clipboard;
	std::string itemSnbt;
	std::optional<PlayerPose> restore;
};

std::optional<BlockPosition> placementPosition(const BlockHit& hit);
std::optional<BlockPosition> axisFromView(ViewAngles view, bool verticalDirection);

class Construction {
public:
	AutoCordsSettings cords;
	AutoBuilderSettings builder;
	HudSettings hud;
	VisualSettings visual;
	CompassSettings compass;
	LocalViewSettings localView;
	NbtSettings nbt;
	WorldToolSettings worldTools;
	MovementSettings movement;
	PlayerSettings playerTools;

	void worldChanged(const BuildContext& context);
	void setCordsEnabled(bool enabled);
	void setBuilderEnabled(bool enabled);
	void setCordsMode(CordsMode mode);
	void setCloneMask(CloneMask mask);
	void setCloneMove(CloneMove move);
	void setStructureMode(StructureMode mode);
	void setStickyMode(bool enabled);
	void setDirectionLock(bool enabled, const std::optional<ViewAngles>& view);
	void resetBuffer(bool notify = false);
	void undo();
	void redo();
	void updateUndoHotkeys(bool playing, bool zDown, bool yDown);
	bool shouldBlockVanillaClick(const BuildAim& aim) const;
	ConstructionFeedback rightClick(const BuildAim& aim, bool senderAvailable);
	std::vector<std::string> takeNotices();
	std::vector<std::string> drainTick();
	std::vector<SelectionBox> selection(const BuildAim& aim) const;

private:
	std::optional<BlockPosition> direction(const BuildAim& aim) const;
	int lineLength() const;
	void cordsClick(const BuildAim& aim, ConstructionFeedback& result);
	void builderClick(const BuildAim& aim, bool senderAvailable, ConstructionFeedback& result);
	void resetCords();
	void replay(bool redo);
	struct BuildOp {
		std::vector<std::string> forward, backward;
	};

	const void* level = nullptr;
	const void* player = nullptr;
	int dimension = 0;
	std::array<BlockPosition, 4> clickedBlocks{};
	std::size_t clickCount = 0;
	bool structureOrigin = false;
	std::optional<PlayerPose> savedPose;
	bool prevZ = false, prevY = false;
	std::optional<BlockPosition> anchor, lockedAxis;
	std::vector<std::string> queued;
	std::vector<std::string> notices;
	std::size_t next = 0;
	std::optional<SelectionBox> jobBounds;
	std::optional<BuildOp> recording;
	std::vector<BuildOp> undoStack, redoStack;
};

}  // namespace BuildHelper::Win32
