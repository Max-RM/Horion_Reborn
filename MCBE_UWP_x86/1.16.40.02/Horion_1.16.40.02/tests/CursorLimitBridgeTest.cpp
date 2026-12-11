#include "../Horion/Win32/CursorLimitBridge.h"
#include "../Horion/Win32/GameProfile.h"
#include "../Horion/Win32/HookLifetime.h"

#include <cstdint>
#include <iostream>

using Horion::Win32::bindCursorLimitBridge;
using Horion::Win32::cursorLimitDetour;
using Horion::Win32::bindBlockActionLimitBridge;
using Horion::Win32::blockActionLimitDetour;
using Horion::Win32::bindCameraFovBridge;
using Horion::Win32::cameraFovDetour;
using Horion::Win32::bindTickInputBridge;
using Horion::Win32::tickInputDetour;
using Horion::Win32::bindMiningProgressBridge;
using Horion::Win32::miningProgressDetour;
using Horion::Win32::bindCollisionFlagBridge;
using Horion::Win32::collisionFlagDetour;
using Horion::Win32::bindFlyingItemBridge;
using Horion::Win32::flyingItemDetour;
namespace HookLifetime = Horion::Win32::HookLifetime;
namespace Profile = Horion::Win32::Profile;

namespace {

int confirmedLevel;
int confirmedActor, confirmedAction;
enum { limitSlot = Profile::cursorLimitStackOffset, callerSlot = limitSlot - 4 };
enum { cameraClientSlot = Profile::cameraClientFrameOffset };

struct Sample {
	float range;
	std::uint32_t xmm2, flags;
	const void* level;
};

void __cdecl changeLimit(const void* level, float* limit) noexcept {
	if (level == &confirmedLevel)
		*limit = 32.f;
	__asm {
		xorps xmm2, xmm2
		clc
	}
}

__declspec(naked) void readNativeLimit() {
	__asm {
		movss xmm0, [esp + limitSlot]
		ret
	}
}

// The call's return address takes the place of four bytes of the retail stack.
__declspec(naked) void sampleFrame(const void*, float, std::uint32_t, Sample*) {
	__asm {
		push ebp
		mov ebp, esp
		push esi
		sub esp, 96
		mov esi, [ebp + 8]
		mov eax, [ebp + 12]
		mov [esp + callerSlot], eax
		movd xmm2, [ebp + 16]
		stc
		call cursorLimitDetour
		mov eax, [ebp + 20]
		movss [eax], xmm0
		movd [eax + 4], xmm2
		pushfd
		pop ecx
		mov [eax + 8], ecx
		mov [eax + 12], esi
		add esp, 96
		pop esi
		pop ebp
		ret
	}
}

struct ActionSample {
	float limit, squared;
	std::uint32_t flags;
	const void* actor;
	const void* action;
};

void __cdecl changeActionLimit(const void* actor, const void* action, float* limit, float squared) noexcept {
	if (actor == &confirmedActor && action == &confirmedAction && squared == 256.f && *limit == 12.5f)
		*limit = 32.f;
	__asm {
		xorps xmm3, xmm3
		xorps xmm4, xmm4
		clc
	}
}

__declspec(naked) void returnToTest() {
	__asm { ret }
}

__declspec(naked) void sampleActionFrame(const void*, const void*, float, float, ActionSample*) {
	__asm {
		push ebp
		mov ebp, esp
		push esi
		push ebx
		mov ebx, [ebp + 8]
		mov esi, [ebp + 12]
		movss xmm4, [ebp + 16]
		movss xmm3, [ebp + 20]
		stc
		call blockActionLimitDetour
		mov eax, [ebp + 24]
		movss [eax], xmm4
		movss [eax + 4], xmm3
		pushfd
		pop ecx
		mov [eax + 8], ecx
		mov [eax + 12], ebx
		mov [eax + 16], esi
		pop ebx
		pop esi
		pop ebp
		ret
	}
}

void __cdecl updateScalar(const void* object, float* scalar) noexcept {
	if (object == &confirmedActor)
		*scalar *= .5f;
	__asm {
		xorps xmm2, xmm2
		clc
	}
}

__declspec(naked) void sampleCameraFrame(const void*, float, std::uint32_t, Sample*) {
	__asm {
		push ebp
		mov ebp, esp
		sub esp, cameraClientSlot
		mov eax, [ebp + 8]
		mov [ebp - cameraClientSlot], eax
		movss xmm0, [ebp + 12]
		movd xmm2, [ebp + 16]
		stc
		call cameraFovDetour
		mov eax, [ebp + 20]
		movss [eax], xmm0
		movd [eax + 4], xmm2
		pushfd
		pop ecx
		mov [eax + 8], ecx
		mov esp, ebp
		pop ebp
		ret
	}
}

using Entry = void(*)();
__declspec(naked) void sampleXmm1Frame(const void*, float, std::uint32_t, Sample*, Entry) {
	__asm {
		push ebp
		mov ebp, esp
		push esi
		mov esi, [ebp + 8]
		movss xmm1, [ebp + 12]
		movd xmm2, [ebp + 16]
		stc
		call dword ptr [ebp + 24]
		mov eax, [ebp + 20]
		movss [eax], xmm1
		movd [eax + 4], xmm2
		pushfd
		pop ecx
		mov [eax + 8], ecx
		pop esi
		pop ebp
		ret
	}
}

void sampleTimerFrame(const void* timer, float elapsed, std::uint32_t marker, Sample* result) {
	sampleXmm1Frame(timer, elapsed, marker, result, &tickInputDetour);
}

void __cdecl scaleItemAge(float* age) noexcept {
	*age *= 6.f;
	__asm {
		xorps xmm2, xmm2
		clc
	}
}

__declspec(naked) void sampleMiningFrame(const void*, float, std::uint32_t, Sample*) {
	__asm {
		push ebp
		mov ebp, esp
		push edi
		mov edi, [ebp + 8]
		movss xmm1, [ebp + 12]
		movd xmm2, [ebp + 16]
		stc
		call miningProgressDetour
		mov eax, [ebp + 20]
		movss [eax], xmm1
		movd [eax + 4], xmm2
		pushfd
		pop ecx
		mov [eax + 8], ecx
		pop edi
		pop ebp
		ret
	}
}

struct CollisionSample {
	std::uint32_t eax, xmm2, flags;
	const void* actor;
	std::uint32_t branch;
	float real;
};

void __cdecl adjustCollision(const void* actor, unsigned* eax) noexcept {
	if (actor == &confirmedActor) *eax &= ~0xFFu;
	__asm {
		xorps xmm2, xmm2
		fldz
		clc
	}
}

// The retail hook site starts with TEST AL, AL, a short JNZ to a
// destination outside the patch, and a six-byte fall-through LEA.
__declspec(naked) void nativeCollision() {
	__asm {
		test al, al
		_emit 0x75
		_emit 0x09
		lea ecx, [edi + 0x130]
		xor edx, edx
		ret
		mov edx, 1
		ret
	}
}

__declspec(naked) void sampleCollisionFrame(const void*, std::uint32_t, CollisionSample*, Entry) {
	__asm {
		push ebp
		mov ebp, esp
		push edi
		mov edi, [ebp + 8]
		mov eax, [ebp + 12]
		mov ecx, 0x41a00000
		movd xmm2, ecx
		fld1
		stc
		call dword ptr [ebp + 20]
		mov ecx, [ebp + 16]
		mov [ecx], eax
		movd [ecx + 4], xmm2
		pushfd
		pop eax
		mov [ecx + 8], eax
		mov [ecx + 12], edi
		mov [ecx + 16], edx
		fstp dword ptr [ecx + 20]
		pop edi
		pop ebp
		ret
	}
}

}  // namespace

