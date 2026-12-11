#pragma once

#include "NativeGame.h"
#include "../Common/PlayerTools.h"

namespace Horion::McChinaDev::NativePlayerTools {

using PlayingWorld = Win32::BuildContext (*)(const void* player);
struct Features {
	std::uint32_t player = 0;
	bool attack = false;
};
Features install(const std::uint8_t* base, PlayingWorld playingWorld, bool picking);
void configure(const Win32::PlayerSettings& settings);
void trackWorld(const Win32::BuildContext& world);
std::string friendCommand(const Win32::BuildContext& world, std::string_view args);
std::string togglePickedFriend(const Win32::BuildContext& world);
void stop() noexcept;

}  // namespace Horion::McChinaDev::NativePlayerTools
