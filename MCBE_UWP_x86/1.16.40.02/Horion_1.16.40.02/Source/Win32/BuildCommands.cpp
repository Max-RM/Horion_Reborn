#include "BuildCommands.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace BuildHelper::Win32 {
namespace {

using BlockPos = BlockPosition;
constexpr int worldEdge = 29999999;
constexpr int maxY = 255;  // Bedrock 1.16
constexpr std::int64_t fillLimit = 32768;
constexpr std::size_t maxCommands = 128;
constexpr std::string_view whitespace = " \t";

bool inBuildBounds(const BlockPos& pos) {
	return pos[0] >= -worldEdge && pos[0] <= worldEdge && pos[1] >= 0 && pos[1] <= maxY &&
	       pos[2] >= -worldEdge && pos[2] <= worldEdge;
}

bool validPosition(Position position) {
	return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
}

std::optional<BlockPos> feetBlock(Position feet) {
	const double x = std::floor(feet.x), y = std::floor(feet.y), z = std::floor(feet.z);
	if (!(x >= -worldEdge && x <= worldEdge && y >= 0 && y <= maxY && z >= -worldEdge && z <= worldEdge))
		return std::nullopt;
	return BlockPos{static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)};
}

std::string coordinates(const BlockPos& pos) {
	return std::to_string(pos[0]) + ' ' + std::to_string(pos[1]) + ' ' + std::to_string(pos[2]);
}

std::string_view takeWord(std::string_view& text) {
	const auto start = text.find_first_not_of(whitespace);
	if (start == text.npos) {
		text = {};
		return {};
	}
	text.remove_prefix(start);
	const auto end = text.find_first_of(whitespace);
	const auto word = text.substr(0, end);
	text.remove_prefix(word.size());
	return word;
}

bool readInt(std::string_view text, int& result) {
	if (text.empty())
		return false;
	const auto end = text.data() + text.size();
	const auto parsed = std::from_chars(text.data(), end, result);
	return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool validBlockId(std::string_view id) {
	if (id.empty() || id.size() > 64)
		return false;
	bool colon = false;
	for (std::size_t i = 0; i < id.size(); ++i) {
		const char c = id[i];
		if (c == ':' && !colon && i != 0 && i + 1 < id.size())
			colon = true;
		else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
			return false;
	}
	return true;
}

std::int64_t volume(const BlockPos& lo, const BlockPos& hi) {
	// Corners have been checked against the game bounds, so the product fits in int64_t.
	return (static_cast<std::int64_t>(hi[0]) - lo[0] + 1) * (hi[1] - lo[1] + 1) * (hi[2] - lo[2] + 1);
}

bool appendFill(BlockPos lo, BlockPos hi, const std::string& block, std::vector<std::string>& commands) {
	if (volume(lo, hi) <= fillLimit) {
		if (commands.size() == maxCommands)
			return false;
		commands.push_back(lo == hi ? "/setblock " + coordinates(lo) + ' ' + block
		                            : "/fill " + coordinates(lo) + ' ' + coordinates(hi) + ' ' + block);
		return true;
	}
	std::size_t axis = 0;
	for (std::size_t i = 1; i < 3; ++i)
		if (hi[i] - lo[i] > hi[axis] - lo[axis])
			axis = i;
	const int mid = lo[axis] + (hi[axis] - lo[axis]) / 2;
	BlockPos lowerEnd = hi, upperStart = lo;
	lowerEnd[axis] = mid;
	upperStart[axis] = mid + 1;
	return appendFill(lo, lowerEnd, block, commands) && appendFill(upperStart, hi, block, commands);
}

CommandResult notice(std::string message) {
	return {std::move(message), {}};
}

}  // namespace

bool isBuildHelperCommand(std::string_view text) {
	const auto prefix = takeWord(text);
	return prefix == ".bh" || prefix == ".coords" || prefix == ".pos";
}

void BuildCommands::clearPlan() {
	plan.clear();
	next = 0;
	++revision;
}

void BuildCommands::updateContext(const BuildContext& context) {
	if (level != context.level || player != context.player || dimension != context.dimension) {
		level = context.level;
		player = context.player;
		dimension = context.dimension;
		first.reset();
		second.reset();
		clearPlan();
	}
}

BuildSnapshot BuildCommands::snapshot(const BuildContext& context) {
	updateContext(context);
	const bool online = level && player;
	return {online, online && validPosition(context.feet) ? std::optional<Position>(context.feet) : std::nullopt,
	        first, second, next, plan.size(), next < plan.size() ? plan[next] : std::string{}, revision};
}

