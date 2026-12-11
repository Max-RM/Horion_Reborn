#include "../Source/Win32/WorldTools.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <set>

using namespace BuildHelper::Win32;

namespace {
void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}
}  // namespace

int main() {
	check(floorWorldCell({-.1f, 64.9f, -.9f}) == BlockPosition{-1, 64, -1}, "Use floor on both negative axes");
	check(!floorWorldCell({0, 256, 0}) && !floorWorldCell({0, -.1f, 0}) &&
	      !floorWorldCell({std::numeric_limits<float>::quiet_NaN(), 64, 0}), "Reject out-of-world and invalid positions");
	auto probe = [](const BlockPosition& pos) {
		if (pos == BlockPosition{0, 63, 0})
			return PlacementCell::Support;
		if (pos == BlockPosition{1, 63, 0} || pos == BlockPosition{0, 64, 0})
			return PlacementCell::Replaceable;
		return PlacementCell::Unknown;
	};
	const auto bridge = findFootPlacement({.85f, 64.f, .5f}, {.1f, 0, 0}, true, probe);
	check(bridge && bridge->cell == BlockPosition{1, 63, 0} && bridge->anchor == BlockPosition{0, 63, 0} && bridge->face == 5,
	      "Bridge leads the feet to the next cell and clicks the correct face of the support");
	check(!findFootPlacement({.85f, 64.f, .5f}, {}, true, probe), "Do not lead stationary feet into another cell");
	const auto pillar = findFootPlacement({.5f, 64.7f, .5f}, {.1f, .4f, 0}, false, probe);
	check(pillar && pillar->cell == BlockPosition{0, 64, 0} && pillar->face == 1,
	      "Pillar places on the top face below rising feet");
	check(!findFootPlacement({2, 64, 0}, {}, false, probe), "Do not place in unconfirmed terrain");
	check(!findFootPlacement({0, 0, 0}, {}, false, [](const auto&) { return PlacementCell::Replaceable; }),
	      "Do not sample below the world floor");

	AreaSweep sweep;
	check(sweep.finished(), "No sweep starts without an explicit trigger");
	const AreaTarget goal{{1, 64, -1}, 1, 1};
	sweep.start(goal);
	std::set<BlockPosition> seen;
	const auto first = sweep.next();
	check(first == goal.center, "The incremental sweep starts at the requested height and center");
	seen.insert(first);
	while (!sweep.finished())
		seen.insert(sweep.next());
	check(seen.size() == 27 && seen.count({0, 63, -2}) && seen.count({2, 65, 0}), "A queued sweep visits a symmetric cube once");
	check(!canSweepCell(goal, goal.center, {1, 65, -1}) && !canSweepCell(goal, {1, 0, -1}, {1, 2, -1}) &&
	      !canSweepCell(goal, {30, 64, 0}, {1, 65, -1}), "Leave the original hit, world floor and distant blocks alone");
	auto automatic = goal;
	automatic.automatic = true;
	check(!canSweepCell(automatic, {1, 63, -1}, {1.5f, 64.5f, -.5f}) &&
	      canSweepCell(automatic, {2, 63, -1}, {1.5f, 64.5f, -.5f}), "Automatic clearing leaves the column directly underfoot");
	sweep.reset();
	check(sweep.finished(), "Cancel an unfinished job on context change or disable");
	check(fasterMiningProgress(.125f, 4) == .5f && fasterMiningProgress(.75f, 4) == 1.f &&
	      fasterMiningProgress(0.f, 10) == 0.f && fasterMiningProgress(-1.f, 10) == -1.f && fasterMiningProgress(.25f, 0) == .25f,
	      "Accelerate only positive native progress and preserve unbreakable or unmodified results");
}
