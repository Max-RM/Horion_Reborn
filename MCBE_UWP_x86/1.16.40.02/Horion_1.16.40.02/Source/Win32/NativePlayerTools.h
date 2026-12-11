#pragma once

#include "GameProfile.h"
#include "PlayerTools.h"

namespace BuildHelper::Win32::NativePlayerTools {

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&),
             bool serverTick, bool picking, bool actorMarkers);
std::uint32_t available();
void configure(const PlayerSettings& settings);
bool selected(PlayerModule module);
void stop() noexcept;
void trackLocal(const BuildContext& world, bool playing);
std::string_view clientTick(const BuildContext& world, bool playing, bool freshAim, const PlayerSettings& settings);
void serverTick(void* player);
std::string togglePickedFriend(const BuildContext& world);
std::string friendCommand(const BuildContext& world, std::string_view args);
std::string_view inventoryCommand(const BuildContext& world, std::string_view args, const PlayerSettings& settings);

}  // namespace BuildHelper::Win32::NativePlayerTools