CommandResult BuildCommands::execute(std::string_view text, const BuildContext& context) {
	updateContext(context);
	const auto prefix = takeWord(text);
	const auto command = prefix == ".bh" ? takeWord(text) : std::string_view("coords");
	std::array<std::string_view, 6> args{};
	std::size_t count = 0;
	for (auto word = takeWord(text); !word.empty(); word = takeWord(text)) {
		if (count == args.size())
			return notice("Too many arguments. See .bh help.");
		args[count++] = word;
	}
	if ((command.empty() || command == "help") && count == 0) {
		return notice(".coords | .bh pos1/pos2 [x y z] | .bh fill <block> [data] | "
		              ".bh line <block> <+x|-x|+y|-y|+z|-z> <length> [repeat [gap [data]]] | .bh set <block> [data] | "
		              ".bh preview/next/cancel | .bh diag | .bh copy | .bh reach | .nbt help | .wp list");
	}
	if (!level || !player)
		return notice("Join a local world first.");
	if (count == 0 && command == "coords") {
		if (!validPosition(context.feet))
			return notice("Position is unavailable.");
		char out[128];
		std::snprintf(out, sizeof(out), "X: %.2f  Y: %.2f  Z: %.2f", context.feet.x, context.feet.y, context.feet.z);
		return notice(out);
	}
	if (count == 0 && command == "cancel") {
		clearPlan();
		return notice("Build plan cleared.");
	}
	if (count == 0 && (command == "preview" || command == "next")) {
		if (next >= plan.size())
			return notice("No commands left. Create a new plan with .bh fill, line or set.");
		const auto step = std::to_string(next + 1) + '/' + std::to_string(plan.size());
		if (command == "preview")
			return notice(step + ": " + plan[next]);
		CommandResult result{"Submitting " + step + " via Minecraft.", plan[next]};
		++next;
		++revision;
		return result;
	}
	if ((count == 0 || count == 3) && (command == "pos1" || command == "pos2")) {
		auto pos = feetBlock(context.feet);
		if (count == 3) {
			BlockPos explicitPos{};
			if (!readInt(args[0], explicitPos[0]) || !readInt(args[1], explicitPos[1]) ||
			    !readInt(args[2], explicitPos[2]) || !inBuildBounds(explicitPos))
				return notice("Invalid block coordinates.");
			pos = explicitPos;
		}
		if (!pos)
			return notice("Your feet are outside the build bounds.");
		(command == "pos1" ? first : second) = *pos;
		clearPlan();
		return notice(std::string(command) + " = " + coordinates(*pos));
	}
	const bool line = command == "line";
	if (!(line ? count >= 3 : (command == "fill" || command == "set") && (count == 1 || count == 2)))
		return notice("Unknown command or wrong number of arguments. See .bh help.");
	if (!validBlockId(args[0]))
		return notice("Invalid block ID. Example: minecraft:stone");
	std::string block(args[0]);
	const std::size_t dataArg = line ? 5 : 1;
	if (count > dataArg) {
		int data = 0;
		if (!readInt(args[dataArg], data) || data < 0 || data > 255)
			return notice("Block data must be between 0 and 255.");
		block += ' ' + std::to_string(data);
	}

	BlockPos a{}, b{};
	std::vector<std::string> proposed;
	if (command == "fill") {
		if (!first || !second)
			return notice("Set both corners with .bh pos1 and .bh pos2.");
		a = *first;
		b = *second;
	} else {
		const auto start = feetBlock(context.feet);
		if (!start)
			return notice("Your feet are outside the build bounds.");
		a = b = *start;
		if (line) {
			const auto direction = args[1];
			int length = 0, repeat = 1, gap = 0;
			if (direction.size() != 2 || (direction[0] != '+' && direction[0] != '-') ||
			    direction[1] < 'x' || direction[1] > 'z' || !readInt(args[2], length) || length <= 0)
				return notice("Use +x, -x, +y, -y, +z or -z and a positive length.");
			if ((count >= 4 && !readInt(args[3], repeat)) || repeat < 1 || repeat > static_cast<int>(maxCommands) ||
			    (count >= 5 && !readInt(args[4], gap)) || gap < 0)
				return notice("Repeat must be 1-128, and gap must be nonnegative.");
			const auto axis = static_cast<std::size_t>(direction[1] - 'x');
			const int sign = direction[0] == '-' ? -1 : 1;
			const auto stride = static_cast<std::int64_t>(length) + gap;
			const auto end = a[axis] + sign * (stride * (repeat - 1) + length - 1);
			if (end < -worldEdge || end > worldEdge)
				return notice("The line extends outside the build bounds.");
			b[axis] = static_cast<int>(end);
			if (!inBuildBounds(b))
				return notice("The line extends outside the build bounds.");
			for (int i = 0; i < repeat; ++i) {
				BlockPos lo = a, hi = a;
				lo[axis] = static_cast<int>(a[axis] + sign * stride * i);
				hi[axis] = lo[axis] + sign * (length - 1);
				if (lo[axis] > hi[axis])
					std::swap(lo[axis], hi[axis]);
				if (!appendFill(lo, hi, block, proposed))
					return notice("Selection is too large; reduce it and try again.");
			}
		}
	}
	for (std::size_t i = 0; i < 3; ++i)
		if (a[i] > b[i])
			std::swap(a[i], b[i]);
	if (!line && (volume(a, b) > static_cast<std::int64_t>(maxCommands) * fillLimit || !appendFill(a, b, block, proposed)))
		return notice("Selection is too large; reduce it and try again.");
	plan = std::move(proposed);
	next = 0;
	++revision;
	return notice("Plan: " + std::to_string(plan.size()) + " command(s), " + coordinates(a) + " to " + coordinates(b) +
	              ". .bh preview to inspect, .bh next to submit one.");
}

}  // namespace BuildHelper::Win32
