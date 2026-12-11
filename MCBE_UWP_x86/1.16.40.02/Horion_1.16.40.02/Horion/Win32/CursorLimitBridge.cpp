#include "CursorLimitBridge.h"
#include "GameProfile.h"

namespace Horion::Win32 {
namespace {

AdjustFlyingItem adjustFlyingItem = nullptr;
void* continueFlyingItem = nullptr;

AdjustCursorLimit adjustCursor = nullptr;
void* continueCursor = nullptr;
AdjustBlockActionLimit adjustAction = nullptr;
void* continueAction = nullptr;
AdjustCameraFov adjustFov = nullptr;
void* continueFov = nullptr;
AdjustTickInput adjustTicks = nullptr;
void* continueTicks = nullptr;
AdjustMiningProgress adjustMining = nullptr;
void* continueMining = nullptr;
AdjustCollisionFlag adjustCollision = nullptr;
void* continueCollision = nullptr;
enum { nativeLimitSlot = Profile::cursorLimitStackOffset + 36 }; // pushfd + pushad
// 32-bit FXSAVE places the eight 16-byte XMM slots at byte 160.
enum { actionDistanceSlot = 160 + 16 * Profile::blockActionDistanceRegister,
       actionLimitSlot = 160 + 16 * Profile::blockActionLimitRegister,
       cameraClientSlot = Profile::cameraClientFrameOffset };

}  // namespace

void bindCursorLimitBridge(AdjustCursorLimit adjust, void* continuation) {
	adjustCursor = adjust;
	continueCursor = continuation;
}

void bindBlockActionLimitBridge(AdjustBlockActionLimit adjust, void* continuation) {
	adjustAction = adjust;
	continueAction = continuation;
}

void bindCameraFovBridge(AdjustCameraFov adjust, void* continuation) {
	adjustFov = adjust;
	continueFov = continuation;
}

void bindTickInputBridge(AdjustTickInput adjust, void* continuation) {
	adjustTicks = adjust;
	continueTicks = continuation;
}

void bindMiningProgressBridge(AdjustMiningProgress adjust, void* continuation) {
	adjustMining = adjust;
	continueMining = continuation;
}

void bindCollisionFlagBridge(AdjustCollisionFlag adjust, void* continuation) {
	adjustCollision = adjust;
	continueCollision = continuation;
}

// The retail x86 site is inside PlayScreen's pick routine, not a call entry.
// ESI holds the Level, and ESP+0x54 is the range's last use in this frame.
// Preserve the live FP/SIMD state, registers and flags around the adapter.
__declspec(naked) void cursorLimitDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea edx, [eax + nativeLimitSlot]
		push edx
		push esi
		call dword ptr [adjustCursor]
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueCursor]
	}
}

// At the verified block-action comparison EBX is the native Player, ESI is
// the ItemUseInventoryTransaction, and XMM4 is the stock threshold. The only
// changed CPU state is the scalar threshold; the native comparison still runs.
__declspec(naked) void blockActionLimitDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		mov ecx, [esp + actionDistanceSlot]
		lea edx, [esp + actionLimitSlot]
		push ecx
		push edx
		push esi
		push ebx
		call dword ptr [adjustAction]
		add esp, 16
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueAction]
	}
}

// LevelRendererPlayer returns degrees in XMM0. Adjust only the world-camera
// caller, not the hand-render caller that uses the same FOV method.
__declspec(naked) void cameraFovDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [esp + 160]
		push eax
		push dword ptr [ebp - cameraClientSlot]
		call dword ptr [adjustFov]
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueFov]
	}
}

// ESI is the live Timer. XMM1 holds elapsed seconds multiplied by the
// stock tick rate. Leave the timer itself and vanilla tick cap untouched.
__declspec(naked) void tickInputDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [esp + 176]
		push eax
		push esi
		call dword ptr [adjustTicks]
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueTicks]
	}
}

// EDI is GameMode and XMM1 is the native mining progress delta before it
// is added to the current progress. Leave block/tool state and all checks intact.
__declspec(naked) void miningProgressDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [esp + 176]
		push eax
		push edi
		call dword ptr [adjustMining]
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueMining]
	}
}

// EDI remains Actor; AL is the native HAS_COLLISION result. Adapter may only
// change the low byte of the saved EAX before the original test and branch.
__declspec(naked) void collisionFlagDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea edx, [eax + 28]
		push edx
		push edi
		call dword ptr [adjustCollision]
		add esp, 8
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueCollision]
	}
}

void bindFlyingItemBridge(AdjustFlyingItem adjust, void* continuation) {
	adjustFlyingItem = adjust;
	continueFlyingItem = continuation;
}

// XMM1 is the renderer's transient sample age. The original expiration
// comparison and the following store both use the same adjusted age.
__declspec(naked) void flyingItemDetour() {
	__asm {
		pushfd
		pushad
		mov eax, esp
		sub esp, 544
		and esp, -16
		mov [esp + 512], eax
		fxsave [esp]
		lea eax, [esp + 176]
		push eax
		call dword ptr [adjustFlyingItem]
		add esp, 4
		fxrstor [esp]
		mov esp, [esp + 512]
		popad
		popfd
		jmp dword ptr [continueFlyingItem]
	}
}

}  // namespace Horion::Win32
