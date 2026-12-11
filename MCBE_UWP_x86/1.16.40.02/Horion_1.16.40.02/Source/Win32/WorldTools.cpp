#include "WorldTools.h"

#include "GameProfile.h"

#include <algorithm>
#include <cmath>

namespace BuildHelper::Win32 {

bool validWorldCell(const BlockPosition& cell) {
	constexpr int limit = Profile::worldCoordinateLimit;
	return cell[0] >= -limit && cell[0] <= limit && cell[1] >= 0 && cell[1] <= 255 &&
	       cell[2] >= -limit && cell[2] <= limit;
}

std::optional<BlockPosition> floorWorldCell(Position position) {
	const auto x = std::floor(double(position.x));
	const auto y = std::floor(double(position.y));
	const auto z = std::floor(double(position.z));
	constexpr auto limit = double(Profile::worldCoordinateLimit);
	if (!(x >= -limit && x <= limit && y >= 0. && y <= 255. && z >= -limit && z <= limit))
		return std::nullopt;
	return BlockPosition{int(x), int(y), int(z)};
}

std::optional<BlockPlacement> findFootPlacement(Position feet, Position motion, bool lookAhead,
	const std::function<PlacementCell(const BlockPosition&)>& probe) {
	// The face points from the supporting block towards the new block.
	constexpr BlockPosition faceOffsets[]{{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
	constexpr std::uint8_t order[]{1, 2, 3, 4, 5, 0};  // Prefer building on top, then against an edge.
	const auto place = [&](const BlockPosition& cell) -> std::optional<BlockPlacement> {
		if (probe(cell) != PlacementCell::Replaceable)
			return std::nullopt;
		for (const auto face : order) {
			const auto& offset = faceOffsets[face];
			const BlockPosition anchor{cell[0] - offset[0], cell[1] - offset[1], cell[2] - offset[2]};
			if (validWorldCell(anchor) && probe(anchor) == PlacementCell::Support)
				return BlockPlacement{cell, anchor, face};
		}
		return std::nullopt;
	};
	feet.y -= .5f;
	const auto below = floorWorldCell(feet);
	if (!below)
		return std::nullopt;
	if (const auto placement = place(*below))
		return placement;
	const float speed = std::hypot(motion.x, motion.z);
	if (lookAhead && std::isfinite(speed) && speed >= .01f) {
		const auto lead = floorWorldCell({feet.x + motion.x / speed * .4f, feet.y, feet.z + motion.z / speed * .4f});
		if (lead && lead != below)
			return place(*lead);
	}
	return std::nullopt;
}

float fasterMiningProgress(float delta, int multiplier) {
	if (!std::isfinite(delta) || delta <= 0.f || delta >= 1.f || multiplier <= 1)
		return delta;
	return std::min(1.f, delta * std::min(multiplier, WorldToolSettings::maxBreakSpeed));
}

void AreaSweep::start(AreaTarget target) {
	if (!validWorldCell(target.center) || target.face > 5) {
		reset();
		return;
	}
	target.radius = std::clamp(target.radius, 1, WorldToolSettings::maxRadius);
	job = target;
	cursor = 0;
}

bool AreaSweep::finished() const {
	if (!job)
		return true;
	const int side = job->radius * 2 + 1;
	return cursor >= side * side * side;
}

BlockPosition AreaSweep::next() {
	const int radius = job->radius;
	const int side = radius * 2 + 1;
	const int index = cursor++;
	const auto offset = [](int n) { return n % 2 ? -(n + 1) / 2 : n / 2; };
	return {job->center[0] + offset(index % side),
	        job->center[1] + offset(index / (side * side)),
	        job->center[2] + offset(index / side % side)};
}

bool canSweepCell(const AreaTarget& goal, const BlockPosition& cell, Position feet) {
	if (!validWorldCell(cell) || cell[1] == 0 || cell == goal.center)
		return false;
	if (goal.automatic) {
		const auto below = floorWorldCell(feet);
		if (!below || (cell[0] == (*below)[0] && cell[2] == (*below)[2] && cell[1] <= (*below)[1]))
			return false;
	}
	// Stay inside the vanilla Creative host's 12.5-block action check even
	// when the separate Build Reach module is configured for a longer cursor.
	const double x = double(cell[0]) - feet.x, y = double(cell[1]) - feet.y, z = double(cell[2]) - feet.z;
	return x * x + y * y + z * z <= 11.5 * 11.5;
}

}  // namespace BuildHelper::Win32
