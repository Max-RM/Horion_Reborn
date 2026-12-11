#include "../Horion/Common/Combat.h"
#include "../Horion/Common/MiscTools.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace Horion::Win32;

namespace {
void check(bool result, const char* reason) {
	if (!result) { std::cerr << reason << '\n'; std::exit(EXIT_FAILURE); }
}
}  // namespace

int main() {
	const auto facing = anglesTo({0, 0, 0}, {5, 0, 0});
	check(facing && std::abs(facing->yaw + 90.f) < .01f && lookDirection(*facing).x > .99f,
	      "Positive X must use Minecraft's clockwise yaw convention");
	check(std::abs(stepAim({0, 179}, {10, -178}, 1, 2).yaw - 180.f) < .01f,
	      "Target assist should take the short path around the yaw boundary");
	const auto arrow = bowAngle({}, {0, 0, 30}, 3.f);
	check(arrow && arrow->pitch < 0 && arrow->pitch > -45.f && !bowAngle({}, {0, 100, 900}, 3.f),
	      "Bow assist should lead upward and discard an unreachable shot");
	const Position eye{0, 1, 0}, direction{0, 0, 1}, lo{-.3f, 0.f, 4.5f}, hi{.3f, 2.f, 5.5f};
	check(!rayHitBox(eye, direction, lo, hi, 3.f) && rayHitBox(eye, direction, lo, hi, 7.f) == 4.5f,
	      "Local selection should obey the configured range");
	check(!rayHitBox({1, 1, 0}, direction, lo, hi, 7.f) &&
	      !rayHitBox({std::numeric_limits<float>::quiet_NaN(), 0, 0}, direction, lo, hi, 7.f),
	      "Skip off-axis and invalid hitboxes");
	check(teamColor("\xC2\xA7" "aBuilder") == 'a' && !teamColor("Builder"), "Do not group uncolored names as a team");

	CombatSettings combat;
	MiscSettings misc;
	check(!combat.mask() && !misc.mask(), "All new modules should start disabled");
	combat[CombatModule::TriggerBot] = true;
	misc[MiscModule::Fucker] = true;
	check(combat.mask() == combatBit(CombatModule::TriggerBot) && misc.mask() == miscBit(MiscModule::Fucker), "Keep independent module switches");
	check(autoBreakMatches(misc, "minecraft:bed") && !autoBreakMatches(misc, "minecraft:barrel") &&
	      !autoBreakMatches(misc, "bedrock"), "Break only configured block kinds");
	misc.chests = true;
	check(autoBreakMatches(misc, "minecraft:trapped_chest"), "Accept the vanilla chest variants");
	check(repeatMessage("  Ready  ") == "Ready" && repeatMessage(" /tp @s 1 2 3").empty() &&
	      repeatMessage(".bh diag").empty() && repeatMessage("Test\nText").empty(), "Only repeat ordinary single-line local chat text");
}
