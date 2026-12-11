#include "ExtendedBlockReach.h"

#include <Windows.h>
#include "../../../Utils/Utils.h"
#if 0
#include <cstdio>
#include "../../../Utils/Logger.h"
#endif

// Some SDK calls below are not exercised on every build, so they are wrapped in SEH
// instead of taking the game down if a vtable slot differs.
unsigned long long ebrLocalServerLevelSafe(C_ClientInstance* client) {
	if (client == nullptr)
		return 0;
	__try {
		return (unsigned long long)client->getLocalServerLevelPtr();
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return ~0ull;
	}
}

#if 0
// TEMP DIAGNOSTICS (disabled; set #if 1 to re-enable together with the blocks in the
// header and Hooks.cpp).
EbrDiagBlock g_ebrDiag = {{'E', 'B', 'R', 'D', 'I', 'A', 'G', '1'}, 1};

unsigned long long ebrInMultiplayerSafe(C_ClientInstance* client) {
	if (client == nullptr)
		return 0;
	__try {
		return client->isInMultiplayerGame() ? 1ull : 0ull;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return ~0ull;
	}
}
#endif

// ---------------------------------------------------------------------------------------
// Local-world block placement distance.
//
// The client checks the distance to the clicked block inside GameMode::useItemOn
// (vtable[23] on 1.16.40.02; the index differs on other builds) with three inline
// "jbe" branches (7.0 / 12.0 / 40.0 limits). The known-good static byte patch turns
// takes the "allowed" branch. There is no clean function to hook here (the checks are
// inline), so we write the same three bytes at runtime, only while the module is on
// and we host the world ourselves, and restore them when the module is turned off.
//
// The sites are located by wildcard signatures instead of hardcoded offsets, so the
// same DLL keeps working on other builds of the same code base (e.g. 1.16.20.03).
// The branch byte itself is a wildcard, so a signature still matches when that byte
// is already 0xEB. If any signature is missing, nothing is written at all.
// ---------------------------------------------------------------------------------------
namespace {
	const int kPlacementSiteCount = 3;

	// Resolved addresses of the branch byte (jbe/jmp) of each distance check.
	unsigned long long g_placementSite[kPlacementSiteCount] = {0, 0, 0};
	// Byte each site had when it was resolved (0x76 normally, 0xEB if the exe was
	// already statically patched), so disabling restores the correct value and a
	// retry never mistakes our own patch for a static one.
	unsigned char g_placementOriginal[kPlacementSiteCount] = {0x76, 0x76, 0x76};
	bool g_placementSitesResolved = false;
	bool g_placementSitesValid = false;

	bool g_placementPatched = false;
	unsigned long long g_placementPatchResult = 0; // 0 ok, 0xDEAD wrong build, 0xBAD write failed

	bool ebrSetByte(unsigned long long address, unsigned char from, unsigned char to) {
		unsigned char* ptr = reinterpret_cast<unsigned char*>(address);
		if (*ptr == to)
			return true; // already in the wanted state
		if (*ptr != from)
			return false;

		DWORD oldProtect = 0;
		if (!VirtualProtect(ptr, 1, PAGE_EXECUTE_READWRITE, &oldProtect))
			return false;
		*ptr = to;
		VirtualProtect(ptr, 1, oldProtect, &oldProtect);
		FlushInstructionCache(GetCurrentProcess(), ptr, 1);
		return true;
	}

