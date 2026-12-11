#pragma once

#include "../Common/LocalView.h"

namespace Horion::McChinaDev::NativeLocalView {

struct Features {
	bool fullBright = false;
	bool sky = false;
	bool zoom = false;
};

Features install(const std::uint8_t* base);
void configure(const Win32::LocalViewSettings& settings) noexcept;
void holdZoom(bool held) noexcept;
void stop() noexcept;

}  // namespace Horion::McChinaDev::NativeLocalView
