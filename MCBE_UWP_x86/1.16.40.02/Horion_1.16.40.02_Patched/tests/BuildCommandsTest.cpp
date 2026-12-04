#include "../Source/Win32/BuildCommands.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using BuildHelper::Win32::BuildCommands;
using BuildHelper::Win32::BuildContext;
using BuildHelper::Win32::isBuildHelperCommand;

void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}

int main() {
	int level, player;
	BuildContext context{&level, &player, 0, {-0.25f, 64.5f, 12.25f}};
	BuildCommands commands;
	auto run = [&](std::string_view command) { return commands.execute(command, context); };

	check(isBuildHelperCommand(".coords") && isBuildHelperCommand(".bh\tnext"), "Recognize exact command prefixes");
	check(!isBuildHelperCommand("hello") && !isBuildHelperCommand(".bhOther") && !isBuildHelperCommand("/fill"),
	      "Leave ordinary chat and vanilla commands alone");
	check(run(".coords").message == "X: -0.25  Y: 64.50  Z: 12.25", "Report feet coordinates");
	check(run(".bh fill stone").message.find("both corners") != std::string::npos, "Reject incomplete selection");
	check(run(".bh pos1").message == "pos1 = -1 64 12", "Floor negative positions to the containing block");
	check(run(".bh pos2 -256 0 10").message == "pos2 = -256 0 10", "Allow explicit corners");
	check(run(".bh fill minecraft:wool 5").vanillaCommand.empty(), "Do not submit on planning");
	check(run(".bh preview").message == "1/2: /fill -256 0 10 -129 64 12 minecraft:wool 5", "Split and normalize corners");
	check(run(".bh next").vanillaCommand == "/fill -256 0 10 -129 64 12 minecraft:wool 5", "Submit the first chunk only once");
	check(run(".bh next").vanillaCommand == "/fill -128 0 10 -1 64 12 minecraft:wool 5", "Submit the second chunk without a gap");
	check(run(".bh next").vanillaCommand.empty(), "Stop after last chunk");

	run(".bh pos1 0 0 0");
	run(".bh pos2 31 31 31");
	run(".bh fill stone");
	check(run(".bh next").vanillaCommand == "/fill 0 0 0 31 31 31 stone", "Exactly 32768 blocks need one command");
	check(run(".bh next").vanillaCommand.empty(), "No extra chunk at the limit");
	run(".bh line stone -z 4");
	check(run(".bh next").vanillaCommand == "/fill -1 64 9 -1 64 12 stone", "Accept negative line directions");
	run(".bh line minecraft:wool -z 2 3 2 5");
	check(run(".bh next").vanillaCommand == "/fill -1 64 11 -1 64 12 minecraft:wool 5", "Start the line pattern at your feet");
	check(run(".bh next").vanillaCommand == "/fill -1 64 7 -1 64 8 minecraft:wool 5", "Leave the requested gap between repeats");
	check(run(".bh next").vanillaCommand == "/fill -1 64 3 -1 64 4 minecraft:wool 5", "Stop the line at the requested repeat count");
	check(run(".bh next").vanillaCommand.empty(), "No extra line repeats");
	run(".bh set glass");
	check(run(".bh next").vanillaCommand == "/setblock -1 64 12 glass", "Use setblock for a single position");

	check(run(".bh line stone +y 193").message.find("outside") != std::string::npos, "Reject lines above world limits");
	check(run(".bh line stone +x 2147483647").message.find("outside") != std::string::npos, "Check line end before narrowing");
	check(run(".bh line stone +x 60000 90").message.find("too large") != std::string::npos, "Enforce the plan limit on repeats");
	check(run(".bh line stone +x 1 2 -1").message.find("nonnegative") != std::string::npos, "Reject negative gaps");
	check(run(".bh set :stone").message.find("Invalid block ID") != std::string::npos, "Require nonempty namespace");
	check(run(".bh set stone;").message.find("Invalid block ID") != std::string::npos, "Accept only a block identifier");
	check(run(".bh set wool 256").message.find("between") != std::string::npos, "Reject out-of-range legacy data");
	run(".bh pos1 -29999999 0 -29999999");
	run(".bh pos2 29999999 255 29999999");
	check(run(".bh fill stone").message.find("too large") != std::string::npos, "Reject very large plans without expanding them");

	run(".bh set stone");
	run(".bh cancel");
	check(run(".bh next").vanillaCommand.empty(), "Cancel clears the plan");
	run(".bh set stone");
	context.dimension = 1;
	check(run(".bh next").vanillaCommand.empty(), "Dimension changes clear the plan");
	check(run(".bh fill stone").message.find("both corners") != std::string::npos, "Dimension changes clear both corners");
	run(".bh set stone");
	context.level = nullptr;
	check(run(".bh next").vanillaCommand.empty(), "Do not submit commands without a local world");
	context.level = &level;
	check(run(".bh next").vanillaCommand.empty(), "Do not resume a plan after leaving a world");

	context.feet.x = std::numeric_limits<float>::quiet_NaN();
	check(run(".coords").message == "Position is unavailable.", "Reject invalid position snapshots");
}
