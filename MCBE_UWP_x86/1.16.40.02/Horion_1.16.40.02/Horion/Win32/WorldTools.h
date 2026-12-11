#pragma once

#include "BuildCommands.h"

#include <functional>

namespace Horion::Win32 {

inline constexpr int worldCoordinateLimit = 29999999;

struct WorldToolSettings {
	static constexpr int maxRadius = 10;
	static constexpr int maxBreakSpeed = 10;
	bool bridge = false, bridgeSpoof = false, pillar = false;
	float pillarMotion = .5f;
	bool area = false, autoDestroy = false, veinMiner = false;
	int radius = 4;
	bool fastBreak = false;
	int breakSpeed = 4;
};

enum class PlacementCell { Unknown, Replaceable, Support, Obstruction };
struct BlockPlacement {
	BlockPosition cell, anchor;
	std::uint8_t face;
};

bool validWorldCell(const BlockPosition& cell);
std::optional<BlockPosition> floorWorldCell(Position position);
std::optional<BlockPlacement> findFootPlacement(Position feet, Position motion, bool lookAhead,
	const std::function<PlacementCell(const BlockPosition&)>& probe);
float fasterMiningProgress(float delta, int multiplier);

struct AreaTarget {
	BlockPosition center;
	int radius;
	std::uint8_t face;
	const void* match = nullptr;  // Compare the saved state identity, never dereference it.
	bool automatic = false;
};

class AreaSweep {
public:
	void start(AreaTarget target);
	void reset() { job.reset(); }
	const std::optional<AreaTarget>& target() const { return job; }
	bool finished() const;
	BlockPosition next();  // Call only before finished(). Each call budgets one cell, even if skipped.

private:
	std::optional<AreaTarget> job;
	int cursor = 0;
};

bool canSweepCell(const AreaTarget& goal, const BlockPosition& cell, Position feet);

}  // namespace Horion::Win32
