#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Horion::Win32 {

struct Position {
	float x, y, z;
};

struct ViewAngles {
	float pitch, yaw;
};

struct BuildContext {
	const void* level;
	const void* player;
	int dimension;
	Position feet;
	const void* localServer = nullptr;
};

struct CommandResult {
	std::string message;
	std::string vanillaCommand;
};

using BlockPosition = std::array<int, 3>;

struct BuildSnapshot {
	bool inLocalWorld;
	std::optional<Position> feet;
	std::optional<BlockPosition> first, second;
	std::size_t nextIndex, commandCount;
	std::string nextCommand;
	std::uint64_t revision;
};

bool isHorionCommand(std::string_view text);

class BuildCommands {
public:
	CommandResult execute(std::string_view text, const BuildContext& context);
	BuildSnapshot snapshot(const BuildContext& context);

private:
	void updateContext(const BuildContext& context);
	void clearPlan();
	const void* level = nullptr;
	const void* player = nullptr;
	int dimension = 0;
	std::optional<BlockPosition> first;
	std::optional<BlockPosition> second;
	std::vector<std::string> plan;
	std::size_t next = 0;
	std::uint64_t revision = 0;
};

}  // namespace Horion::Win32