	bool ebrResolvePlacementSites() {
		if (g_placementSitesResolved)
			return g_placementSitesValid;

		g_placementSitesResolved = true;
		g_placementSitesValid = false;

		// 1) cmpss xmm0, xmm4 ; jbe ... ; cmovne ...
		uintptr_t site1 = FindSignature("F3 0F 51 C3 0F 2F C4 ?? 0F 45 84 FF 75 0A BB 07 00 00 00");
		// 2) comiss xmm2, [rip+..] ; jbe ... ; test sil, sil ; je ...
		uintptr_t site2 = FindSignature("0F 2F 15 ?? ?? ?? ?? ?? 09 40 84 F6 0F 84");
		// 3) movss xmm0, [rip+..] ; comiss xmm6, xmm0 ; jbe ... ; test sil, sil ; je ...
		uintptr_t site3 = FindSignature("F3 0F 10 05 ?? ?? ?? ?? 0F 2F F0 ?? 09 40 84 F6 0F 84");

		if (site1 == 0 || site2 == 0 || site3 == 0) {
			g_placementPatchResult = 0xDEADull;
			return false;
		}

		g_placementSite[0] = (unsigned long long)site1 + 7;  // jbe/jmp byte
		g_placementSite[1] = (unsigned long long)site2 + 7;  // jbe/jmp byte
		g_placementSite[2] = (unsigned long long)site3 + 11; // jbe/jmp byte

		// Remember the pristine bytes before writing anything. Anything other than
		// jbe/jmp means the code around the signature is not what we expect.
		for (int i = 0; i < kPlacementSiteCount; i++) {
			unsigned char cur = *reinterpret_cast<unsigned char*>(g_placementSite[i]);
			if (cur != 0x76 && cur != 0xEB) {
				g_placementPatchResult = 0xDEADull;
				return false;
			}
			g_placementOriginal[i] = cur;
		}

		g_placementSitesValid = true;
		return true;
	}

	// Returns 1 when the patch is active, 0 when it is off, 0xDEAD/0xBAD on failure.
	unsigned long long ebrApplyPlacementPatch(bool enable) {
		if (g_placementPatched == enable) {
			g_placementPatchResult = 0;
			return enable ? 1ull : 0ull;
		}

		if (!ebrResolvePlacementSites()) {
			g_placementPatchResult = 0xDEADull;
			return 0xDEADull;
		}

		for (int i = 0; i < kPlacementSiteCount; i++) {
			if (g_placementOriginal[i] == 0xEB)
				continue; // exe already carries the static patch, leave it alone
			if (!ebrSetByte(g_placementSite[i], enable ? 0x76 : 0xEB, enable ? 0xEB : 0x76)) {
				g_placementPatchResult = 0xBADull;
				return 0xBADull;
			}
		}

		g_placementPatched = enable;
		g_placementPatchResult = 0;
		return enable ? 1ull : 0ull;
	}
} // namespace

#if 0
static void ebrWriteDiagFile(const EbrDiagBlock& d) {
	static char path[320] = {0};
	if (path[0] == 0) {
		try {
			std::wstring roam = Logger::GetRoamingFolderPath();
			sprintf_s(path, 320, "%S\\ebr_diag.txt", roam.c_str());
		} catch (...) {
			return;
		}
	}

	FILE* f = nullptr;
	if (fopen_s(&f, path, "w") != 0 || f == nullptr)
		return;

	fprintf(f,
	        "EBRDIAG1 v=%u pid=%u struct=%llX module=%llX srvAddr=%llX locAddr=%llX\n"
	        "enabled=%u client=%llX localSrvLvl=%llX inMultiplayer=%llX\n"
	        "server=%.3f local=%.3f lastReturned=%.3f vanilla=%.3f maxTargetDist=%.2f\n"
	        "hookCalls=%llu srvCalls=%llu locCalls=%llu argMode=%llu argA3=%llu updates=%llu\n"
	        "patchState=%llu patchResult=%llX\n",
	        d.version, GetCurrentProcessId(), (unsigned long long)&d, d.module, d.serverAddr,
	        d.localAddr, d.enabled, d.client, d.localSrvLvl, d.inMultiplayer, d.serverValue,
	        d.localValue, d.lastReturned, d.vanillaReturn, d.maxTargetDist, d.hookCalls,
	        d.srvCalls, d.locCalls, d.argA2Mode, d.argA3, d.updates, d.patchState, d.patchResult);

	fclose(f);
}
#endif

