#pragma once
#include "Module.h"

#include <deque>
#include <mutex>
#include <string>
#include <vector>

// Called by the vanilla chat hook with the real command sender object so the
// module can adopt it without the player having to type anything. Defined in
// AutoBuilder.cpp.
void abNotifyRealSender(void* sender);

// Called by the screen render hooks with the live ScreenContext. The engine
// uses the same structure to build ClientInstanceScreenModel objects, so it
// carries the exact ClientInstance / network-system pair a command needs.
void abNotifyScreenContext(void* ctx);

// Called from the game-mode tick hook. Schematic import is a one-shot setting,
// so it is serviced here as well and keeps working while the module itself is
// disabled (settings stay visible in the ClickGui).
void abProcessPendingImport();

// Records the game thread so file import and job setup never race with onTick
// from the render thread.
void abMarkGameThread();

// In-game schematic file browser. It is drawn by ClickGui::render (right on top
// of the menu) and driven from ClickGui input, because the native dialogs are
// not available inside the UWP AppContainer.
void abRenderSchematicBrowser();
void abCloseSchematicBrowser();
void abBrowserWheel(bool up);
bool abSchematicBrowserOpen();
void abBrowserClick(int key, bool down);

// True while the WinRT FileOpenPicker is on screen. The game must not build
// while the user is picking a file, so the placement path checks this too.
bool abWinRtPickerActive();

// Command-mode builder. It does not place blocks through the normal build path:
// every operation is turned into /fill or /setblock commands with absolute
// coordinates, which is what allows it to work at long distances.
class AutoBuilder : public IModule {
private:
	// ------------------------------------------------------------------ settings
	int repeat = 4;         // number of block groups in a line
	int blockLength = 2;    // blocks per group
	int gap = 3;            // empty blocks between groups
	int buildMode = 0;      // 0 = line, 1 = sticky, 2 = schematic
	bool stickyFaceOffset = false; // sticky corners on the face instead of the clicked block
	bool lockDirection = false;
	bool verticalDirection = false;
	bool resetBuffer = false;
	// Optional Bedrock data/state appended to the block id. Accepts a numeric
	// data value ("1") or a raw state list ("[\"facing_direction\"=1]").
	std::string blockDataText;
	std::string repeatText; // non-empty overrides `repeat` (up to 1000)
	std::string blockLengthText; // non-empty overrides `blockLength` (1..64)
	std::string blockText;  // non-empty overrides the held item
	bool airWhenNoBlock = true; // build with air when no block id can be read
	bool chatMessages = false;  // print module messages in chat (off by default)

	// Schematic import (defaults match SchematicToCommands).
	bool schematicOptimize = true;
	bool schematicAir = false;
	bool schematicWater = true;
	bool schematicDryWaterlogged = true;
	bool schematicLava = true;
	bool schematicVoid = false;
	bool schematicAtCrosshair = false; // origin at the aimed block instead of the player
	std::string schematicPath;         // explicit .schematic path; empty opens the picker
	// Optional per-axis placement overrides. Empty = follow the player/aim.
	// "123" is absolute, "~" is the player axis and "~N" is an offset from it.
	std::string coordXText;
	std::string coordYText;
	std::string coordZText;
	bool importSchematicButton = false;

	// Sticky corners: keep the held block out of the world so the click only
	// selects a corner (ToolBox-like corner selection).
	bool noBlockPlace = true;

	bool undoHotkeys = false;
	bool undoButton = false;
	bool redoButton = false;
	bool useTickingArea = false;
	bool probeFarEnd = false;
	bool renderSelection = true;
	float renderAlpha = 0.35f;
	int commandsPerTick = 20;

	// Shapes mode (fourth build mode). All shapes grow in +X/+Y/+Z from the
	// clicked placement position, like the MCPE Master quick-build module.
	int shapeType = 0;   // 0 = cube, 1 = sphere
	int cubeType = 0;    // 0 = solid, 1 = hollow (walls), 2 = frame (edges)
	// Sticky boxes use the same solid/hollow/frame choice as cube shapes.
	int stickyType = 0;  // 0 = solid, 1 = hollow (walls), 2 = frame (edges)
	// Cube dimensions are text fields, like the sphere radius, so an exact size
	// can be typed instead of dragging a slider.
	std::string cubeLengthText = "8";  // blocks along +X
	std::string cubeWidthText = "8";   // blocks along +Z
	std::string cubeHeightText = "8";  // blocks along +Y
	int sphereType = 0;  // 0 = solid, 1 = hollow (shell)
	std::string sphereRadiusText = "8";
	// Flattening: 0 is a true sphere, 100 collapses the chosen axis into a flat
	// disc (a filled circle, or a ring when hollow). In between it is an
	// ellipsoid. Up to two axes may be flattened (never all three).
	// Axis 0 = X, 1 = Y (vertical, default), 2 = Z.
	int sphereSquash = 0;
	int sphereSquashAxis = 1;
	int sphereSquashAxis2 = 0;  // 0 = none, 1 = X, 2 = Y, 3 = Z

