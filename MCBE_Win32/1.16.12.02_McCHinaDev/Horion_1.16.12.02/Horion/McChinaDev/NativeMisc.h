#pragma once

#include "NativeConstruction.h"
#include "NativeWorldTools.h"

namespace Horion::McChinaDev::NativeMisc {

std::uint32_t install(const std::uint8_t* base, Native::GameStrings strings, NativeWorldTools::PlayingWorld playingWorld,
                      const NativeConstruction::Features& construction, const NativeWorldTools::Features& world, bool cameraHeading);
void configure(const Win32::MiscSettings& settings);
bool tick(void* client, const Win32::BuildContext& world, void* hud, bool playing, const std::optional<Win32::BlockPosition>& picked,
          const Win32::MovementInput& input, const Win32::MiscSettings& settings, std::uint64_t now);
bool surveying(const void* client);
void updateClient(const void* client, bool playing);
void stop() noexcept;
bool prepareUnload();

}  // namespace Horion::McChinaDev::NativeMisc
