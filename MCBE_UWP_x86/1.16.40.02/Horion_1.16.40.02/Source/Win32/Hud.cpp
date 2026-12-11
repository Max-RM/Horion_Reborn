#include "Hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace BuildHelper::Win32 {
namespace {

constexpr MenuColor panel{13 / 255.f, 29 / 255.f, 48 / 255.f, .92f};
constexpr MenuColor highlight{.11f, .42f, .78f, .9f};
constexpr MenuColor white{1, 1, 1};
constexpr MenuColor muted{.78f, .78f, .78f};

struct Entry {
	std::string_view name, key;
	unsigned category;
	bool* flag;
	HudToggle toggle;
	bool enabled;
};

std::vector<Entry> entries(Construction& t, ClickGuiFeatures f) {
	std::vector<Entry> rows;
	rows.reserve(28 + (f.movement ? moveCount : 0) + (f.player ? playerModuleCount : 0));
	const auto add = [&](std::string_view name, unsigned group, bool& enabled, std::string_view key = {}) {
		rows.push_back({name, key, group, &enabled, HudToggle::Normal, enabled});
	};
	const auto action = [&](std::string_view name, unsigned group, HudToggle method, bool enabled, std::string_view key = {}) {
		rows.push_back({name, key, group, nullptr, method, enabled});
	};
	auto& v = t.visual;
	if (f.menuSettings) action("ClickGUI", 0, HudToggle::OpenMenu, false, "Insert");
	add("Compass", 0, t.compass.enabled);
	if (f.fullBright) add("FullBright", 0, t.localView.fullBright);
	if (f.sky) {
		action("NightMode", 0, HudToggle::Night, t.localView.sky == SkyMode::Night);
		action("RainbowSky", 0, HudToggle::Rainbow, t.localView.sky == SkyMode::Rainbow);
	}
	if (f.zoom) add("Zoom", 0, t.localView.zoom, "C");
	if (f.actors && f.projection) {
		add("EntityOutline", 0, v.entityOutline); add("NamePlates", 0, v.namePlates); add("PathLine", 0, v.pathLine);
	}
	if (f.actors) add("Minimap", 0, v.minimap);
	if (f.terrainVisuals && f.projection) { add("ChestOutline", 0, v.chestOutline); add("OreHighlight", 0, v.oreHighlight); }
	if (f.projection) add("Waypoints", 0, v.waypoints);
	if (f.dayTime) add("TimeChanger", 0, v.timeChanger);
	if (f.freelook) add("Freelook", 0, v.freelook);
	if (f.shakeControl) add("ShakeControl", 0, v.shakeControl);
	if (f.buildReach) add("Build Reach", 1, t.localView.buildReach);
	if (f.nbt) add("Nbt", 1, t.nbt.inspectMob);
	if (f.giveBlockItem) add("NbtReadFix", 1, t.nbt.fullItemRead);
	for (unsigned i = 0; i < playerModuleCount; ++i) {
		const auto id = static_cast<PlayerModule>(i);
		if (f.player & playerBit(id)) add(playerEntries[i].name, 1, t.playerTools[id]);
	}
	if (f.worldTools) {
		action("AutoBuilder", 2, HudToggle::Builder, t.builder.enabled);
		action("AutoCords", 2, HudToggle::Cords, t.cords.enabled);
	}
	if (f.autoBridge) add("AutoBridge", 2, t.worldTools.bridge);
	if (f.autoPillar) add("AutoPillar", 2, t.worldTools.pillar);
	if (f.areaBreak) add("AreaBreak", 2, t.worldTools.area);
	if (f.fastBreak) add("FastBreak", 2, t.worldTools.fastBreak);
	if (f.timeScale) add("TimeScale", 3, t.localView.timeScale);
	for (unsigned i = 0; i < moveCount; ++i) {
		const auto id = static_cast<MoveModule>(i);
		if (f.movement & moveBit(id))
			add(moveEntries[i].name, movementCategory, t.movement[id], id == MoveModule::Thrust ? "F" : "");
	}
	return rows;
}

void activate(Construction& t, Entry& e, HudResult& result) {
	switch (e.toggle) {
	case HudToggle::Normal: *e.flag = !*e.flag; break;
	case HudToggle::OpenMenu: result.toggleMenu = true; return;
	case HudToggle::Builder: t.setBuilderEnabled(!t.builder.enabled); break;
	case HudToggle::Cords: t.setCordsEnabled(!t.cords.enabled); break;
	case HudToggle::Night: t.localView.sky = e.enabled ? SkyMode::Vanilla : SkyMode::Night; break;
	case HudToggle::Rainbow: t.localView.sky = e.enabled ? SkyMode::Vanilla : SkyMode::Rainbow; break;
	}
	result.changed = true;
}

void tile(MenuCanvas& c, MenuRect r, float scale, std::string_view text, bool selected = false, MenuColor color = muted) {
	c.rectangle(r, selected ? highlight : panel);
	if (!text.empty()) c.text(r.x + 2, r.y + 1, scale, color, text);
}

}  // namespace