ExtendedBlockReach::ExtendedBlockReach() : IModule(0, Category::PLAYER, "Extended reach for placing/breaking blocks (local worlds up to 200)") {
	// Used while connected to a remote server. The server has the final word here, going
	// too high just makes the block update get rolled back.
	this->registerFloatSetting(std::string("server reach"), &this->serverReach, this->serverReach, 7, 20);
	// Used while we host the world ourselves (single player / LAN host). The local server
	// runs in this same process and asks this same function, so any value will be accepted.
	this->registerFloatSetting(std::string("local reach"), &this->localReach, this->localReach, 7, 200);
}

ExtendedBlockReach::~ExtendedBlockReach() {
}

const char* ExtendedBlockReach::getModuleName() {
	return ("ExtendedBlockReach");
}

#if 0
void ExtendedBlockReach::onEnable() {
	g_ebrDiag.maxTargetDist = 0.f;
	g_ebrDiag.hookCalls = 0;
	g_ebrDiag.srvCalls = 0;
	g_ebrDiag.locCalls = 0;
	updateDiag(true);
}

void ExtendedBlockReach::updateDiag(bool force) {
	unsigned long long now = GetTickCount64();
	if (!force && now - lastDiagWrite < 100)
		return;
	lastDiagWrite = now;

	C_ClientInstance* client = g_Data.getClientInstance();

	g_ebrDiag.module = (unsigned long long)this;
	g_ebrDiag.enabled = isEnabled() ? 1u : 0u;
	g_ebrDiag.serverAddr = (unsigned long long)&serverReach;
	g_ebrDiag.localAddr = (unsigned long long)&localReach;
	g_ebrDiag.serverValue = serverReach;
	g_ebrDiag.localValue = localReach;
	g_ebrDiag.client = (unsigned long long)client;
	if (client != nullptr) {
		g_ebrDiag.localSrvLvl = ebrLocalServerLevelSafe(client);
		g_ebrDiag.inMultiplayer = ebrInMultiplayerSafe(client);
	}
	g_ebrDiag.lastWriteMs = (float)now;
	g_ebrDiag.patchState = g_placementPatched ? 1ull : 0ull;
	g_ebrDiag.patchResult = g_placementPatchResult;
	g_ebrDiag.updates++;

	ebrWriteDiagFile(g_ebrDiag);
}
#endif

void ExtendedBlockReach::onDisable() {
	ebrApplyPlacementPatch(false);
#if 0
	updateDiag(true);
#endif
}

void ExtendedBlockReach::onTick(C_GameMode* gm) {
	C_ClientInstance* client = g_Data.getClientInstance();

	// The placement-distance check only makes sense to lift when this client hosts the
	// world. On a remote server the value is validated there and would just be rejected.
	unsigned long long localLevel = ebrLocalServerLevelSafe(client);
	bool wantPatch = localLevel != 0 && localLevel != ~0ull;
	ebrApplyPlacementPatch(wantPatch);

#if 0
	C_LocalPlayer* player = g_Data.getLocalPlayer();
	if (client != nullptr && player != nullptr) {
		PointingStruct* ps = client->getPointerStruct();
		if (ps != nullptr) {
			vec3_ti block = ps->block;
			if (!(block == vec3_ti(0, 0, 0))) {
				float dist = player->getPos()->dist(block.toFloatVector());
				if (dist > 0.f && dist < 1000.f && dist > g_ebrDiag.maxTargetDist)
					g_ebrDiag.maxTargetDist = dist;
			}
		}
	}
	updateDiag();
#endif
}

float ExtendedBlockReach::getBlockReach() {
	C_ClientInstance* client = g_Data.getClientInstance();

	// getLocalServerLevel() only returns a level when the current world is hosted by us.
	// In a remote multiplayer game there is no local server, so keep the conservative value.
	unsigned long long localLevel = ebrLocalServerLevelSafe(client);
	if (localLevel == 0 || localLevel == ~0ull) {
#if 0
		g_ebrDiag.srvCalls++;
		updateDiag();
#endif
		return serverReach;
	}

#if 0
	g_ebrDiag.locCalls++;
	updateDiag();
#endif
	return localReach;
}
