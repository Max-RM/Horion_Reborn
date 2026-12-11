#pragma once

#include "ClickGui.h"

namespace Horion::Win32 {

struct Point2 { float x, y; };
struct VisualBounds { Position lo, hi; };
using CameraMatrix = std::array<float, 16>;
struct CameraFrame {
	Position origin{};
	ViewAngles view{};
	float fov = 0.f;
	std::optional<CameraMatrix> clipFromRelativeWorld;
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
	static constexpr std::size_t capacity = 16;
	explicit WaypointList(std::wstring storageFolder = {});
	bool inWorld(const BuildContext& world) const;
	void worldChanged(const BuildContext& world, std::string_view storageKey = {});
	std::string command(std::string_view args, const BuildContext& world);
	const std::vector<Waypoint>& points() const { return records; }

private:
	std::string commit(std::vector<Waypoint> updated, std::string message);
	const void* level = nullptr;
	const void* server = nullptr;
	std::wstring folder, file;
	std::string key;
	bool readable = true;
	std::vector<Waypoint> records;
};

std::optional<Position> waypointPosition(const Waypoint& point, int dimension, bool interdimensional);
CameraFrame matrixCamera(Position origin, const CameraMatrix& view, const CameraMatrix& projection);
std::optional<Point2> projectPoint(const CameraFrame& frame, Position position, float width, float height);
BlockMarkKind classifyVisualBlock(std::string_view name);

bool drawVisualScene(MenuCanvas& canvas, const VisualSettings& settings, const BuildContext& world,
	float yaw, float width, float height, std::uint64_t now, const CameraFrame& camera,
	const std::vector<ActorMark>& actors, const std::vector<BlockMark>& blocks, const std::vector<Waypoint>& points);

}  // namespace Horion::Win32
