#include "Visual.h"

#include "GameProfile.h"
#include "LocalView.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace BuildHelper::Win32 {
namespace {

constexpr float rad = .01745329252f;
constexpr MenuColor white{1.f, 1.f, 1.f};

std::string_view word(std::string_view& rest) {
	rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));
	const auto next = rest.substr(0, rest.find_first_of(" \t"));
	rest.remove_prefix(next.size());
	return next;
}

bool coordinate(std::string_view text, float& value) {
	if (text.empty()) return false;
	if (text.front() == '+') text.remove_prefix(1);
	const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
	return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && std::isfinite(value) &&
	       std::abs(double(value)) <= Profile::worldCoordinateLimit;
}

float distance(Position a, Position b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

bool inside(Point2 p, float w, float h) { return p.x >= 0.f && p.x < w && p.y >= 0.f && p.y < h; }

// Clip before submitting rectangles to the game's UI renderer. A capped number
// of samples keeps off-screen boxes and diagonal chunk boundaries inexpensive.
void segment(MenuCanvas& canvas, Point2 a, Point2 b, float w, float h, float thickness, MenuColor color, int samples = 24) {
	const float dx = b.x - a.x, dy = b.y - a.y;
	float t0 = 0.f, t1 = 1.f;
	const auto clip = [&](float p, float q) {
		if (p == 0.f) return q >= 0.f;
		const auto r = q / p;
		if (p < 0.f) t0 = std::max(t0, r); else t1 = std::min(t1, r);
		return t0 <= t1;
	};
	if (!clip(-dx, a.x) || !clip(dx, w - thickness - a.x) || !clip(-dy, a.y) || !clip(dy, h - thickness - a.y)) return;
	const float x = a.x + dx * t0, y = a.y + dy * t0, mx = dx * (t1 - t0), my = dy * (t1 - t0);
	if (std::abs(mx) < .2f || std::abs(my) < .2f) {
		canvas.rectangle({std::min(x, x + mx), std::min(y, y + my), std::max(thickness, std::abs(mx)),
		                  std::max(thickness, std::abs(my))}, color);
		return;
	}
	const int steps = std::min(samples, std::max(1, int(std::ceil(std::max(std::abs(mx), std::abs(my))))));
	for (int i = 0; i <= steps; ++i) {
		const float f = float(i) / steps;
		canvas.rectangle({x + mx * f, y + my * f, thickness, thickness}, color);
	}
}

bool box(MenuCanvas& canvas, const CameraFrame& camera, VisualBounds bounds, float w, float h, MenuColor color, bool flat) {
	std::array<Point2, 8> corners{};
	for (unsigned i = 0; i < corners.size(); ++i) {
		const auto point = projectPoint(camera, {(i & 1) ? bounds.hi.x : bounds.lo.x, (i & 2) ? bounds.hi.y : bounds.lo.y,
		                                        (i & 4) ? bounds.hi.z : bounds.lo.z}, w, h);
		if (!point) return false;
		corners[i] = *point;
	}
	if (flat) {
		auto l = corners[0], r = corners[0];
		for (const auto p : corners) {
			l.x = std::min(l.x, p.x); l.y = std::min(l.y, p.y);
			r.x = std::max(r.x, p.x); r.y = std::max(r.y, p.y);
		}
		segment(canvas, l, {r.x, l.y}, w, h, 1, color);
		segment(canvas, l, {l.x, r.y}, w, h, 1, color);
		segment(canvas, r, {r.x, l.y}, w, h, 1, color);
		segment(canvas, r, {l.x, r.y}, w, h, 1, color);
	} else {
		for (unsigned i = 0; i < corners.size(); ++i)
			for (const unsigned axis : {1u, 2u, 4u})
				if (!(i & axis)) segment(canvas, corners[i], corners[i | axis], w, h, 1, color, 8);
	}
	return true;
}

void label(MenuCanvas& canvas, Point2 where, std::string_view text, float size, float width, float height, MenuColor color = white) {
	if (!inside(where, width, height) || text.empty()) return;
	const auto w = canvas.textWidth(text, size);
	if (w + 4 >= width) return;
	const auto x = std::clamp(where.x - w / 2, 2.f, width - w - 2);
	const auto y = std::clamp(where.y - 10 * size, 0.f, std::max(0.f, height - 10 * size - 2));
	canvas.rectangle({x - 2, y, w + 4, 10 * size + 2}, {0, 0, 0, .58f});
	canvas.text(x, y + 1, size, color, text);
}

void minimap(MenuCanvas& canvas, const VisualSettings& s, Position feet, float yaw, float w, float h, const std::vector<ActorMark>& actors) {
	if (!std::isfinite(yaw) || !floorWorldCell(feet)) return;
	const float size = std::min({float(s.minimapSize), w * .42f, h * .48f});
	if (size < 24.f) return;
	const float y = (h - size) / 2, half = size / 2;
	const float zoom = std::clamp(s.minimapZoom, .25f, 4.f) * (size / 100.f);
	const float sn = std::sin(yaw * rad), cs = std::cos(yaw * rad);
	const auto plot = [&](float x, float z) {
		return Point2{half - (x * cs + z * sn) * zoom, half - (-x * sn + z * cs) * zoom};
	};
	canvas.rectangle({0, y, size, size}, {0, 0, 0, s.minimapBackground});
	if (s.minimapGrid) {
		const int nx = int(std::floor(feet.x / 16)) * 16, nz = int(std::floor(feet.z / 16)) * 16;
		const int steps = std::min(18, int(std::ceil(half * 1.42f / (16.f * zoom))) + 1);
		const float extent = (steps + 2) * 16.f;
		// Local clip area: translate lines to the map's top-left before drawing.
		struct MapCanvas final : MenuCanvas {
			MenuCanvas& base; float y;
			MapCanvas(MenuCanvas& c, float dy) : base(c), y(dy) {}
			void rectangle(MenuRect r, MenuColor c) override { r.y += y; base.rectangle(r, c); }
			void text(float, float, float, MenuColor, std::string_view) override {}
			float textWidth(std::string_view, float) override { return 0; }
		} view(canvas, y);
		for (int i = -steps; i <= steps; ++i) {
			const float x = float(nx + 16 * i) - feet.x, z = float(nz + 16 * i) - feet.z;
			const MenuColor grid{.8f, .8f, .8f, i == 0 || i == 1 ? .55f : .18f};
			segment(view, plot(x, -extent), plot(x, extent), size, size, .65f, grid, 30);
			segment(view, plot(-extent, z), plot(extent, z), size, size, .65f, grid, 30);
		}
	}
	const float dot = std::clamp(s.minimapPixel * zoom, 1.3f, 5.f);
	for (const auto& actor : actors) {
		const auto p = plot(actor.position.x - feet.x, actor.position.z - feet.z);
		if (p.x >= dot && p.y >= dot && p.x + dot < size && p.y + dot < size)
			canvas.rectangle({p.x - dot / 2, y + p.y - dot / 2, dot, dot}, actor.player ? MenuColor{.95f, .8f, .35f, s.minimapOpacity}
			                                                                           : MenuColor{.45f, .8f, 1.f, s.minimapOpacity});
	}
	canvas.rectangle({half - .6f, y + half - 3, 1.2f, 5}, white);
	canvas.rectangle({half - 2.2f, y + half + 1, 4.4f, 1}, white);
}

}  // namespace

