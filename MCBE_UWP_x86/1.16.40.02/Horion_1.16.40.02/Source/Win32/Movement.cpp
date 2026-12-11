#include "Movement.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>

namespace BuildHelper::Win32 {
namespace {

constexpr float rad = .01745329252f;
float bounded(float value, float low, float high, float fallback) {
	return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}
bool finite(Position p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }

bool walkTransition(const BlockPosition& from, const BlockPosition& to, const WalkProbe& probe) {
	if (!walkable(to, probe)) return false;
	// Check the head clearance at take-off or at the top of the drop as well.
	return to[1] > from[1] ? probe({from[0], from[1] + 2, from[2]}) == WalkCell::Free :
	       to[1] < from[1] ? probe({to[0], from[1] + 1, to[2]}) == WalkCell::Free : true;
}

}  // namespace

std::uint32_t MovementSettings::mask() const {
	std::uint32_t result = 0;
	for (unsigned i = 0; i < moveCount; ++i)
		if (modules[i]) result |= std::uint32_t(1) << i;
	return result;
}

Position movementDirection(const MovementInput& in, float yaw) {
	const auto z = float(int(in.forward) - int(in.back)), x = float(int(in.right) - int(in.left));
	if ((!z && !x) || !std::isfinite(yaw)) return {};
	const auto sin = std::sin(yaw * rad), cos = std::cos(yaw * rad), scale = 1.f / std::hypot(x, z);
	return {(-sin * z - cos * x) * scale, 0, (cos * z - sin * x) * scale};
}

Position thrustDirection(float yaw, float pitch) {
	if (!std::isfinite(yaw) || !std::isfinite(pitch)) return {};
	const auto p = std::clamp(pitch, -90.f, 90.f) * rad;
	return {-std::sin(yaw * rad) * std::cos(p), -std::sin(p), std::cos(yaw * rad) * std::cos(p)};
}

Position scaledKnockback(Position previous, Position native, float linear, float height) {
	if (!finite(previous) || !finite(native)) return native;
	linear = bounded(linear, 0.f, 1.f, 1.f);
	height = bounded(height, 0.f, 1.f, 1.f);
	return {previous.x + (native.x - previous.x) * linear, previous.y + (native.y - previous.y) * height,
	        previous.z + (native.z - previous.z) * linear};
}

MovementDecision movementDecision(const MovementSettings& s, std::uint32_t available, const MovementInput& in,
	                              const MovementFrame& f, MovementMemory& m) {
	MovementDecision out{f.velocity};
	const auto active = [&](MoveModule id) { return (available & moveBit(id)) && s[id]; };
	const bool pressed = in.jump && !m.previousJump;
	const bool alreadyAirborne = !f.grounded && !m.wasGrounded;
	m.previousJump = in.jump;
	m.wasGrounded = f.grounded;
	if (m.airJumpCooldown) --m.airJumpCooldown;
	if (!finite(f.velocity) || (!f.playing && !(f.inventory && active(MoveModule::InvMove)))) return out;
	const auto dir = movementDirection(in, f.yaw);
	const bool walking = dir.x != 0.f || dir.z != 0.f;
	const auto horizontal = [&](float speed) { out.velocity.x = dir.x * speed; out.velocity.z = dir.z * speed; };
	const auto raise = [&](float velocity) { out.velocity.y = std::max(out.velocity.y, velocity); };
	if (!f.playing) {
		if (walking) horizontal(.125f);
		out.groundJump = pressed && f.grounded && !f.liquid;
	} else if (active(MoveModule::Thrust) && in.thrust && !f.liquid) {
		if (std::isfinite(f.yaw) && std::isfinite(f.pitch)) {
			const auto heading = thrustDirection(f.yaw, f.pitch);
			const auto power = bounded(s.thrustSpeed, .2f, 3.f, 1.f);
			out.velocity = {heading.x * power, heading.y * power, heading.z * power};
		}
	} else {
		const bool flying = !f.liquid && active(MoveModule::Hover);
		const bool frozen = !f.grounded && !f.liquid && active(MoveModule::AirFreeze);
		const bool sliding = !f.grounded && !f.liquid && walking && active(MoveModule::CubeSlide);
		const bool gliding = !f.grounded && !f.liquid && active(MoveModule::AirGlide);
		if (frozen) {
			out.velocity = {};
		} else if (flying) {
			horizontal(.22f);
			out.velocity.y = float(int(in.jump) - int(in.sneak)) * .26f;
		} else if (sliding) {
			horizontal(.30f * bounded(s.slideSpeed, 1.f, 3.f, 1.f));
			out.velocity.y = std::max(out.velocity.y, -.023f);
		} else if (gliding) {
			if (walking) horizontal(.2f);
			out.velocity.y = std::max(out.velocity.y, in.sneak ? -.22f : -.058f);
		} else if (!f.grounded && !f.liquid && active(MoveModule::SlowFall) && out.velocity.y <= 0.f) {
			out.velocity.y = bounded(s.fallSpeed, -2.f, 1.f, -.01f) + (float(int(in.jump) - int(in.sneak)) * .2f);
		}
		if (!frozen && !flying && !f.liquid && !in.sneak && !f.sneaking) {
			if (active(MoveModule::JumpBoost) && alreadyAirborne && !m.airJumpCooldown && (pressed || (s.legacyJump && in.jump))) {
				raise(active(MoveModule::JumpHeight) ? bounded(s.jumpHeight, .5f, 5.f, 1.f) : .42f);
				m.airJumpCooldown = 7;
			}
			if (walking && !sliding && !gliding && active(MoveModule::HopAssist)) {
				horizontal(bounded(s.hopSpeed, .1f, .8f, .3f));
				out.groundJump = f.grounded;
			} else if (walking && f.grounded && active(MoveModule::SprintPlus)) {
				horizontal(.133f * bounded(s.sprintSpeed, .1f, 3.f, 1.f));
			} else if (walking && f.grounded && f.usingItem && active(MoveModule::SpeedKeep) &&
			           std::hypot(out.velocity.x, out.velocity.z) < .10f) {
				horizontal(.10f);
			}
			if (walking && f.wall && active(MoveModule::WallClimb)) {
				const float cap = bounded(s.climbSpeed, .1f, 1.f, .6f);
				raise(s.avoidOvershooting && f.ledge > 0.f ? std::min(cap, std::max(.05f, f.ledge * .30f)) : cap);
			}
		}
		if (active(MoveModule::WaterWalk) && f.liquid && !in.sneak && !f.sneaking)
			raise(.095f);
	}
	out.changed = out.velocity.x != f.velocity.x || out.velocity.y != f.velocity.y || out.velocity.z != f.velocity.z;
	return out;
}

bool walkable(const BlockPosition& p, const WalkProbe& probe) {
	return validWorldCell(p) && p[1] > 0 && p[1] < 255 &&
	       probe({p[0], p[1] - 1, p[2]}) == WalkCell::Support && probe(p) == WalkCell::Free &&
	       probe({p[0], p[1] + 1, p[2]}) == WalkCell::Free;
}

std::vector<BlockPosition> findWalkingPath(const BlockPosition& start, const PathGoal& goal, const WalkProbe& probe, unsigned budget) {
	if (!walkable(start, probe) || !validWorldCell(goal.block) || budget == 0) return {};
	const auto heuristic = [&](const BlockPosition& p) {
		const int dy = std::abs(goal.block[1] - p[1]);
		const int horizontal = std::abs(goal.block[0] - p[0]) + std::abs(goal.block[2] - p[2]);
		return goal.axes == PathAxes::Y ? dy : goal.axes == PathAxes::XZ ? horizontal : std::max(dy, horizontal);
	};
	if ((goal.axes != PathAxes::Y && (std::abs(goal.block[0] - start[0]) > pathHorizontalLimit ||
	    std::abs(goal.block[2] - start[2]) > pathHorizontalLimit)) ||
	    (goal.axes != PathAxes::XZ && std::abs(goal.block[1] - start[1]) > pathVerticalLimit)) return {};
	struct Visit { int cost; BlockPosition previous; };
	struct Candidate { int priority, cost; BlockPosition p; };
	const auto latest = [](const Candidate& a, const Candidate& b) {
		return a.priority == b.priority ? a.cost < b.cost : a.priority > b.priority;
	};
	std::map<BlockPosition, Visit> known;
	std::priority_queue<Candidate, std::vector<Candidate>, decltype(latest)> queue(latest);
	known.emplace(start, Visit{0, start});
	queue.push({heuristic(start), 0, start});
	constexpr BlockPosition neighbors[]{{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
	budget = std::min(budget, 1500u);
	for (unsigned examined = 0; examined < budget && !queue.empty(); ++examined) {
		const auto current = queue.top(); queue.pop();
		if (known.at(current.p).cost != current.cost) continue;
		if (heuristic(current.p) == 0) {
			std::vector<BlockPosition> path{current.p};
			while (path.back() != start) path.push_back(known.at(path.back()).previous);
			std::reverse(path.begin(), path.end());
			return path;
		}
		for (const auto& direction : neighbors) {
			for (const int dy : {0, 1, -1}) {
				const auto& p = current.p;
				const BlockPosition next{p[0] + direction[0], p[1] + dy, p[2] + direction[2]};
				if (std::abs(next[0] - start[0]) > pathHorizontalLimit || std::abs(next[2] - start[2]) > pathHorizontalLimit ||
				    std::abs(next[1] - start[1]) > pathVerticalLimit)
					continue;
				const int cost = current.cost + 1 + (dy != 0);
				const auto exists = known.find(next);
				if (exists != known.end() && exists->second.cost <= cost) continue;
				if (!walkTransition(p, next, probe)) continue;
				known.insert_or_assign(next, Visit{cost, p});
				queue.push({cost + heuristic(next), cost, next});
			}
		}
	}
	return {};
}

RouteStep advanceWalkingRoute(const std::vector<BlockPosition>& route, RouteProgress& progress, Position feet, bool grounded,
                              const MovementInput& input, const WalkProbe& probe) {
	if (input.manualMovement()) return {RouteStatus::Manual};
	if (route.empty()) return {RouteStatus::Waiting};
	if (!finite(feet)) return {RouteStatus::Blocked};
	while (progress.next < route.size()) {
		const auto& target = route[progress.next];
		if (!walkTransition(route[progress.next - 1], target, probe)) return {RouteStatus::Changed};
		const float dx = target[0] + .5f - feet.x, dz = target[2] + .5f - feet.z, dy = target[1] - feet.y;
		const auto range = std::hypot(dx, dz);
		if (range < .16f && std::abs(dy) < .3f && grounded) {
			progress = {progress.next + 1};
			continue;
		}
		// A fall, teleport or a large knockback must not turn a walking route into a straight-line chase.
		if (range > 2.f || std::abs(dy) > 3.f) return {RouteStatus::Blocked};
		const auto distance = range + std::abs(dy) * .25f;
		if (distance < progress.bestDistance - .025f) { progress.bestDistance = distance; progress.stalled = 0; }
		else if (++progress.stalled > 50) return {RouteStatus::Blocked};
		const float scale = range > .19f ? .19f / range : 1.f;
		return {RouteStatus::Moving, dx * scale, dz * scale, dy > .5f && grounded};
	}
	return {RouteStatus::Arrived};
}

}  // namespace BuildHelper::Win32
