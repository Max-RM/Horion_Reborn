#pragma once

#include "BuildCommands.h"

namespace Horion::Win32 {

enum class CombatModule : unsigned {
	AutoClicker, BowAimbot, TriggerBot, CrystalAura, Hitbox, Criticals, Killaura, Reach, Aimbot, Teams, Count
};
inline constexpr auto combatCount = static_cast<unsigned>(CombatModule::Count);
constexpr std::uint32_t combatBit(CombatModule id) { return std::uint32_t(1) << static_cast<unsigned>(id); }

struct CombatEntry { std::string_view name, help; };
inline constexpr std::array<CombatEntry, combatCount> combatEntries{{
	{"AutoClicker", "Repeat native attacks or block use in your local world"},
	{"BowAimbot", "Guide a drawn bow toward a visible local mob"},
	{"TriggerBot", "Attack the local mob under the crosshair at a set interval"},
	{"CrystalAura", "Place held end crystals on suitable blocks and attack nearby crystals"},
	{"Hitbox", "Adjust the box used to select local mobs; collision is unaffected"},
	{"Criticals", "Make a real jump before an assisted melee attack"},
	{"Killaura", "Swing at visible mobs within native local attack distance"},
	{"Reach", "Adjust how far the crosshair can select local mobs"},
	{"Aimbot", "Turn the view gradually toward visible local mobs"},
	{"Teams", "Prevent hits on players whose name has your team color"},
}};

struct CombatSettings {
	std::array<bool, combatCount> modules{};
	bool rightClick = false, weapons = true, hold = false;
	int autoDelay = 0, clickDelay = 0, meleeDelay = 0;
	bool predict = false, visualize = false, autoPlaceCrystal = true;
	int crystalRange = 5;
	float boxWidth = 4.f, boxHeight = 2.f, reach = 3.f, meleeRange = 6.f;
	bool multiTarget = true, autoWeapon = false, hurtTime = true;
	float aimRange = 4.f, horizontalSpeed = 50.f, verticalSpeed = 50.f, horizontalCone = 60.f, verticalCone = 40.f;
	bool requireClick = false, requireWeapon = false, aimVertical = true, aimLock = false;
	bool sameColor = true;
	bool& operator[](CombatModule id) { return modules[static_cast<unsigned>(id)]; }
	bool operator[](CombatModule id) const { return modules[static_cast<unsigned>(id)]; }
	std::uint32_t mask() const;
};

Position lookDirection(ViewAngles view);
std::optional<ViewAngles> anglesTo(Position origin, Position target);
std::optional<ViewAngles> bowAngle(Position origin, Position target, float speed);
ViewAngles stepAim(ViewAngles current, ViewAngles goal, float horizontal, float vertical);
std::optional<float> rayHitBox(Position origin, Position direction, Position lower, Position upper, float range);
std::optional<char> teamColor(std::string_view name);

}  // namespace Horion::Win32
