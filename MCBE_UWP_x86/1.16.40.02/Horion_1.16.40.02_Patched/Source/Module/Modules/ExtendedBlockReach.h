#pragma once
#include "Module.h"

// Safe wrapper around SDK calls that may differ between builds.
unsigned long long ebrLocalServerLevelSafe(C_ClientInstance* client);

#if 0
// ---------------------------------------------------------------------------------------
// TEMP DIAGNOSTICS (disabled; set #if 1 to re-enable together with the blocks in the .cpp
// and Hooks.cpp). A handshake block the external watcher script finds through the order
// of the fields. Layout is fixed on purpose: the watcher reads it with ReadProcessMemory.
// ---------------------------------------------------------------------------------------
#pragma pack(push, 8)
struct EbrDiagBlock {
	char magic[8];                     // "EBRDIAG1"
	unsigned int version;              // 1
	unsigned int enabled;              // module state
	unsigned long long module;         // ExtendedBlockReach*
	unsigned long long serverAddr;     // &serverReach
	unsigned long long localAddr;      // &localReach
	unsigned long long client;         // C_ClientInstance*
	unsigned long long localSrvLvl;    // getLocalServerLevel()
	unsigned long long inMultiplayer;  // isInMultiplayerGame()
	unsigned long long hookCalls;      // how often getPickRange reached the hook
	unsigned long long srvCalls;       // branch: remote server value used
	unsigned long long locCalls;       // branch: local value used
	unsigned long long argA2Mode;      // *(int*)a2 - input mode passed by the game
	unsigned long long argA3;          // third argument (isVR?)
	unsigned long long updates;        // diag refresh counter
	float serverValue;
	float localValue;
	float lastReturned;                // what the hook gave back
	float vanillaReturn;               // what the original getPickRange returned
	float maxTargetDist;               // furthest block the crosshair ever picked
	float lastWriteMs;
	unsigned long long patchState;     // 1 = placement-limit patch active
	unsigned long long patchResult;    // 0 = ok, 0xDEAD = wrong build, 0xBAD = write failed
};
#pragma pack(pop)

extern EbrDiagBlock g_ebrDiag;

// Both vtable slots below are untested in this build, so they are called through SEH.
unsigned long long ebrInMultiplayerSafe(C_ClientInstance* client);
#endif

class ExtendedBlockReach : public IModule {
private:
	// Remote servers validate the interaction distance themselves, so keep this in a
	// range they still accept. Local worlds are simulated in our own process and use
	// this very same function on the server side, so they can take a much bigger value.
	float serverReach = 7.f;
	float localReach = 7.f;
#if 0
	unsigned long long lastDiagWrite = 0;
#endif

public:
	ExtendedBlockReach();
	~ExtendedBlockReach();

	float getBlockReach();
#if 0
	void updateDiag(bool force = false);
	void onEnable() override;
#endif
	void onTick(C_GameMode* gm) override;
	void onDisable() override;
	inline float getServerReach() { return serverReach; };
	inline float getLocalReach() { return localReach; };
	inline void setBlockReach(float reach) { serverReach = reach; localReach = reach; };
	// Inherited via IModule
	virtual const char* getModuleName() override;
};