int main() {
	bindCursorLimitBridge(&changeLimit, reinterpret_cast<void*>(&readNativeLimit));
	Sample local{}, unrelated{};
	constexpr std::uint32_t marker = 0x41a00000;
	sampleFrame(&confirmedLevel, 5.7f, marker, &local);
	sampleFrame(nullptr, 5.7f, marker, &unrelated);
	if (local.range != 32.f || unrelated.range != 5.7f || local.level != &confirmedLevel || unrelated.level ||
	    local.xmm2 != marker || unrelated.xmm2 != marker || !(local.flags & 1) || !(unrelated.flags & 1)) {
		std::cerr << "The cursor bridge did not preserve the original stack, level, SIMD value, or flags.\n";
		return 1;
	}
	bindBlockActionLimitBridge(&changeActionLimit, reinterpret_cast<void*>(&returnToTest));
	ActionSample host{}, guest{};
	sampleActionFrame(&confirmedActor, &confirmedAction, 12.5f, 256.f, &host);
	sampleActionFrame(nullptr, &confirmedAction, 12.5f, 256.f, &guest);
	if (host.limit != 32.f || guest.limit != 12.5f || host.squared != 256.f || guest.squared != 256.f ||
	    host.actor != &confirmedActor || guest.actor || host.action != &confirmedAction || guest.action != &confirmedAction ||
	    !(host.flags & 1) || !(guest.flags & 1)) {
		std::cerr << "The action bridge did not preserve the original arguments, SIMD values, or flags.\n";
		return 1;
	}
	bindCameraFovBridge(&updateScalar, reinterpret_cast<void*>(&returnToTest));
	bindTickInputBridge(&updateScalar, reinterpret_cast<void*>(&returnToTest));
	bindMiningProgressBridge(&updateScalar, reinterpret_cast<void*>(&returnToTest));
	for (const auto sample : {&sampleCameraFrame, &sampleTimerFrame, &sampleMiningFrame}) {
		Sample scoped{}, other{};
		sample(&confirmedActor, 30.f, marker, &scoped);
		sample(nullptr, 30.f, marker, &other);
		if (scoped.range != 15.f || other.range != 30.f || scoped.xmm2 != marker || other.xmm2 != marker ||
		    !(scoped.flags & 1) || !(other.flags & 1)) {
			std::cerr << "A camera, timer or mining bridge did not preserve the native register state.\n";
			return 1;
		}
	}

	bindFlyingItemBridge(&scaleItemAge, reinterpret_cast<void*>(&returnToTest));
	Sample pickup{};
	sampleXmm1Frame(nullptr, .125f, marker, &pickup, &flyingItemDetour);
	if (pickup.range != .75f || pickup.xmm2 != marker || !(pickup.flags & 1)) {
		std::cerr << "The pickup bridge must adjust XMM1 without changing the other registers or flags.\n";
		return 1;
	}

	constexpr std::uint32_t enabled = 0x12345601, disabled = 0x12345600;
	CollisionSample collision{}, vanilla{};
	bindCollisionFlagBridge(&adjustCollision, reinterpret_cast<void*>(&returnToTest));
	sampleCollisionFrame(&confirmedActor, enabled, &collision, &collisionFlagDetour);
	sampleCollisionFrame(nullptr, enabled, &vanilla, &collisionFlagDetour);
	if (collision.eax != disabled || vanilla.eax != enabled || collision.actor != &confirmedActor || vanilla.actor ||
	    collision.xmm2 != marker || vanilla.xmm2 != marker || collision.real != 1.f || vanilla.real != 1.f ||
	    !(collision.flags & 1) || !(vanilla.flags & 1)) {
		std::cerr << "The collision bridge must preserve EDI, upper EAX, x87, SIMD and flags.\n";
		return 1;
	}
	void* trampoline = nullptr;
	auto* branch = reinterpret_cast<void*>(&nativeCollision);
	if (MH_Initialize() != MH_OK || HookLifetime::create(branch, reinterpret_cast<void*>(&collisionFlagDetour), &trampoline) != MH_OK) {
		std::cerr << "MinHook did not accept the retail-shaped collision site.\n";
		return 1;
	}
	bindCollisionFlagBridge(&adjustCollision, trampoline);
	if (MH_EnableHook(branch) != MH_OK) return 1;
	sampleCollisionFrame(&confirmedActor, enabled, &collision, &nativeCollision);
	sampleCollisionFrame(nullptr, enabled, &vanilla, &nativeCollision);
	if (MH_DisableHook(branch) != MH_OK || MH_Uninitialize() != MH_OK ||
	    collision.branch != 0 || vanilla.branch != 1 || collision.eax != disabled || vanilla.eax != enabled) {
		std::cerr << "The relocated collision check did not take the original branches for the saved AL.\n";
		return 1;
	}
}
