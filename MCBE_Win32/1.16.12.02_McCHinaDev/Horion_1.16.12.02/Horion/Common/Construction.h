#pragma once

#include "BuildCommands.h"
#include "Combat.h"
#include "Compass.h"
#include "MiscTools.h"
#include "ModManager.h"
#include "Keybinds.h"
#include "Movement.h"
#include "PlayerTools.h"
#include "WorldTools.h"

#include <functional>

namespace Horion::Win32 {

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
enum class BuilderMode { Line, Sticky, Schematic, Shapes };
enum class BuilderShape { Cube, Sphere };
enum class BuilderShell { Solid, Hollow, Frame };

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

struct SchematicSettings {
	std::string x, y, z;
	bool optimize = true, includeAir = false, includeWater = true, dryWaterlogged = true;
	bool includeLava = true, includeVoid = false, atAim = false;
};

struct SchematicPlacement {
	BlockPosition first, last;
	std::string block;
	bool single = false;
};

struct SchematicRequest {
	std::optional<BlockHit> hit;
	BuildContext world;
	SchematicSettings settings;
};

struct SchematicQueueResult {
	std::string message;
	bool queued = false;
};

struct AutoBuilderSettings {
	bool enabled = false;
	BuilderMode mode = BuilderMode::Line;
	BuilderShape shape = BuilderShape::Cube;
	BuilderShell stickyType = BuilderShell::Solid, cubeType = BuilderShell::Solid, sphereType = BuilderShell::Solid;
	std::string blockLengthText, repeatText, blockText, blockDataText;
	std::string cubeLengthText = "5", cubeWidthText = "5", cubeHeightText = "5", sphereRadiusText = "5";
	int sphereSquash = 0, sphereSquashAxis = 1, sphereSquashAxis2 = 0;
	int repeat = 4, gap = 3;
	bool lockDirection = false, verticalDirection = false, stickyFaceOffset = true, noBlockPlace = true;
	bool useBlockData = false, airWhenNoBlock = false;
	bool undoHotkeys = false;
	int blockData = 0;
	int commandsPerTick = 10;
	bool tickingArea = true, probeFarEnd = true, chatMessages = true;
	bool renderSelection = true;
	float renderAlpha = .35f;
	SchematicSettings schematic;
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

struct ConstructionBatch {
	enum class Kind { Build, AddArea, RemoveArea };
	std::vector<std::string> commands;
	std::size_t revision = 0;
	Kind kind = Kind::Build;
	std::string areaName;
};

using ConstructionArea = std::array<BlockPosition, 2>;
struct AreaReadiness {
	unsigned ready = 0;
	unsigned total = 0;
	bool complete() const { return total && ready == total; }
};
struct TickingAreaLease {
	std::string save;
	int dimension;
	std::string name;
};

std::optional<BlockPosition> placementPosition(const BlockHit& hit);
std::optional<BlockPosition> axisFromView(ViewAngles view, bool verticalDirection);
std::optional<ConstructionArea> constructionCommandBounds(std::string_view command);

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
	CombatSettings combat;
	MiscSettings misc;
	ModManagerSettings modManager;
	Keybinds keybinds;
	std::optional<SchematicRequest> schematicRequest;
	std::vector<TickingAreaLease> pendingAreaRemovals;

	void worldChanged(const BuildContext& context);
	void setCordsEnabled(bool enabled);
	void setBuilderEnabled(bool enabled);
	void setCordsMode(CordsMode mode);
	void setCloneMask(CloneMask mask);
	void setCloneMove(CloneMove move);
	void setStructureMode(StructureMode mode);
	void setBuilderMode(BuilderMode mode);
	void setStickyMode(bool enabled);
	void setDirectionLock(bool enabled, const std::optional<ViewAngles>& view);
	void resetBuffer(bool notify = false);
	void undo();
	void redo();
	void updateUndoHotkeys(bool playing, bool zDown, bool yDown);
	bool shouldBlockVanillaClick(const BuildAim& aim) const;
	ConstructionFeedback rightClick(const BuildAim& aim, bool senderAvailable);
	SchematicQueueResult queueSchematic(const BuildContext& world, const std::vector<SchematicPlacement>& placements);
	std::vector<std::string> takeNotices();
	std::vector<std::string> drainTick();
	ConstructionBatch commandsForTick() const;
	ConstructionBatch nativeBatch(const BuildContext& world, std::uint64_t now, bool placing,
	                              const std::function<AreaReadiness(const ConstructionArea&)>& probe, std::string_view save = {});
	bool hasActiveTickingArea() const { return area && area->active; }
	bool building() const { return builder.enabled && !queued.empty(); }
	bool hasPendingBuild() const { return !queued.empty(); }
	void useWideFill(bool allowed) { wideFill = allowed; }
	void commandsSent(const ConstructionBatch& batch, std::size_t sent, std::uint64_t now = 0);
	std::vector<SelectionBox> selection(const BuildAim& aim) const;

private:
	std::optional<BlockPosition> direction(const BuildAim& aim) const;
	int lineLength() const;
	void cordsClick(const BuildAim& aim, ConstructionFeedback& result);
	void builderClick(const BuildAim& aim, bool senderAvailable, ConstructionFeedback& result);
	void resetCords();
	void replay(bool redo);
	std::size_t batchEnd() const;
	void finishBuild(bool complete);
	struct BuildOp {
		std::vector<std::string> forward, backward;
		BuildOp takePrefix(std::size_t count);
		BuildOp takeSuffix(std::size_t count);
	};
	enum class BuildAction { Place, Undo, Redo };
	void enqueue(BuildOp proposed, SelectionBox bounds);

	const void* level = nullptr;
	const void* player = nullptr;
	const void* server = nullptr;
	int dimension = 0;
	std::array<BlockPosition, 4> clickedBlocks{};
	std::size_t clickCount = 0;
	bool structureOrigin = false;
	std::optional<PlayerPose> savedPose;
	bool prevZ = false, prevY = false;
	std::optional<BlockPosition> anchor, lockedAxis;
	std::vector<std::string> queued;
	std::vector<std::string> notices;
	std::size_t next = 0, revision = 0;
	BuildAction action = BuildAction::Place;
	std::optional<BuildAction> pendingReplay;
	std::optional<SelectionBox> jobBounds;
	std::optional<BuildOp> recording;
	std::vector<BuildOp> undoStack, redoStack;
	struct TickingArea {
		ConstructionArea bounds;
		std::string name;
		std::uint64_t deadline;
		std::uint64_t maxDeadline;
		std::uint64_t retainUntil = 0;
		unsigned mostReady = 0;
		bool active = false;
	};
	std::optional<TickingArea> area;
	bool wideFill = false;
};

}  // namespace Horion::Win32
