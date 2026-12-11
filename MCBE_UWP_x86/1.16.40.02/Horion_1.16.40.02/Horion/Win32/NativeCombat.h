#pragma once

#include "Combat.h"
#include "GameProfile.h"

namespace Horion::Win32::NativeCombat {

using PlayingWorld = BuildContext (*)(const void*) noexcept;
using RegionClip = void*(__thiscall*)(const void*, void*, const Position*, const Position*, int, int, int, int, int);
void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&),
             PlayingWorld world, bool picking, RegionClip originalClip, bool attackHook);
std::uint32_t available();
void configure(const CombatSettings& settings);
bool wantsPick();
void pick(const BuildContext& world);
void tick(const BuildContext& world, bool playing, bool left, bool right, const CombatSettings& settings);
bool deferOrDeny(const void* player, const void* target) noexcept;
std::optional<Position> marker(const BuildContext& world);
void stop() noexcept;

}  // namespace Horion::Win32::NativeCombat
