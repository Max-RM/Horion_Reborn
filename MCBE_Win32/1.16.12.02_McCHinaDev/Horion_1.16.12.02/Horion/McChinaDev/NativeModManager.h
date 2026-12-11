#pragma once

#include "GameProfile.h"
#include "../Common/BuildCommands.h"
#include "../Common/ModManager.h"

namespace Horion::Win32::NativeModManager {

namespace Game = McChinaDev::Profile;

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Game::Signature&));
ModManagerFeatures available();
void configure(const ModManagerSettings& settings);
void track(const BuildContext& world, const void* hostedLevel, const void* activeController = nullptr);
void allowBuilderCommand(std::string_view command, std::string_view addedArea) noexcept;
void stop() noexcept;

}  // namespace Horion::Win32::NativeModManager
