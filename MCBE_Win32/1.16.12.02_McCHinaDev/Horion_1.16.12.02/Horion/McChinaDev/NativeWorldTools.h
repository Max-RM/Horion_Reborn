#pragma once

#include "../Common/ConstructionTerrain.h"
#include "../Common/MiscTools.h"
#include "../Common/WorldTools.h"

namespace Horion::McChinaDev::NativeWorldTools {

struct Features {
	bool bridge = false, pillar = false, area = false, fast = false, bridgeSpoof = false;
	bool chestAssist = false, swingAnim = false;
	bool autoBreak = false, warpTerrain = false, surveyTerrain = false;
};

using PlayingWorld = Win32::BuildContext (*)(const void* player);

Features install(const std::uint8_t* base, PlayingWorld playingWorld);
void configure(const Win32::WorldToolSettings& settings, bool hideSwing);
void tick(const Win32::BuildContext& world, bool playing, bool jumpHeld, const Win32::WorldToolSettings& settings, int chestRange,
          const Win32::MiscSettings& misc = {});
bool safeFooting(const Win32::BuildContext& world, const Win32::BlockPosition& support, bool onlyHand = false);
bool clearSurveySpace(const Win32::BuildContext& world, Win32::Position feet);
bool constructionProbeAvailable();
Win32::AreaReadiness constructionReadiness(const void* dimension, const Win32::ConstructionArea& area);
int selectedHotbar(const Win32::BuildContext& world);
void restoreHotbar(void* client, const Win32::BuildContext& world, int slot);
void stop() noexcept;

}  // namespace Horion::McChinaDev::NativeWorldTools