	// --------------------------------------------------------------------- state
	bool hasAnchor = false;
	vec3_ti anchor{};

	// Right-click position captured in the mouse hook, before the vanilla game
	// places its own block and changes what the cursor points at.
	bool clickCaptured = false;
	bool rightHeld = false;   // one capture per physical right-button press
	vec3_ti capturedStart{};  // block + face normal: where the line begins
	vec3_ti capturedBlock{};  // the block actually aimed at (used by sticky mode)

	// World identity (the player's BlockSource). A change means we left the
	// world, so queued commands and undo history must not leak into the new one.
	void* lastRegion = nullptr;

	bool lockCaptured = false;
	vec3_ti lockedAxis{};
	bool prevLockDirection = false;

	bool prevUndoButton = false;
	bool prevRedoButton = false;
	bool prevZ = false;
	bool prevY = false;
	// A single Undo/Redo press made while the previous job is still finishing
	// must not be lost: it is remembered and executed as soon as the queue is
	// empty instead of forcing the user to press the key again.
	bool pendingUndo = false;
	bool pendingRedo = false;

	struct BuildOp {
		std::vector<std::string> forward;
		std::vector<std::string> backward;
		vec3_ti minPos{};
		vec3_ti maxPos{};
		// True when this op built a sphere; undo/redo must use the sphere
		// distance test for the near-build check even if the current mode changed.
		bool sphereShape = false;
	};

	struct BuildJob {
		bool active = false;
		int stage = 0;      // 0 idle, 1 ticking area, 2 probe, 3 build, 4 finish
		int ticks = 0;
		bool probeSent = false;
		bool queued = false;
		bool removeQueued = false;
		bool undoable = true;  // air builds erase blocks and cannot be undone
		// Undo/redo replays run through the same ticking-area pipeline but must
		// not push another entry onto the undo stack.
		bool recordUndo = true;
		bool replay = false;
		bool replayRedo = false;
		// True when the whole build volume lies within NEAR_BUILD_RADIUS blocks
		// of the player. Such a build is already inside the loaded area, so no
		// ticking area, far probe or settle delay is needed even when those
		// options are enabled.
		bool nearBuild = false;
		// True when this job builds a sphere (used by the near-build test).
		bool sphereShape = false;
		std::vector<std::string> tickingAreaNames;
		vec3_ti probePos{};
		std::string probeTile;
		// The far chunk is not loaded on the client, so the probe confirms it
		// server-side: /execute ... detect places a barrier next to the player.
		vec3_ti nearProbePos{};
		bool nearProbeSet = false;
		int probeAttempts = 0;
		std::vector<std::string> forward;
		std::vector<std::string> backward;
		vec3_ti minPos{};
		vec3_ti maxPos{};
	};

	BuildJob job;
	int tickingAreaCounter = 0;
	bool senderDisabled = false;
	// True while this module holds the ModManager /fill and /tickingarea patches
	// for an active build. The patches are released when the queue is empty.
	bool builderPatchesHeld = false;
	bool builderTickingHeld = false;
	std::deque<std::string> pendingCommands;
	std::vector<BuildOp> undoStack;
	std::vector<BuildOp> redoStack;

	// ------------------------------------------------------- schematic browser
	// Touched from the ClickGui input thread and the render thread, so the
	// entries and the pending selection are guarded by browserMutex.
	mutable std::mutex browserMutex;
	bool browserOpen = false;
	bool browserUnreadable = false;
	std::wstring browserDir; // empty = drive list
	struct BrowserEntry {
		std::wstring name;
		bool isDir = false;
		unsigned long long size = 0;
	};
	std::vector<BrowserEntry> browserEntries;
	int browserScroll = 0;
	int browserVisibleRows = 1;
	std::wstring browserPickedPath;
	bool browserPickedReady = false;
	// Clicks arrive on the loader thread, where the mouse position is stale.
	// The press is queued here and handled by the next render pass, which has
	// the same fresh coordinates the menu itself uses.
	int browserPendingKey = -1;
	bool browserPendingDown = false;

