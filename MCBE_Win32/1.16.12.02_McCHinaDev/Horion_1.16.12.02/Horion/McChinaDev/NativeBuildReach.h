#pragma once

#include "../Common/LocalView.h"

namespace Horion::McChinaDev::NativeBuildReach {

struct CursorRay {
	const void* region;
	Win32::Position start, end;
};
using PickObserver = void (*)(void* client, const CursorRay* ray);
using RegionClip = void*(__thiscall*)(const void*, void*, const Win32::Position*, const Win32::Position*, bool, bool, int, bool, bool, bool);
bool install(const std::uint8_t* base, PickObserver observer = nullptr);
bool pickingAvailable();
RegionClip originalClip();
void configure(const Win32::LocalViewSettings& settings) noexcept;
bool local(const void* client);
void updateClient(const void* client);
void stop() noexcept;

}  // namespace Horion::McChinaDev::NativeBuildReach
