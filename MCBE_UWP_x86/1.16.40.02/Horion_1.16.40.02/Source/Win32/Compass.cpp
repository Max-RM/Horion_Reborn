#include "Compass.h"

#include "ClickGui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace BuildHelper::Win32 {
namespace {

constexpr float numberSize = .75f;
constexpr float tickTop = 15.f;
constexpr float directionY = 34.f;
constexpr std::string_view axes[] = {"Z-", "X+Z-", "X+", "X+Z+", "Z+", "X-Z+", "X-", "X-Z-"};
constexpr std::string_view cardinals[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};

void centeredText(MenuCanvas& canvas, float x, float y, float size, float opacity, float width, std::string_view label) {
	const auto span = canvas.textWidth(label, size);
	const auto left = x - span / 2.f;
	if (left >= 0.f && left + span <= width)
		canvas.text(left, y, size, {1.f, 1.f, 1.f, opacity}, label);
}

void headingNumber(MenuCanvas& canvas, float x, float y, float opacity, float width, int bearing) {
	char label[8]{};
	std::snprintf(label, sizeof(label), "%d", bearing);
	centeredText(canvas, x, y, numberSize, opacity, width, label);
}

}  // namespace

bool drawCompass(MenuCanvas& canvas, const CompassSettings& settings, float width, float height, float yaw) {
	if (!settings.enabled || !std::isfinite(yaw) || !std::isfinite(settings.opacity) ||
	    !std::isfinite(width) || !std::isfinite(height) || width < 32.f || height < directionY + 10.f)
		return false;

	// Minecraft's yaw of zero faces +Z. Put north (-Z) at compass bearing 0.
	double heading = std::fmod(double(yaw), 360.0) + 180.0;
	if (heading < 0.0) heading += 360.0;
	else if (heading >= 360.0) heading -= 360.0;
	const auto range = float(std::clamp(settings.range, CompassSettings::minRange, CompassSettings::maxRange));
	const auto opacity = std::clamp(settings.opacity, CompassSettings::minOpacity, CompassSettings::maxOpacity);
	const float center = width / 2.f;
	const float step = std::min(1.f, (center - 8.f) / range);
	const float numberSpacing = canvas.textWidth("000", numberSize) + 2.f;
	const int numberStep = 15.f * step >= numberSpacing ? 15 : 30.f * step >= numberSpacing ? 30 : 0;
	const bool diagonals = 45.f * step >= canvas.textWidth(settings.useXZ ? "X+Z+" : "NW", 1.f) + 2.f;

	const int firstTick = int(std::ceil((heading - range) / 5.0)) * 5;
	for (int tick = firstTick; tick < heading + range; tick += 5) {
		const int bearing = (tick + 360) % 360;
		const auto angle = float(tick - heading);
		const float edgeFade = std::clamp((range - std::abs(angle)) / (.25f * range), 0.f, 1.f);
		if (edgeFade == 0.f)
			continue;
		const float offset = step * angle;
		const float x = center + offset;
		const float tickAlpha = opacity * edgeFade * std::clamp((std::abs(offset) - 4.f) / 6.f, 0.f, 1.f);
		if (tickAlpha > 0.f) {
			const bool major = bearing % 15 == 0;
			const float tickWidth = major ? 1.f : .5f;
			canvas.rectangle({x - tickWidth / 2.f, tickTop + (major ? 0.f : 1.f), tickWidth, major ? 5.f : 3.f},
			                 {1.f, 1.f, 1.f, tickAlpha});
			if (numberStep && bearing % numberStep == 0 && std::abs(offset) >= numberSpacing)
				headingNumber(canvas, x, 20.f, tickAlpha, width, bearing);
		}
		if (bearing % (diagonals ? 45 : 90) == 0)
			centeredText(canvas, x, directionY, 1.f, opacity * edgeFade, width,
			             (settings.useXZ ? axes : cardinals)[bearing / 45]);
	}

	canvas.rectangle({center - .5f, tickTop, 1.f, 10.f}, {1.f, 1.f, 1.f, opacity});
	headingNumber(canvas, center, 25.f, opacity, width, int(std::lround(heading)) % 360);
	return true;
}

}  // namespace BuildHelper::Win32
