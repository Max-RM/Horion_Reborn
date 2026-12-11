#pragma once

namespace Horion::Win32 {

using AdjustFlyingItem = void(__cdecl*)(float* elapsed) noexcept;
void bindFlyingItemBridge(AdjustFlyingItem adjust, void* continuation);
void flyingItemDetour();

using AdjustCursorLimit = void(__cdecl*)(const void* level, float* limit) noexcept;
using AdjustBlockActionLimit = void(__cdecl*)(const void* player, const void* action, float* limit, float distanceSquared) noexcept;
using AdjustCameraFov = void(__cdecl*)(const void* client, float* degrees) noexcept;
using AdjustTickInput = void(__cdecl*)(const void* timer, float* ticks) noexcept;
using AdjustMiningProgress = void(__cdecl*)(const void* gameMode, float* delta) noexcept;
using AdjustCollisionFlag = void(__cdecl*)(const void* actor, unsigned* eax) noexcept;

// Call once before enabling the verified play-screen limit detour.
void bindCursorLimitBridge(AdjustCursorLimit adjust, void* continuation);
void cursorLimitDetour();

void bindBlockActionLimitBridge(AdjustBlockActionLimit adjust, void* continuation);
void blockActionLimitDetour();

void bindCameraFovBridge(AdjustCameraFov adjust, void* continuation);
void cameraFovDetour();

void bindTickInputBridge(AdjustTickInput adjust, void* continuation);
void tickInputDetour();

void bindMiningProgressBridge(AdjustMiningProgress adjust, void* continuation);
void miningProgressDetour();

void bindCollisionFlagBridge(AdjustCollisionFlag adjust, void* continuation);
void collisionFlagDetour();

}  // namespace Horion::Win32
