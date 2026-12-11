#pragma once

#include "GameProfile.h"
#include "MiscTools.h"

namespace Horion::Win32::NativeMisc {
using PlayingWorld = BuildContext (*)(const void*) noexcept;
void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld world);
std::uint32_t available();
void configure(const MiscSettings& settings);
void track(const BuildContext& world);
bool creative(const BuildContext& world);
void tick(const BuildContext& world, bool playing, const MiscSettings& settings);
void stop() noexcept;
}  // namespace Horion::Win32::NativeMisc
