#pragma once

namespace BuildHelper::Win32 {

class MenuCanvas;

struct CompassSettings {
	static constexpr float minOpacity = .1f, maxOpacity = 1.f;
	static constexpr int minRange = 45, maxRange = 180;
	bool enabled = false;
	float opacity = .5f;
	int range = 90;  // Degrees shown on each side of the current heading.
	bool useXZ = true;
};

bool drawCompass(MenuCanvas& canvas, const CompassSettings& settings, float width, float height, float yaw);

}  // namespace BuildHelper::Win32
