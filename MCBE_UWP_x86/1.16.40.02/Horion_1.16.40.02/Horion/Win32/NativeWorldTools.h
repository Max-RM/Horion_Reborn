#pragma once

#include "GameProfile.h"
#include "ConstructionTerrain.h"
#include "MiscTools.h"
#include "WorldTools.h"

namespace Horion::Win32::NativeWorldTools {

struct Features {
	bool bridge = false, pillar = false, area = false, fast = false;
	bool bridgeSpoof = false;
};

using PlayingWorld = BuildContext (*)(const void* player) noexcept;
void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld playingWorld);
Features available();
std::string report();
void configure(const WorldToolSettings& settings);
std::uint32_t miscAvailable();
bool constructionProbeAvailable();
AreaReadiness constructionReadiness(const void* dimension, const ConstructionArea& area);
int selectedHotbar(const BuildContext& world);
void restoreHotbar(void* client, const BuildContext& world, int slot);
std::optional<Position> warpDestination(const BuildContext& world, const BlockPosition& block, bool onlyHand);
void tick(const BuildContext& world, bool playing, bool jumpHeld, const WorldToolSettings& settings, const MiscSettings& misc);
void stop() noexcept;

}  // namespace Horion::Win32::NativeWorldTools
