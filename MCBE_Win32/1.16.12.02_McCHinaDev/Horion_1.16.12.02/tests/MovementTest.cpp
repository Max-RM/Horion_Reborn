#include "../Horion/Common/Movement.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace Horion::Win32;

namespace {

void check(bool condition, const char* message) {
	if (!condition) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
}

bool near(float a, float b) { return std::abs(a - b) < .001f; }

void motionTests() {
	MovementSettings settings;
	check(settings.mask() == 0, "Every Movement setting starts disabled");
	MovementInput keys;
	keys.forward = keys.right = true;
	const auto diagonal = movementDirection(keys, 0);
	check(diagonal.x < 0 && diagonal.z > 0 && near(std::hypot(diagonal.x, diagonal.z), 1),
	      "Normalize diagonal input in Minecraft's coordinate convention");
	keys.right = false;
	const auto east = movementDirection(keys, -90.f);
	check(near(east.x, 1) && near(east.z, 0), "Yaw -90 faces positive X");
	check(near(thrustDirection(0, -90).y, 1), "Negative pitch points upward");

	MovementMemory memory;
	MovementFrame frame;
	frame.playing = true;
	frame.velocity = {.04f, -.3f, .02f};
	const auto decide = [&](std::uint32_t bound = allMoveModules) { return movementDecision(settings, bound, keys, frame, memory); };
	settings[MoveModule::AirStuck] = settings[MoveModule::Fly] = true;
	auto move = decide();
	check(move.changed && move.velocity.x == 0 && move.velocity.y == 0 && move.velocity.z == 0,
	      "AirStuck wins over Fly in the air");
	check(near(decide(allMoveModules & ~moveBit(MoveModule::AirStuck)).velocity.z, .22f),
	      "An unavailable module cannot suppress other movement");
	settings[MoveModule::Jetpack] = true;
	settings.thrustSpeed = 1.5f;
	frame.pitch = -90;
	keys.thrust = true;
	check(near(decide().velocity.y, 1.5f), "Deliberately holding Jetpack takes precedence over an air hold");
	frame.pitch = std::numeric_limits<float>::quiet_NaN();
	check(!decide().changed, "Do not write motion from invalid aim angles");
	frame.pitch = 0;
	keys.thrust = false;
	settings = {};
	settings[MoveModule::AirSwim] = settings[MoveModule::Glide] = true;
	move = decide();
	check(near(move.velocity.z, .2f) && near(move.velocity.y, -.058f), "Gliding overrides Glide and steers in the air");
	settings[MoveModule::CubeGlide] = settings[MoveModule::Bhop] = true;
	settings.slideSpeed = 2.f;
	move = decide();
	check(near(move.velocity.z, .6f) && near(move.velocity.y, -.023f) && !move.groundJump,
	      "CubeGlide takes priority over AirSwim and Bhop in midair");
	frame.grounded = true;
	move = decide();
	check(move.groundJump && near(move.velocity.z, settings.hopSpeed), "Bhop requests a native jump on the ground");
	settings = {};
	settings[MoveModule::Speed] = settings[MoveModule::NoSlowDown] = true;
	settings.sprintSpeed = 2.f;
	frame.usingItem = true;
	check(near(decide().velocity.z, .266f), "Speed provides a bounded ground-speed target");
	settings[MoveModule::Speed] = false;
	check(near(decide().velocity.z, .10f), "NoSlowDown limits the walking slowdown during item use");
	frame.usingItem = false;
	check(!decide().changed, "NoSlowDown leaves unused items alone");

	settings = {};
	settings[MoveModule::AirJump] = settings[MoveModule::HighJump] = true;
	frame.grounded = false;
	keys.jump = true;
	check(!decide().changed, "Do not treat a ground jump as a second jump on its take-off tick");
	keys.jump = false;
	decide();
	keys.jump = true;
	check(near(decide().velocity.y, 1.f), "A new airborne press jumps using the selected power");
	for (int i = 0; i < 12; ++i) check(!decide().changed, "Holding Space does not repeat an air jump by default");
	settings.legacyJump = true;
	check(decide().changed && !decide().changed, "Legacy hold repeats with a cooldown, not every tick");
	keys.jump = false;
	settings = {};
	settings[MoveModule::Glide] = settings[MoveModule::Spider] = true;
	check(near(decide().velocity.y, -.01f), "Glide applies only to descending airborne motion");
	frame.wall = true;
	frame.ledge = 1.f;
	check(near(decide().velocity.y, .3f), "Spider slows as it approaches the crest");
	settings.avoidOvershooting = false;
	check(near(decide().velocity.y, .6f), "Spider can use the full configured speed");
	settings[MoveModule::Jesus] = true;
	frame.liquid = true;
	check(near(decide().velocity.y, .095f), "Jesus rises in liquid without applying air modules");
	keys.sneak = true;
	check(!decide().changed, "Holding crouch allows diving");

	settings = {};
	settings[MoveModule::InventoryMove] = settings[MoveModule::Fly] = true;
	frame.playing = frame.liquid = false;
	frame.grounded = true;
	keys.sneak = false;
	check(!decide().changed, "Do not control movement in a non-gameplay scene unless InventoryMove is permitted");
	frame.inventory = true;
	keys.jump = true;
	move = decide();
	check(move.groundJump && near(move.velocity.z, .125f) && near(move.velocity.y, frame.velocity.y),
	      "Verified inventory input takes its own walk/jump path, not Fly");
	const auto tuned = scaledKnockback({1, 2, 3}, {3, 6, 1}, .5f, 0.f);
	check(near(tuned.x, 2.f) && near(tuned.y, 2.f) && near(tuned.z, 2.f), "Scale the impulse, not the player's existing velocity");
}

void pathTests() {
	const BlockPosition start{0, 64, 0}, goal{2, 64, 0};
	const WalkProbe platform = [](const BlockPosition& p) {
		if (p[0] < -2 || p[0] > 2 || std::abs(p[2]) > 2) return WalkCell::Unknown;
		if (p == BlockPosition{1, 63, 0}) return WalkCell::Unsafe;
		return p[1] == 63 ? WalkCell::Support : WalkCell::Free;
	};
	const auto route = findWalkingPath(start, {goal, PathAxes::XYZ}, platform);
	check(route.size() == 5 && route.front() == start && route.back() == goal, "Take a walking detour around unsafe ground");
	for (const auto& p : route) check(walkable(p, platform), "No unsafe, obstructed or unloaded cells in a route");
	check(findWalkingPath(start, {{3, 64, 0}, PathAxes::XZ}, platform).empty(), "Do not cross into unloaded cells");
	check(findWalkingPath(start, {{33, 64, 0}, PathAxes::XZ}, platform).empty() &&
	      findWalkingPath(start, {{0, 81, 0}, PathAxes::Y}, platform).empty(), "Reject a target beyond the horizontal or vertical bound");
	check(findWalkingPath(start, {goal, PathAxes::XYZ}, platform, 1).empty(), "Stop at the search budget");
	check(findWalkingPath(start, {start, PathAxes::XYZ}, platform).size() == 1, "Starting at the goal is success without movement");

	bool lowHeadroom = false;
	const WalkProbe stair = [&](const BlockPosition& p) {
		if (p[0] < 0 || p[0] > 1 || p[2] != 0) return WalkCell::Unknown;
		if (p == BlockPosition{0, 66, 0} && lowHeadroom) return WalkCell::Support;
		return p[1] <= 63 + p[0] ? WalkCell::Support : WalkCell::Free;
	};
	const BlockPosition top{1, 65, 0};
	const auto steps = findWalkingPath(start, {{0, 65, 0}, PathAxes::Y}, stair);
	check(steps.size() == 2 && steps.back() == top, "Reach a Y-only goal up a one-block step");
	check(findWalkingPath(top, {start, PathAxes::XZ}, stair).size() == 2, "Take a one-block drop to an XZ goal");
	RouteProgress progress;
	check(advanceWalkingRoute({}, progress, {.5f, 64, .5f}, true, {}, stair).status == RouteStatus::Waiting,
	      "An unplanned route must not steer");
	const auto up = advanceWalkingRoute(steps, progress, {.5f, 64, .5f}, true, {}, stair);
	check(up.status == RouteStatus::Moving && up.jump && near(up.x, .19f), "Follow a planned step with a bounded native movement request");
	MovementInput manual;
	manual.forward = manual.back = true;
	check(advanceWalkingRoute(steps, progress, {.5f, 64, .5f}, true, manual, stair).status == RouteStatus::Manual,
	      "A physical movement key cancels immediately even when opposite keys are held");
	lowHeadroom = true;
	check(findWalkingPath(start, {top, PathAxes::XYZ}, stair).empty() &&
	      advanceWalkingRoute(steps, progress, {.5f, 64, .5f}, true, {}, stair).status == RouteStatus::Changed,
	      "Recheck take-off headroom when a planned block changes");
	lowHeadroom = false;
	check(advanceWalkingRoute(steps, progress, {-2.f, 64, .5f}, false, {}, stair).status == RouteStatus::Blocked,
	      "Do not chase the route after a large displacement");
	for (int i = 0; i < 50; ++i) advanceWalkingRoute(steps, progress, {.5f, 64, .5f}, true, {}, stair);
	check(advanceWalkingRoute(steps, progress, {.5f, 64, .5f}, true, {}, stair).status == RouteStatus::Blocked,
	      "Stop after a bounded number of ticks without progress");
	check(advanceWalkingRoute(steps, progress, {1.5f, 65, .5f}, true, {}, stair).status == RouteStatus::Arrived,
	      "Finish when the player actually reaches the last waypoint");
}

}  // namespace

int main() {
	motionTests();
	pathTests();
}
