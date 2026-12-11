#pragma once

#include "../Common/LocalView.h"

namespace Horion::McChinaDev::NativeTime {

struct Features {
	bool timeScale = false, dayTime = false;
};

Features install(const std::uint8_t* base);
void configure(const Win32::LocalViewSettings& local, const Win32::VisualSettings& visual) noexcept;
void updateClient(const void* client);
void stop() noexcept;

}  // namespace Horion::McChinaDev::NativeTime
