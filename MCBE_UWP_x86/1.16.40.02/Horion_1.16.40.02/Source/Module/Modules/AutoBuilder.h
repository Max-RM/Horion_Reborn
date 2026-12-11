#pragma once
#include "Module.h"

#include <deque>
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

// Command-mode builder. It does not place blocks through the normal build path:
// every operation is turned into /fill or /setblock commands with absolute
// coordinates, which is what allows it to work at long distances.
class AutoBuilder : public IModule {
private:
	// ------------------------------------------------------------------ settings
	int repeat = 4;         // number of block groups in a line
	int blockLength = 2;    // blocks per group
	int gap = 3;            // empty blocks between groups
	bool stickyMode = false;
	bool lockDirection = false;
	bool verticalDirection = false;
	bool resetBuffer = false;
	bool useBlockData = false;
	int blockData = 0;      // Bedrock aux/data value appended to the block id
	std::string repeatText; // non-empty overrides `repeat` (up to 1000)
	std::string blockLengthText; // non-empty overrides `blockLength` (1..64)
	std::string blockText;  // non-empty overrides the held item
	bool undoHotkeys = false;
	bool undoButton = false;
	bool redoButton = false;
	bool useTickingArea = false;
	bool probeFarEnd = false;
	bool renderSelection = true;
	float renderAlpha = 0.35f;
	int commandsPerTick = 10;

	// --------------------------------------------------------------------- state
	bool hasAnchor = false;
	vec3_ti anchor{};

	// Right-click position captured in the mouse hook, before the vanilla game
	// places its own block and changes what the cursor points at.
	bool clickCaptured = false;
	bool rightHeld = false;   // one capture per physical right-button press
	vec3_ti capturedStart{};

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

	struct BuildOp {
		std::vector<std::string> forward;
		std::vector<std::string> backward;
	};

	struct BuildJob {
		bool active = false;
		int stage = 0;      // 0 idle, 1 ticking area, 2 probe, 3 build, 4 finish
		int ticks = 0;
		bool probeSent = false;
		bool queued = false;
		bool removeQueued = false;
		std::vector<std::string> tickingAreaNames;
		vec3_ti probePos{};
		std::string probeTile;
		std::vector<std::string> forward;
		std::vector<std::string> backward;
		vec3_ti minPos{};
		vec3_ti maxPos{};
	};

	BuildJob job;
	int tickingAreaCounter = 0;
	bool senderDisabled = false;
	std::deque<std::string> pendingCommands;
	std::vector<BuildOp> undoStack;
	std::vector<BuildOp> redoStack;

	// ---------------------------------------------------------------- helpers
	void chat(const char* fmt, ...);
	std::string trim(const std::string& text) const;
	std::string normalizeBlockId(std::string name) const;
	std::string posToString(const vec3_ti& pos) const;
	int effectiveRepeat() const;
	int effectiveBlockLength() const;
	int lineLength() const;
	std::string effectiveBlock() const;
	std::string blockWithData() const;
	vec3_ti placementPosition() const;
	vec3_ti axisFromView() const;
	vec3_ti currentDirection() const;
	bool blockMatches(const vec3_ti& pos, const std::string& tile) const;

	void enqueue(const std::string& command);
	bool sendCommand(const std::string& command);
	void drainQueue();
	void addSetblock(const vec3_ti& pos, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	void addFill(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	void addFillBox(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward);
	std::vector<std::string> makeTickingAreaCommands();

	void handleClick(C_GameMode* gm, const vec3_ti& start);
	void handleClickSafe(C_GameMode* gm, const vec3_ti& start);
	void resetAfterCrash();
	void beginLine(const vec3_ti& start);
	void beginCuboid(const vec3_ti& a, const vec3_ti& b);
	void beginJob(std::vector<std::string> forward, std::vector<std::string> backward, const vec3_ti& minPos, const vec3_ti& maxPos, const vec3_ti& probePos, const std::string& probeTile);
	void updateJob();
	void cancelJob();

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

	// Called from the mouse hook on a right-button press, before the vanilla
	// game handles it. Remembers where the player actually aimed.
	void captureRightClick();
};
