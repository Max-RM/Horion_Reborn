#pragma once

#include "GameProfile.h"
#include "WorldTools.h"

namespace BuildHelper::Win32::NativeWorldTools {

struct Features {
	bool bridge = false, pillar = false, area = false, fast = false;
	bool bridgeSpoof = false;
};

using PlayingWorld = BuildContext (*)(const void* player) noexcept;
void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld playingWorld);
Features available();
std::string report();
void configure(const WorldToolSettings& settings);
void tick(const BuildContext& world, bool playing, bool jumpHeld, const WorldToolSettings& settings);
void stop() noexcept;

}  // namespace BuildHelper::Win32::NativeWorldTools