HudResult HudWidget::draw(MenuCanvas& canvas, Construction& tools, ClickGuiFeatures features, const HudSample& s,
	                     const HudNav* keys, std::size_t count, std::string_view click) {
	HudResult result;
	const auto& h = tools.hud;
	if (!h.enabled || (!s.playing && !h.alwaysShow && !(h.clickToggle && h.arrayList))) return result;
	auto menu = (h.tabGui || h.arrayList) ? entries(tools, features) : std::vector<Entry>{};
	const auto categoryCount = static_cast<unsigned>(features.movement ? toolCategories.size() : movementCategory);
	if (category >= categoryCount) { category = 0; expanded = false; }
	const auto subset = [&] {
		std::vector<Entry*> group;
		for (auto& e : menu) if (e.category == category) group.push_back(&e);
		return group;
	};
	if (h.clickToggle && !s.playing && h.arrayList && !click.empty()) {
		for (auto& e : menu) if (e.name == click && e.enabled) { activate(tools, e, result); break; }
	}
	if (h.tabGui && s.playing) {
		for (std::size_t i = 0; i < count; ++i) {
			const auto group = subset();
			if (expanded && group.empty()) expanded = false;
			if (keys[i] == HudNav::Left) expanded = false;
			if (keys[i] == HudNav::Right && !group.empty()) {
				if (expanded) activate(tools, *group[std::min<std::size_t>(module, group.size() - 1)], result);
				else { expanded = true; module = 0; }
			} else if (keys[i] == HudNav::Up || keys[i] == HudNav::Down) {
				const auto n = expanded ? static_cast<unsigned>(group.size()) : categoryCount;
				auto& selection = expanded ? module : category;
				selection = (selection + (keys[i] == HudNav::Up ? n - 1 : 1)) % n;
			}
		}
	}
	if (result.changed) menu = entries(tools, features);
	const float scale = std::clamp(h.scale, .5f, 1.5f), row = 10.f * scale + 1.f;
	float infoY = 5.f * scale;
	if (h.tabGui && (s.playing || h.alwaysShow)) {
		const float width = std::max(48.f, canvas.textWidth("Movement", scale) + 7);
		for (unsigned g = 0; g < categoryCount; ++g) tile(canvas, {3, infoY + g * row, width, row}, scale, toolCategories[g], g == category);
		const auto group = subset();
		if (expanded && !group.empty()) {
			module = std::min<unsigned>(module, static_cast<unsigned>(group.size() - 1));
			float listWidth = width;
			for (const auto* entry : group) listWidth = std::max(listWidth, canvas.textWidth(entry->name, scale) + 7);
			const unsigned visible = static_cast<unsigned>(std::max(1.f, std::floor((s.height - infoY - 2) / row)));
			const unsigned first = module >= visible ? module - visible + 1 : 0;
			for (unsigned i = first; i < group.size() && i - first < visible; ++i)
				tile(canvas, {4 + width, infoY + (i - first) * row, listWidth, row}, scale, group[i]->name, i == module,
				     group[i]->enabled ? white : muted);
		}
		infoY += categoryCount * row + 2;
		result.drawn = true;
	}
	const float width = canvas.textWidth("Movement", scale) + 7;
	const auto info = [&](std::string_view value) {
		tile(canvas, {2.5f, infoY, std::max(width, canvas.textWidth(value, scale) + 4), row}, scale, value);
		infoY += row; result.drawn = true;
	};
	if (s.playing || h.alwaysShow) {
		char line[64];
		if (h.fps) { std::snprintf(line, sizeof(line), "FPS: %u", s.fps); info(line); }
		if (h.cps) { std::snprintf(line, sizeof(line), "CPS: %u - %u", s.leftCps, s.rightCps); info(line); }
		if (h.coordinates && std::isfinite(s.position.x) && std::isfinite(s.position.y) && std::isfinite(s.position.z)) {
			const float values[]{s.position.x, s.position.y, s.position.z};
			for (int i = 0; i < 3; ++i) { std::snprintf(line, sizeof(line), "%c: %.0f", "XYZ"[i], std::floor(values[i])); info(line); }
		}
	}
	if (h.armor && s.playing && s.height > 65.f && !s.armor.empty()) {
		const auto label = std::min(s.armor.size(), std::size_t(96));
		const auto text = s.armor.substr(0, label);
		const auto measure = canvas.textWidth(text, .7f * scale) + 5;
		if (measure < s.width - 8) {
			tile(canvas, {(s.width - measure) / 2, s.height - 58, measure, row}, .7f * scale, text);
			result.drawn = true;
		}
	}
	if (h.keystrokes && s.playing && s.height > 85 && s.width > 90) {
		constexpr std::string_view labels[]{"W", "A", "S", "D", "Space"};
		constexpr float x[]{22, 4, 22, 40, 4}, y[]{-60, -42, -42, -42, -24};
		for (std::size_t i = 0; i < s.keys.size(); ++i)
			tile(canvas, {x[i] * scale, s.height + y[i] * scale, (i == 4 ? 52.f : 16.f) * scale, 16.f * scale},
			     .8f * scale, labels[i], s.keys[i]);
		result.drawn = true;
	}
	if (h.watermark && (s.playing || h.alwaysShow)) {
		constexpr std::string_view mark = "BuildHelper x86";
		const float w = canvas.textWidth(mark, scale) + 7;
		tile(canvas, {s.width - w - 4, s.height - row - 4, w, row}, scale, mark, false, white);
		result.drawn = true;
	}
	if (h.arrayList) {
		struct Label { std::string text; float width; std::string_view name; };
		std::vector<Label> labels;
		for (const auto& e : menu) if (e.enabled) {
			std::string text(e.name);
			if (h.keybinds && !e.key.empty()) text += " [" + std::string(e.key) + ']';
			const auto w = canvas.textWidth(text, scale) + 6;
			labels.push_back({std::move(text), w, e.name});
		}
		std::sort(labels.begin(), labels.end(), [](const Label& a, const Label& b) {
			return a.width == b.width ? a.text < b.text : a.width > b.width;
		});
		float y = 2.f;
		for (const auto& e : labels) {
			if (y + row >= s.height - (h.watermark ? row + 6 : 2.f)) break;
			const MenuRect r{s.width - e.width - 2, y, e.width, row};
			tile(canvas, r, scale, e.text, false, white);
			canvas.rectangle({r.x, y, 1, row}, highlight);
			if (h.clickToggle && !s.playing) result.hits.push_back({r, e.name});
			y += row; result.drawn = true;
		}
	}
	return result;
}

void RecentPresses::record(std::uint64_t ticks) {
	times[next] = ticks;
	next = (next + 1) % times.size();
	used = std::min(used + 1, times.size());
}

unsigned RecentPresses::count(std::uint64_t ticks) const {
	unsigned total = 0;
	for (std::size_t i = 0; i < used; ++i) if (ticks >= times[i] && ticks - times[i] < 1000) ++total;
	return total;
}

}  // namespace BuildHelper::Win32