std::optional<Point2> projectPoint(const CameraFrame& frame, Position position, float width, float height) {
	if (!(frame.fov > 1 && frame.fov < 179 && width > 0 && height > 0)) return {};
	const float yaw = frame.view.yaw * rad, pitch = frame.view.pitch * rad;
	const float sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
	const Position d{position.x - frame.origin.x, position.y - frame.origin.y, position.z - frame.origin.z};
	const float horizontal = -d.x * sy + d.z * cy;
	const float depth = horizontal * cp - d.y * sp;
	if (!std::isfinite(depth) || depth <= .06f) return {};
	const float factor = height / (2.f * std::tan(frame.fov * rad / 2.f) * depth);
	const Point2 out{width / 2 + (-d.x * cy - d.z * sy) * factor, height / 2 - (horizontal * sp + d.y * cp) * factor};
	return std::isfinite(out.x) && std::isfinite(out.y) ? std::optional<Point2>{out} : std::nullopt;
}

BlockMarkKind classifyVisualBlock(std::string_view name) {
	if (name.substr(0, 5) == "tile.") name.remove_prefix(5);
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	if (name.size() >= 5 && name.substr(name.size() - 5) == ".name") name.remove_suffix(5);
	if (name == "chest" || name == "trapped_chest" || name == "ender_chest" || name == "barrel" ||
	    name.find("shulker_box") != name.npos) return BlockMarkKind::Container;
	if (name == "ancient_debris" || (name.size() >= 4 && name.substr(name.size() - 4) == "_ore")) return BlockMarkKind::Ore;
	return BlockMarkKind::None;
}

void WaypointList::worldChanged(const BuildContext& world) {
	if (world.level != level || world.localServer != server) {
		records.clear(); level = world.level; server = world.localServer;
	}
}

