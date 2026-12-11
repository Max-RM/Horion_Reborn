#pragma once

#include "ClickGui.h"

namespace BuildHelper::Win32 {

struct Point2 { float x, y; };
struct VisualBounds { Position lo, hi; };
struct CameraFrame {
	Position origin{};
	ViewAngles view{};
	float fov = 0.f;
};
struct ActorMark {
	Position position;
	VisualBounds bounds;
	bool player;
	std::string name;
	std::string armor;
};

enum class BlockMarkKind { None, Container, Ore };
struct BlockMark { BlockPosition position; BlockMarkKind kind; };

struct Waypoint {
	std::string name;
	Position position;
	int dimension;
};

class WaypointList {
public:
	void worldChanged(const BuildContext& world);
	std::string command(std::string_view args, const BuildContext& world);
	const std::vector<Waypoint>& points() const { return records; }

private:
	const void* level = nullptr;
	const void* server = nullptr;
	std::vector<Waypoint> records;
};

std::optional<Position> waypointPosition(const Waypoint& point, int dimension, bool interdimensional);
std::optional<Point2> projectPoint(const CameraFrame& frame, Position position, float width, float height);
BlockMarkKind classifyVisualBlock(std::string_view name);

bool drawVisualScene(MenuCanvas& canvas, const VisualSettings& settings, const BuildContext& world,
	float yaw, float width, float height, std::uint64_t now, const CameraFrame& camera,
	const std::vector<ActorMark>& actors, const std::vector<BlockMark>& blocks, const std::vector<Waypoint>& points);

}  // namespace BuildHelper::Win32
