#include "../Source/Win32/ClickGui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

using namespace BuildHelper::Win32;

namespace {

struct Text {
	float center, y, width, size, opacity;
	std::string label;
};

struct TestCanvas final : MenuCanvas {
	std::vector<Text> labels;
	std::vector<MenuRect> marks;
	void rectangle(MenuRect rect, MenuColor) override { marks.push_back(rect); }
	void text(float x, float y, float size, MenuColor color, std::string_view label) override {
		const auto width = textWidth(label, size);
		labels.push_back({x + width / 2.f, y, width, size, color.a, std::string(label)});
	}
	float textWidth(std::string_view label, float size) override { return label.size() * 6.f * size; }
	const Text* find(std::string_view label) const {
		const auto it = std::find_if(labels.begin(), labels.end(), [label](const auto& text) { return text.label == label; });
		return it == labels.end() ? nullptr : &*it;
	}
};

void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}

}  // namespace

int main() {
	CompassSettings settings;
	TestCanvas empty;
	check(!drawCompass(empty, settings, 480.f, 252.f, 0.f) && empty.labels.empty() && empty.marks.empty(),
	      "Don't draw until Compass is enabled");
	settings.enabled = true;
	for (const auto& [yaw, axis] : {std::pair<float, std::string_view>{0.f, "Z+"}, {90.f, "X-"}, {-90.f, "X+"}, {180.f, "Z-"}}) {
		TestCanvas canvas;
		check(drawCompass(canvas, settings, 480.f, 252.f, yaw), "Draw the compass for a valid local yaw");
		const auto* label = canvas.find(axis);
		check(label && label->center == 240.f && label->y < 44.f && label->opacity == settings.opacity,
		      "Put the axis faced by the player at the top center");
	}

	settings.range = 135;
	TestCanvas facingSouth;
	drawCompass(facingSouth, settings, 480.f, 252.f, 0.f);
	const auto* east = facingSouth.find("X+");
	const auto* west = facingSouth.find("X-");
	check(east && west && east->center < 240.f && west->center > 240.f, "Keep left and right correct while looking south");
	TestCanvas turned;
	drawCompass(turned, settings, 480.f, 252.f, .5f);
	const auto* south = turned.find("Z+");
	check(south && south->center == 239.5f, "Scroll continuously for fractional yaw changes");

	settings.range = 180;
	TestCanvas north1, north2;
	drawCompass(north1, settings, 480.f, 252.f, 179.75f);
	drawCompass(north2, settings, 480.f, 252.f, -180.25f);
	const auto* a = north1.find("Z-");
	const auto* b = north2.find("Z-");
	const auto* zero = north1.find("0");
	check(a && b && a->center == b->center && zero && zero->center == 240.f, "Wrap the north label and the center degrees at 360");
	check(std::count_if(north1.labels.begin(), north1.labels.end(), [](const Text& label) { return label.label == "Z-"; }) == 1,
	      "Avoid duplicate bearings at the edge of the widest strip");

	TestCanvas narrow;
	drawCompass(narrow, settings, 96.f, 120.f, 0.f);
	check(narrow.find("Z+") && !narrow.find("X+Z+"), "Keep the main axes legible in a narrow viewport");
	for (const auto& label : narrow.labels)
		check(label.center - label.width / 2.f >= 0.f && label.center + label.width / 2.f <= 96.f &&
		      label.y >= 0.f && label.y + label.size * 10.f <= 120.f, "Fit all compass text on screen");
	for (const auto& mark : narrow.marks)
		check(mark.x >= 0.f && mark.x + mark.w <= 96.f && mark.y >= 0.f && mark.y + mark.h <= 120.f,
		      "Fit all compass marks on screen");
	settings.useXZ = false;
	TestCanvas cardinal;
	drawCompass(cardinal, settings, 480.f, 252.f, 0.f);
	check(cardinal.find("S") && !cardinal.find("Z+"), "Allow cardinal letters instead of X/Z labels");

	check(!drawCompass(empty, settings, 480.f, 252.f, std::numeric_limits<float>::quiet_NaN()) &&
	      !drawCompass(empty, settings, 480.f, 40.f, 0.f) && empty.labels.empty() && empty.marks.empty(),
	      "Ignore an invalid yaw or viewport that cannot fit the compass");
}