std::string WaypointList::command(std::string_view args, const BuildContext& world) {
	if (!world.level || !world.localServer || !world.player) return "Waypoints are available in a locally hosted world.";
	worldChanged(world);
	const auto action = word(args), name = word(args);
	if (action == "list" && name.empty()) {
		if (records.empty()) return "No waypoints in this world.";
		std::string out = "Waypoints:";
		for (const auto& p : records) out += ' ' + p.name;
		return out;
	}
	if (action == "removeall" && name.empty()) { records.clear(); return "Cleared waypoints in this world."; }
	if ((action != "add" && action != "remove") || name.empty() || name.size() > 24 ||
	    !std::all_of(name.begin(), name.end(), [](char c) { return c > 0x20 && c < 0x7f; }))
		return "Use .wp add <name> [x y z], .wp remove <name>, .wp list or .wp removeall.";
	const auto found = std::find_if(records.begin(), records.end(), [&](const Waypoint& p) { return p.name == name; });
	const auto x = word(args);
	if (action == "remove") {
		if (!x.empty()) return "Use .wp remove <name>.";
		if (found == records.end()) return "No waypoint with that name.";
		records.erase(found);
		return "Removed waypoint " + std::string(name) + '.';
	}
	if (found != records.end()) return "That waypoint already exists.";
	if (records.size() >= 16) return "This world already has 16 waypoints.";
	auto position = world.feet;
	if (!x.empty()) {
		const auto y = word(args), z = word(args);
		if (!coordinate(x, position.x) || !coordinate(y, position.y) || !coordinate(z, position.z) || !word(args).empty())
			return "Supply all three coordinates, or omit them.";
	} else {
		position = {std::floor(position.x) + .5f, std::floor(position.y), std::floor(position.z) + .5f};
	}
	if (!floorWorldCell(position)) return "Waypoint is outside the world bounds.";
	records.push_back({std::string(name), position, world.dimension});
	return "Added waypoint " + std::string(name) + ". Enable Visual > Waypoints to show it.";
}

std::optional<Position> waypointPosition(const Waypoint& point, int dimension, bool interdimensional) {
	if (point.dimension == dimension) return point.position;
	if (!interdimensional || point.dimension < 0 || point.dimension > 1 || dimension < 0 || dimension > 1) return {};
	const float scale = dimension == 1 ? .125f : 8.f;
	const Position result{point.position.x * scale, point.position.y, point.position.z * scale};
	return floorWorldCell(result) ? std::optional<Position>{result} : std::nullopt;
}

bool drawVisualScene(MenuCanvas& canvas, const VisualSettings& s, const BuildContext& world, float yaw,
	float w, float h, std::uint64_t now, const CameraFrame& camera, const std::vector<ActorMark>& actors,
	const std::vector<BlockMark>& blocks, const std::vector<Waypoint>& points) {
	bool drawn = false;
	if (s.minimap) { minimap(canvas, s, world.feet, yaw, w, h, actors); drawn = true; }
	if (!(camera.fov > 0)) return drawn;
	const auto rainbow = localFogColor(SkyMode::Rainbow, now);
	if (s.entityOutline || s.namePlates || s.pathLine) {
		unsigned boxes = 0;
		for (const auto& actor : actors) {
			if (s.entityOutline && boxes < 14 && (actor.player || s.mobOutline)) {
				const auto color = s.outlineRainbow ? MenuColor{rainbow[0], rainbow[1], rainbow[2], .9f} :
				                   actor.player ? white : MenuColor{.35f, .55f, 1.f, .9f};
				if (box(canvas, camera, actor.bounds, w, h, color, s.outline2d)) { ++boxes; drawn = true; }
			}
			if (s.pathLine) {
				if (const auto p = projectPoint(camera, actor.position, w, h)) {
					segment(canvas, {w / 2, h / 2}, *p, w, h, 1, {.9f, .95f, 1.f, .75f}, 32);
					drawn = true;
				}
			}
			if (s.namePlates && !actor.name.empty()) {
				if (const auto p = projectPoint(camera, {actor.position.x, actor.bounds.hi.y + .22f, actor.position.z}, w, h)) {
					label(canvas, *p, actor.name, .8f, w, h);
					if (s.displayArmor) label(canvas, {p->x, p->y + 8}, actor.armor, .56f, w, h, {.8f, .85f, 1});
					drawn = true;
				}
			}
		}
	}
	if (s.chestOutline || s.oreHighlight) {
		unsigned boxes = 0;
		for (const auto& b : blocks) {
			const bool chest = b.kind == BlockMarkKind::Container;
			if (!(chest ? s.chestOutline : s.oreHighlight)) continue;
			const auto& p = b.position;
			if (box(canvas, camera, {{float(p[0]), float(p[1]), float(p[2])}, {p[0] + 1.f, p[1] + 1.f, p[2] + 1.f}},
			        w, h, chest ? MenuColor{1, .35f, .32f, .85f} : MenuColor{1, .8f, .20f, .85f}, true)) {
				drawn = true;
				if (++boxes == 40) break;
			}
		}
	}
	if (s.waypoints) {
		for (const auto& wp : points) {
			const auto pos = waypointPosition(wp, world.dimension, s.interdimensional);
			if (!pos) continue;
			if (const auto p = projectPoint(camera, *pos, w, h)) {
				char text[85]{};
				std::snprintf(text, sizeof(text), "%s (%.0fm)%s", wp.name.c_str(), double(distance(world.feet, *pos)),
				              wp.dimension != world.dimension ? (wp.dimension == 1 ? " [Nether]" : " [Overworld]") : "");
				label(canvas, *p, text, s.waypointSize, w, h, {1, .9f, .55f});
				if (s.waypointCoords) {
					std::snprintf(text, sizeof(text), "%.1f %.1f %.1f", double(pos->x), double(pos->y), double(pos->z));
					label(canvas, {p->x, p->y + 9 * s.waypointSize}, text, .72f * s.waypointSize, w, h);
				}
				drawn = true;
			}
		}
	}
	return drawn;
}

}  // namespace BuildHelper::Win32
