#pragma once

#include "Construction.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace Horion::Win32 {

// A distance of zero is the disabled state passed to the native ray adapter.
inline float localBlockReach(const LocalViewSettings& settings, bool ownsLocalWorld) {
	if (!settings.buildReach || !ownsLocalWorld || !std::isfinite(settings.localReach))
		return 0.f;
	return std::clamp(settings.localReach, LocalViewSettings::minReach, LocalViewSettings::maxReach);
}

inline std::optional<float> readReachDistance(std::string_view text) {
	if (text.empty())
		return std::nullopt;
	float distance = 0.f;
	const auto end = text.data() + text.size();
	const auto parsed = std::from_chars(text.data(), end, distance, std::chars_format::fixed);
	if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(distance) ||
	    distance < LocalViewSettings::minReach || distance > LocalViewSettings::maxReach)
		return std::nullopt;
	return distance;
}

inline float blockCursorLimit(float vanilla, float requested, bool confirmedLocalBlock) {
	return confirmedLocalBlock && std::isfinite(vanilla) && vanilla > 0.f &&
	       std::isfinite(requested) && requested <= LocalViewSettings::maxReach && requested > vanilla ? requested : vanilla;
}

enum class BlockActionKind { UseOn = 0, Destroy = 2 };

inline bool isBlockAction(int kind) {
	return kind == int(BlockActionKind::UseOn) || kind == int(BlockActionKind::Destroy);
}

struct BlockActionActor {
	const void* level = nullptr;
	std::uint64_t id = 0;
	int dimension = 0;
};

inline bool isLocalBlockActor(BlockActionActor host, BlockActionActor actor) {
	return host.level && host.id && host.id != UINT64_MAX && host.level == actor.level && host.id == actor.id &&
	       host.dimension == actor.dimension;
}

inline float blockActionLimit(float vanilla, float requested, bool localActor, int kind) {
	return blockCursorLimit(vanilla, requested, localActor && isBlockAction(kind) && (vanilla == 7.5f || vanilla == 12.5f));
}

inline std::optional<Position> extendBlockRay(Position start, Position vanillaEnd, float distance) {
	if (!std::isfinite(distance) || distance <= 0.f || distance > LocalViewSettings::maxReach)
		return std::nullopt;
	const double x = static_cast<double>(vanillaEnd.x) - start.x;
	const double y = static_cast<double>(vanillaEnd.y) - start.y;
	const double z = static_cast<double>(vanillaEnd.z) - start.z;
	const double lengthSquared = x * x + y * y + z * z;
	if (!std::isfinite(lengthSquared) || lengthSquared < 1e-8 || lengthSquared >= static_cast<double>(distance) * distance)
		return std::nullopt;
	const double scale = distance / std::sqrt(lengthSquared);
	const Position end{static_cast<float>(start.x + x * scale), static_cast<float>(start.y + y * scale),
	                   static_cast<float>(start.z + z * scale)};
	if (!std::isfinite(end.x) || !std::isfinite(end.y) || !std::isfinite(end.z) ||
	    (end.x == vanillaEnd.x && end.y == vanillaEnd.y && end.z == vanillaEnd.z))
		return std::nullopt;
	return end;
}

inline float localFullBrightGamma(float vanilla, bool enabled, bool ownsLocalWorld) {
	// The original FullBright module uses gamma 10. Leave a brighter existing
	// render value alone, and preserve vanilla outside the local world.
	return enabled && ownsLocalWorld && std::isfinite(vanilla) ? std::max(vanilla, 10.f) : vanilla;
}

inline std::array<float, 4> localFogColor(SkyMode mode, std::uint64_t milliseconds) {
	if (mode == SkyMode::Night)
		return {0.f, 0.f, .2f, 1.f};
	// Saturation/value of the original tint, with a real-time color cycle.
	constexpr std::uint64_t period = 12000;
	const auto hue = static_cast<float>(milliseconds % period) * (6.f / period);
	const auto region = static_cast<int>(hue);
	const auto up = .2f + .8f * (hue - region);
	const auto down = 1.f - .8f * (hue - region);
	switch (region) {
	case 0: return {1.f, up, .2f, 1.f};
	case 1: return {down, 1.f, .2f, 1.f};
	case 2: return {.2f, 1.f, up, 1.f};
	case 3: return {.2f, down, 1.f, 1.f};
	case 4: return {up, .2f, 1.f, 1.f};
	default: return {1.f, .2f, down, 1.f};
	}
}

inline float localNightSkylight(float vanilla) {
	return std::isfinite(vanilla) ? std::min(.2f, vanilla) : vanilla;
}

// Inverse of the native camera's Euler convention with roll fixed at zero.
inline std::array<float, 4> levelCameraRotation(float pitch, float yaw) {
	const float sx = std::sin(-pitch / 2), cx = std::cos(pitch / 2);
	const float sy = std::sin(-yaw / 2), cy = std::cos(yaw / 2);
	return {sx * cy, cx * sy, -sx * sy, cx * cy};
}

inline float zoomFov(float vanilla, float factor) {
	if (!std::isfinite(vanilla) || vanilla <= 0.f || vanilla >= 180.f || !std::isfinite(factor) || factor <= 1.f)
		return vanilla;
	constexpr float degreesToHalfRadians = .00872664626f;
	return std::atan(std::tan(vanilla * degreesToHalfRadians) / std::min(factor, LocalViewSettings::maxZoom)) /
	       degreesToHalfRadians;
}

class ZoomTransition {
public:
	float advance(float target, bool smooth, std::uint64_t now) {
		const float seconds = last && now >= last ? static_cast<float>(std::min<std::uint64_t>(now - last, 100)) * .001f : .016f;
		last = now;
		factor = smooth ? factor + (target - factor) * (1.f - std::exp(-14.f * seconds)) : target;
		if (std::abs(factor - target) < .002f)
			factor = target;
		return factor;
	}

private:
	std::uint64_t last = 0;
	float factor = 1.f;
};

inline int localTickRate(const LocalViewSettings& settings, bool ownsLocalWorld) {
	return settings.timeScale && ownsLocalWorld ?
	       std::clamp(settings.ticksPerSecond, LocalViewSettings::minTickRate, LocalViewSettings::maxTickRate) : 0;
}

inline float scaledTickInput(float elapsedTicks, float stockRate, int targetRate) {
	if (!std::isfinite(elapsedTicks) || !std::isfinite(stockRate) || stockRate <= 0.f || stockRate > 1000.f ||
	    targetRate < LocalViewSettings::minTickRate || targetRate > LocalViewSettings::maxTickRate)
		return elapsedTicks;
	return elapsedTicks * (static_cast<float>(targetRate) / stockRate);
}

}  // namespace Horion::Win32
