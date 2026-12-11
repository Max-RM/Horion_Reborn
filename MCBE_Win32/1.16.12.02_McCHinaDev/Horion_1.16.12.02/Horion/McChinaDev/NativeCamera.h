#pragma once

#include "../Common/BuildCommands.h"
#include "../Common/LocalView.h"

namespace Horion::McChinaDev::NativeCamera {

using Playing = bool (*)(const void* client);

struct Features {
	bool freelook = false, shakeControl = false;
};

Features install(const std::uint8_t* base, Playing playing);
void configure(const Win32::VisualSettings& settings) noexcept;
void updateClient(const void* client);
void syncHeading(const void* client);
bool turnTo(const void* client, const Win32::BuildContext& world, const Win32::ViewAngles& heading);
void stop() noexcept;
bool prepareUnload();

}  // namespace Horion::McChinaDev::NativeCamera
