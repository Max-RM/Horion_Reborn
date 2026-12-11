#pragma once

#include "WorldTools.h"

namespace BuildHelper::Win32 {

enum class MoveModule : unsigned {
	AirFreeze, AirGlide, AutoSneak, AutoSprint, CubeSlide, FallGuard, FollowPath, HopAssist, Hover, InvMove,
	JumpBoost, JumpHeight, QuickClimb, SlowFall, Spectator, SpeedKeep, SprintPlus, Step, Thrust, VelocityTune,
	VoidGuard, WallClimb, WaterWalk, WebPass, Count
};
constexpr auto moveCount = static_cast<unsigned>(MoveModule::Count);
constexpr std::uint32_t moveBit(MoveModule id) { return std::uint32_t(1) << static_cast<unsigned>(id); }
constexpr std::uint32_t allMoveModules = (std::uint32_t(1) << moveCount) - 1;

struct MoveEntry { std::string_view name, help; };
inline constexpr std::array<MoveEntry, moveCount> moveEntries{{
	{"AirFreeze", "Hold still while airborne"},
	{"AirGlide", "Glide and steer while airborne"},
	{"AutoSneak", "Crouch visibly without holding Shift"},
	{"AutoSprint", "Automatically sprint while moving"},
	{"CubeSlide", "Slide with the movement keys while airborne"},
	{"FallGuard", "Remove fall damage for the host of this local world"},
	{"FollowPath", "Find a short walking route with .path xyz, xz or y"},
	{"HopAssist", "Hop repeatedly while moving"},
	{"Hover", "Hold altitude; Space ascends and Shift descends"},
	{"InvMove", "Hold Alt to move in an inventory, crafting table or chest"},
	{"JumpBoost", "Jump again in the air by pressing Space"},
	{"JumpHeight", "Adjust the height of a native ground jump"},
	{"QuickClimb", "Climb ladders faster"},
	{"SlowFall", "Adjust descent speed; Space and Shift fine-tune it"},
	{"Spectator", "Move through loaded blocks in local Creative"},
	{"SpeedKeep", "Keep moving while using an item"},
	{"SprintPlus", "Adjust ground movement speed"},
	{"Step", "Change the height of vanilla automatic steps"},
	{"Thrust", "Hold F to thrust in the direction of your view"},
	{"VelocityTune", "Scale the horizontal and vertical parts of knockback"},
	{"VoidGuard", "Return to the last safe footing before falling into the void"},
	{"WallClimb", "Climb a solid wall by moving toward it"},
	{"WaterWalk", "Stay on the liquid surface; crouch to dive"},
	{"WebPass", "Ignore the cobweb movement slowdown"},
}};

struct MovementSettings {
	std::array<bool, moveCount> modules{};
	bool sprintAllDirections = false, legacyJump = false, avoidOvershooting = true;
	float slideSpeed = 1.f, hopSpeed = .3f, jumpHeight = 1.f, fallSpeed = -.01f;
	float sprintSpeed = 1.f, stepHeight = 1.f, thrustSpeed = 1.f, climbSpeed = .6f;
	float knockbackLinear = 0.f, knockbackHeight = 0.f;
	int voidDistance = 5;
	bool& operator[](MoveModule id) { return modules[static_cast<unsigned>(id)]; }
	bool operator[](MoveModule id) const { return modules[static_cast<unsigned>(id)]; }
	std::uint32_t mask() const;
};

struct MovementInput {
	bool forward = false, back = false, left = false, right = false;
	bool jump = false, sneak = false, thrust = false, sprint = false;
	bool directionHeld() const { return forward != back || left != right; }
	bool manualMovement() const { return forward || back || left || right || jump || sneak || thrust; }
};

struct MovementFrame {
	Position velocity{};
	float yaw = 0.f, pitch = 0.f;
	bool playing = false, inventory = false, grounded = false, liquid = false, usingItem = false, sneaking = false;
	bool wall = false;
	float ledge = 0.f; // Distance from the feet to the top of the wall (zero if unknown).
};

struct MovementMemory { bool previousJump = false, wasGrounded = true; unsigned airJumpCooldown = 0; };
struct MovementDecision { Position velocity; bool changed = false, groundJump = false; };

Position movementDirection(const MovementInput& input, float yaw);
Position thrustDirection(float yaw, float pitch);
Position scaledKnockback(Position previous, Position native, float linear, float height);
MovementDecision movementDecision(const MovementSettings& settings, std::uint32_t available, const MovementInput& input,
	                              const MovementFrame& frame, MovementMemory& memory);

enum class WalkCell : std::uint8_t { Unknown, Free, Support, Unsafe };
using WalkProbe = std::function<WalkCell(const BlockPosition&)>;
enum class PathAxes : std::uint8_t { Y, XZ, XYZ };
struct PathGoal { BlockPosition block; PathAxes axes; };

inline constexpr int pathHorizontalLimit = 32, pathVerticalLimit = 16;
bool walkable(const BlockPosition& feet, const WalkProbe& probe);
std::vector<BlockPosition> findWalkingPath(const BlockPosition& start, const PathGoal& goal, const WalkProbe& probe,
	                                      unsigned searchBudget = 700);

enum class RouteStatus { Moving, Waiting, Arrived, Manual, Changed, Blocked };
struct RouteProgress { std::size_t next = 1; unsigned stalled = 0; float bestDistance = 99.f; };
struct RouteStep { RouteStatus status; float x = 0.f, z = 0.f; bool jump = false; };
RouteStep advanceWalkingRoute(const std::vector<BlockPosition>& route, RouteProgress& progress, Position feet, bool grounded,
                              const MovementInput& input, const WalkProbe& probe);

}  // namespace BuildHelper::Win32
