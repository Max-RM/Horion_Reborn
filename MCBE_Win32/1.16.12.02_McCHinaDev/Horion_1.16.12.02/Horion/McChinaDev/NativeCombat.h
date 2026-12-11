#pragma once

#include "NativeBuildReach.h"
#include "../Common/Combat.h"

namespace Horion::McChinaDev::NativeCombat {

std::uint32_t install(const std::uint8_t* base, bool hostTick, bool attackHook, bool cameraHeading);
void configure(const Win32::CombatSettings& settings);
void observeHost(const void* player) noexcept;
bool interceptsAttack();
bool deferOrDeny(const Win32::BuildContext& world, const void* target);
bool wantsPick();
void pick(const void* client, const Win32::BuildContext& world, const NativeBuildReach::CursorRay* ray);
void tick(void* client, const Win32::BuildContext& world, bool playing, bool left, bool right, bool blockUseAllowed);
void pause(const void* client);
std::optional<Win32::Position> marker(const Win32::BuildContext& world, std::uint64_t now);
void stop() noexcept;

}  // namespace Horion::McChinaDev::NativeCombat
