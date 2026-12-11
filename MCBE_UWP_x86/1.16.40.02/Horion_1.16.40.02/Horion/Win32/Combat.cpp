#include "Combat.h"

#include <algorithm>
#include <cmath>

namespace Horion::Win32 {
namespace {
constexpr float radians = .017453292519943295f;
bool finite(Position p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
}  // namespace

std::uint32_t CombatSettings::mask() const {
	std::uint32_t result = 0;
	for (unsigned i = 0; i < combatCount; ++i)
		if (modules[i]) result |= std::uint32_t(1) << i;
	return result;
}

Position lookDirection(ViewAngles view) {
	const auto pitch = view.pitch * radians, yaw = view.yaw * radians;
	const auto horizontal = std::cos(pitch);
	return {-std::sin(yaw) * horizontal, -std::sin(pitch), std::cos(yaw) * horizontal};
}

std::optional<ViewAngles> anglesTo(Position origin, Position target) {
	if (!finite(origin) || !finite(target)) return std::nullopt;
	const auto x = target.x - origin.x, y = target.y - origin.y, z = target.z - origin.z;
	const auto horizontal = std::hypot(x, z);
	if (horizontal < .001f || !std::isfinite(horizontal)) return std::nullopt;
	return ViewAngles{-std::atan2(y, horizontal) / radians, std::atan2(-x, z) / radians};
}

std::optional<ViewAngles> bowAngle(Position origin, Position target, float speed) {
	const auto angle = anglesTo(origin, target);
	if (!angle || !std::isfinite(speed) || speed <= 0.f) return std::nullopt;
	const auto distance = std::hypot(target.x - origin.x, target.z - origin.z);
	const auto height = target.y - origin.y;
	constexpr float gravity = .05f;
	const auto speed2 = speed * speed;
	const auto discriminant = speed2 * speed2 - gravity * (gravity * distance * distance + 2.f * height * speed2);
	if (discriminant < 0.f || !std::isfinite(discriminant)) return std::nullopt;
	return ViewAngles{-std::atan2(speed2 - std::sqrt(discriminant), gravity * distance) / radians, angle->yaw};
}

ViewAngles stepAim(ViewAngles current, ViewAngles goal, float horizontal, float vertical) {
	const auto dyaw = std::remainder(goal.yaw - current.yaw, 360.f);
	return {std::clamp(current.pitch + std::clamp(goal.pitch - current.pitch, -vertical, vertical), -89.9f, 89.9f),
	        current.yaw + std::clamp(dyaw, -horizontal, horizontal)};
}

std::optional<float> rayHitBox(Position origin, Position direction, Position lower, Position upper, float range) {
	if (!finite(origin) || !finite(direction) || !finite(lower) || !finite(upper) || !std::isfinite(range) || range <= 0.f)
		return std::nullopt;
	const float base[]{origin.x, origin.y, origin.z}, vector[]{direction.x, direction.y, direction.z};
	const float lo[]{lower.x, lower.y, lower.z}, hi[]{upper.x, upper.y, upper.z};
	float near = 0.f, far = range;
	for (unsigned axis = 0; axis < 3; ++axis) {
		if (lo[axis] > hi[axis]) return std::nullopt;
		if (std::abs(vector[axis]) < .00001f) {
			if (base[axis] < lo[axis] || base[axis] > hi[axis]) return std::nullopt;
			continue;
		}
		const auto a = (lo[axis] - base[axis]) / vector[axis], b = (hi[axis] - base[axis]) / vector[axis];
		near = std::max(near, std::min(a, b));
		far = std::min(far, std::max(a, b));
		if (near > far) return std::nullopt;
	}
	return near;
}

std::optional<char> teamColor(std::string_view name) {
	for (std::size_t i = 0; i + 2 < name.size(); i += 3) {
		if (name.substr(i, 2) != "\xC2\xA7") break;
		char code = name[i + 2];
		if (code >= 'A' && code <= 'F') code += 'a' - 'A';
		if ((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f')) return code;
	}
	return std::nullopt;
}

}  // namespace Horion::Win32
