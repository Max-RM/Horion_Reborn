#pragma once

#include <vector>

namespace Horion::Win32 {

class MenuCanvas;
struct BuildContext;
struct Waypoint;

struct CompassSettings {
	static constexpr float minOpacity = .1f, maxOpacity = 1.f;
	static constexpr int minRange = 45, maxRange = 180;
	bool enabled = false;
	float opacity = .5f;
	int range = 90;  // Degrees shown on each side of the current heading.
	bool useXZ = true;
	bool showWaypoints = true;
};

bool drawCompass(MenuCanvas& canvas, const CompassSettings& settings, float width, float height, float yaw,
                 const BuildContext& world, const std::vector<Waypoint>& points);

}  // namespace Horion::Win32
