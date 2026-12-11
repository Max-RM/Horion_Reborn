#pragma once

#include "ClickGui.h"

namespace Horion::Win32 {

enum class HudNav : std::uint8_t { Up, Down, Left, Right };
enum class HudToggle : std::uint8_t { Normal, OpenMenu, Builder, Cords, Night, Rainbow };

struct HudSample {
	float width, height;
	bool playing;
	Position position;
	unsigned fps = 0, leftCps = 0, rightCps = 0;
	std::array<bool, 5> keys{};
	std::string_view armor;
};

struct HudHit { MenuRect rect; std::string_view module; };
struct HudResult {
	bool drawn = false, toggleMenu = false, changed = false;
	std::vector<HudHit> hits;
};

std::string bindModule(Construction& tools, ClickGuiFeatures features, std::string_view input, bool clear);
HudResult applyModuleKeys(Construction& tools, ClickGuiFeatures features, const MenuKeyPress* keys, std::size_t count);

class HudWidget {
public:
	void reset() { category = 0; module = 0; expanded = false; }
	HudResult draw(MenuCanvas& canvas, Construction& tools, ClickGuiFeatures features, const HudSample& sample,
	               const HudNav* keys, std::size_t count, std::string_view click = {});
private:
	unsigned category = 0, module = 0;
	bool expanded = false;
};

// Fixed-capacity, monotonic wall-clock counter. Mouse callbacks do not allocate.
class RecentPresses {
public:
	void record(std::uint64_t ticks);
	unsigned count(std::uint64_t ticks) const;
private:
	std::array<std::uint64_t, 128> times{};
	std::size_t next = 0, used = 0;
};

}  // namespace Horion::Win32
