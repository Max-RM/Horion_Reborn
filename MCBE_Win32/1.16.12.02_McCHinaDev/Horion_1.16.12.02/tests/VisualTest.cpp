#include "../Horion/Common/Hud.h"
#include "../Horion/Common/Visual.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace Horion::Win32;

namespace {
void check(bool condition, const char* message) {
	if (!condition) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
}

struct Canvas : MenuCanvas {
	std::vector<std::string> labels;
	unsigned rectangles = 0;
	void rectangle(MenuRect r, MenuColor) override {
		check(std::isfinite(r.x) && std::isfinite(r.y) && r.w >= 0 && r.h >= 0, "Submit only finite UI geometry");
		++rectangles;
	}
	void text(float, float, float, MenuColor, std::string_view value) override { labels.emplace_back(value); }
	float textWidth(std::string_view value, float scale) override { return static_cast<float>(value.size()) * 5 * scale; }
	bool has(std::string_view label) const { return std::find(labels.begin(), labels.end(), label) != labels.end(); }
};

void checkSavedWaypoints() {
	namespace fs = std::filesystem;
	const auto folder = fs::current_path() / (L"waypoint-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
	check(fs::create_directory(folder), "Create a new waypoint test directory");
	int levelA, levelB, player, serverA, serverB;
	const BuildContext a{&levelA, &player, 0, {0, 64, 0}, &serverA};
	const BuildContext b{&levelB, &player, 1, {0, 64, 0}, &serverB};
	WaypointList writer(folder.wstring());
	writer.worldChanged(a, "minecraftWorlds/World-A");
	check(writer.command("add base 2.125 65 -10.75", a).find("Added waypoint") == 0, "Save the waypoint when chat confirms the addition");
	const auto fileA = fs::directory_iterator(folder)->path();
	const auto lock = CreateFileW(fileA.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	check(lock != INVALID_HANDLE_VALUE, "Hold the saved file open without delete sharing for the replacement failure test");
	check(writer.command("add blocked", a).find("Could not save") == 0 && writer.points().size() == 1,
	      "An unsuccessful replacement must not change the live markers");
	CloseHandle(lock);
	check(writer.command("add retry", a).find("Added waypoint") == 0, "Retry after the saved file is writable");

	writer.worldChanged(b, "minecraftWorlds/World-B");
	check(writer.points().empty() && writer.command("add base", b).find("Added waypoint") == 0,
	      "Two different local saves can use the same marker name");
	WaypointList reopened(folder.wstring());
	reopened.worldChanged(a, "minecraftWorlds/World-A");
	check(reopened.points().size() == 2 && reopened.points()[0].name == "base" && reopened.points()[0].dimension == 0 &&
	      reopened.points()[0].position.x == 2.125f && reopened.points()[0].position.z == -10.75f,
	      "Restore exact coordinates and dimension after reopening the save");
	check(reopened.command("remove retry", a).find("Removed waypoint") == 0, "Persist a single deletion");
	writer.worldChanged(a, "minecraftWorlds/World-A");
	check(writer.points().size() == 1 && writer.command("removeall", a).find("Cleared waypoints") == 0,
	      "Persist clearing all waypoints for one save");
	reopened.worldChanged(b, "minecraftWorlds/World-B");
	check(reopened.points().size() == 1 && reopened.points().front().dimension == 1, "Leave the other world's file intact");
	reopened.worldChanged(a, "minecraftWorlds/World-A");
	check(reopened.points().empty(), "Deleted waypoints do not return on rejoin");

	std::ofstream(fileA, std::ios::binary | std::ios::trunc) << "unrecognized file";
	WaypointList unreadable(folder.wstring());
	unreadable.worldChanged(a, "minecraftWorlds/World-A");
	check(unreadable.command("removeall", a).find("Could not read") == 0 && fs::file_size(fileA) == 17,
	      "Do not overwrite a corrupt or unrecognized file");
	for (const auto& entry : fs::directory_iterator(folder)) fs::remove(entry.path());
	check(fs::remove(folder), "Clean up the waypoint test directory");
}
}  // namespace

int main() {
	const CameraFrame camera{{0, 65, 0}, {0, 0}, 70};
	const auto center = projectPoint(camera, {0, 65, 10}, 400, 300);
	const auto left = projectPoint(camera, {1, 65, 10}, 400, 300);
	const auto below = projectPoint(camera, {0, 63, 10}, 400, 300);
	check(center && center->x == 200 && center->y == 150, "Yaw zero faces positive Z");
	check(left && left->x < center->x && below && below->y > center->y, "Preserve screen handedness and vertical direction");
	check(!projectPoint(camera, {0, 65, -4}, 400, 300), "Reject points behind the camera");
	const CameraMatrix view{0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1};
	const CameraMatrix perspective{2, 0, 0, 0, 0, 3, 0, 0, 0, 0, -1, -1, 0, 0, -.2f, 0};
	const auto nativeCamera = matrixCamera({100, 65, 20}, view, perspective);
	const auto nativeCenter = projectPoint(nativeCamera, {100, 66, 10}, 400, 300);
	const auto nativeUp = projectPoint(nativeCamera, {101, 66, 10}, 400, 300);
	check(nativeCenter && nativeCenter->x == 200 && nativeCenter->y == 150 && nativeUp && nativeUp->y == 105,
	      "Use the native relative origin, roll and projection in column-major order");
	check(!projectPoint(nativeCamera, {100, 65, 30}, 400, 300) && !matrixCamera({}, view, {}).clipFromRelativeWorld,
	      "Reject points behind a native camera and an uninitialized projection");
	check(classifyVisualBlock("tile.minecraft:diamond_ore.name") == BlockMarkKind::Ore &&
	      classifyVisualBlock("ancient_debris") == BlockMarkKind::Ore && classifyVisualBlock("barrel") == BlockMarkKind::Container &&
	      classifyVisualBlock("minecraft:iron_block") == BlockMarkKind::None, "Spot real ores and containers, not storage blocks");

	int level, player, server, other;
	BuildContext world{&level, &player, 0, {5, 64, -2}, &server};
	WaypointList list;
	check(list.command("add mine +8 65 -16", world).find("Added waypoint") == 0, "Waypoint accepts explicit coordinates");
	check(list.command("add invalid 8 320 6", world).find("outside") != std::string::npos, "Reject invalid waypoint heights");
	check(list.command("add mine", world).find("already exists") != std::string::npos, "Reject duplicate waypoint names");
	const Waypoint point = list.points().at(0);
	const auto converted = waypointPosition(point, 1, true);
	check(converted && converted->x == 1 && converted->z == -2 && !waypointPosition(point, 1, false),
	      "Only scale Nether and Overworld coordinates when requested");
	world.dimension = 1;
	list.worldChanged(world);
	check(list.points().size() == 1, "Keep waypoints across dimensions of the same world");
	world.localServer = &other;
	list.worldChanged(world);
	check(list.points().empty(), "Never reuse waypoints in a different world");
	world.localServer = nullptr;
	check(list.command("add remote", world).find("locally hosted") != std::string::npos, "Do not create remote waypoints");
	checkSavedWaypoints();

	RecentPresses clicks;
	clicks.record(1); clicks.record(500); clicks.record(700);
	check(clicks.count(700) == 3 && clicks.count(1001) == 2 && clicks.count(1700) == 0, "CPS uses a rolling second of wall time");

	Canvas canvas;
	Construction tools;
	auto& hud = tools.hud;
	hud.fps = hud.cps = hud.coordinates = hud.armor = hud.keystrokes = true;
	hud.arrayList = hud.tabGui = hud.watermark = hud.clickToggle = true;
	tools.localView.zoom = true;
	ClickGuiFeatures features;
	features.menuSettings = features.zoom = true;
	HudWidget widget;
	HudSample sample{480, 252, true, {.5f, 65.f, -.5f}, 60, 5, 2, {true, false, false, false, false}, "iron boots"};
	const HudNav open[]{HudNav::Right, HudNav::Right};
	const auto drawn = widget.draw(canvas, tools, features, sample, open, 2);
	check(drawn.drawn && drawn.toggleMenu && canvas.has("FPS: 60") && canvas.has("CPS: 5 - 2") && canvas.has("Z: -1") &&
	      canvas.has("iron boots") && canvas.has("W") && canvas.has("Horion x86") && canvas.has("Zoom [C]"),
	      "Render HUD indicators, keybind labels and an operable TabGui");
	check(drawn.hits.empty() && tools.localView.zoom, "Do not intercept clicking when Minecraft has captured the mouse");
	sample.playing = false;
	const auto clickable = widget.draw(canvas, tools, features, sample, nullptr, 0);
	check(clickable.hits.size() == 1 && clickable.hits[0].module == "Zoom", "Only expose enabled ArrayList rows with the cursor shown");
	check(widget.draw(canvas, tools, features, sample, nullptr, 0, "Zoom").changed && !tools.localView.zoom,
	      "ClickToggle changes the same real setting as ClickGUI");
	hud.arrayList = false;
	check(!widget.draw(canvas, tools, features, sample, nullptr, 0).drawn, "Hide the other HUD panels when menus have focus");
	hud.alwaysShow = true;
	check(widget.draw(canvas, tools, features, sample, nullptr, 0).drawn, "Always show keeps metrics visible on the local HUD");

	HudWidget movementWidget;
	features.movement = moveBit(MoveModule::Step) | moveBit(MoveModule::Jetpack);
	hud.arrayList = true;
	sample.playing = true;
	canvas.labels.clear();
	const HudNav walkMenu[]{HudNav::Up, HudNav::Right, HudNav::Right, HudNav::Down, HudNav::Right};
	check(movementWidget.draw(canvas, tools, features, sample, walkMenu, std::size(walkMenu)).changed &&
	      tools.movement[MoveModule::Step] && tools.movement[MoveModule::Jetpack] && canvas.has("Movement") &&
	      canvas.has("Jetpack [F]") && !canvas.has("AirStuck"), "TabGui wraps into Movement and ArrayList reflects the same gated settings");
	sample.playing = false;
	check(movementWidget.draw(canvas, tools, features, sample, nullptr, 0, "Step").changed && !tools.movement[MoveModule::Step],
	      "ArrayList ClickToggle can disable a Movement module");
	features.movement = 0;
	sample.playing = true;
	canvas.labels.clear();
	movementWidget.draw(canvas, tools, features, sample, nullptr, 0);
	check(!canvas.has("Movement") && !canvas.has("Jetpack [F]") && canvas.has("Misc"), "Remove only the unavailable category and its rows");

	world.localServer = &server; world.dimension = 0;
	VisualSettings effects;
	effects.mobOutline = effects.entityOutline = effects.pathLine = effects.minimap = effects.waypoints = effects.oreHighlight = true;
	const std::vector<ActorMark> actors{{{0, 64, 10}, {{-.5f, 64, 9.5f}, {.5f, 65.5f, 10.5f}}, false, {}, {}}};
	check(drawVisualScene(canvas, effects, world, 0, 480, 252, 500, camera, actors, {{{1, 64, 9}, BlockMarkKind::Ore}},
	      {{"target", {0, 65, 10}, 0}}) && canvas.rectangles != 0, "Draw real geometry for actor, terrain and waypoint overlays");
}