	void openSchematicBrowserLocked();
	void refreshBrowserLocked();
	void browserGoUpLocked();
	void browserActivateLocked(int index);
	void browserHandleClickLocked(int key, bool down, const vec2_t& mouse);
	bool browserTakePicked(std::wstring& outPath);

	// ---------------------------------------------------------------- helpers
	void chat(const char* fmt, ...);
	std::string trim(const std::string& text) const;
	std::string normalizeBlockId(std::string name) const;
	std::string posToString(const vec3_ti& pos) const;
	inline bool isStickyMode() const { return buildMode == 1; }
	inline bool isSchematicMode() const { return buildMode == 2; }
	inline bool isShapesMode() const { return buildMode == 3; }
	int effectiveRepeat() const;
	int effectiveBlockLength() const;
	int lineLength() const;
	std::string effectiveBlock() const;
	std::string blockWithData() const;
	vec3_ti placementPosition() const;
	vec3_ti axisFromView() const;
	vec3_ti currentDirection() const;
	bool blockMatches(const vec3_ti& pos, const std::string& tile) const;
	bool blockIsAir(const vec3_ti& pos) const;
	// True when the farthest corner of the block volume [minPos, maxPos] is no
	// farther than NEAR_BUILD_RADIUS from the player.
	bool isBuildNearPlayer(const vec3_ti& minPos, const vec3_ti& maxPos, bool sphereShape) const;

	void enqueue(const std::string& command);
	bool sendCommand(const std::string& command);
	void drainQueue();
	void addSetblock(const vec3_ti& pos, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	void addFill(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	void addFillBox(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	std::vector<std::string> makeTickingAreaCommands();

	void handleClick(C_GameMode* gm, const vec3_ti& start, const vec3_ti& block);
	void handleClickSafe(C_GameMode* gm, const vec3_ti& start, const vec3_ti& block);
	void resetAfterCrash();
	void beginLine(const vec3_ti& start);
	void beginCuboid(const vec3_ti& a, const vec3_ti& b);
	void beginShape(const vec3_ti& origin);
	// Shared solid/hollow/frame box builder. type: 0 = solid, 1 = hollow,
	// 2 = frame. Hollow falls back to solid when any side is smaller than 3,
	// because there would be no interior to leave empty.
	void addBoxShape(const vec3_ti& lo, const vec3_ti& hi, int type, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	void addCubeShape(const vec3_ti& origin, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	void addSphereShape(const vec3_ti& origin, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	bool shapeBounds(const vec3_ti& origin, vec3_ti& lo, vec3_ti& hi) const;
	int shapeSphereRadius() const;
	// Parses the cube dimension text fields, clamping each to 1..MAX_SHAPE_DIM.
	void shapeCubeDims(int& length, int& width, int& height) const;
	// Integer semi-axes of the (possibly flattened) sphere. The flattened axis is
	// shortened by sphereSquash percent; the others stay at the radius.
	void sphereSemiAxes(int& sx, int& sy, int& sz) const;
	void beginJob(std::vector<std::string> forward, std::vector<std::string> backward, const vec3_ti& minPos, const vec3_ti& maxPos, const vec3_ti& probePos, const std::string& probeTile, bool undoable, bool recordUndo = true, bool replay = false, bool replayRedo = false, bool sphereShape = false);
	void updateJob();
	void cancelJob();
	// Keeps the ModManager /fill and /tickingarea patches applied for as long as
	// a job or a pending command queue exists.
	void syncBuilderPatches();

	vec3_ti schematicOrigin() const;
	bool importSchematicFile(const std::wstring& path);
	void importSchematic();
	void importSchematicSafe();

	void doUndo();
	void doRedo();

public:
	AutoBuilder();
	~AutoBuilder();

	virtual const char* getModuleName() override;
	virtual void onEnable() override;
	virtual void onDisable() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onLevelRender() override;
	virtual void onLoadConfig(void* conf) override;

	// Serves the one-shot "Import schematic" setting from the game-mode tick
	// hook, so it also works while the module is disabled.
	void processImportRequest();
	void processSchematicBrowser();
	bool shouldSuppressPlacement();
	bool isBrowserOpen() const;
	void browserClick(int key, bool down);
	void browserWheel(bool up);
	void renderSchematicBrowser();
	void closeSchematicBrowser();

	// Called from the mouse hook on a right-button press, before the vanilla
	// game handles it. Remembers where the player actually aimed.
	void captureRightClick();
};
