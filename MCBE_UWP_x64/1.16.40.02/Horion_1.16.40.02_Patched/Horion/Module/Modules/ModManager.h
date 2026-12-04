#pragma once
#include "Module.h"

// Runtime game patches that used to live in the external AutoModificator.
//
// Every option is an independent byte patch. The module itself is a master
// switch: enabling it applies the checked options, disabling it restores the
// original bytes. AutoBuilder can additionally force the /fill and
// /tickingarea patches while a build is queued, even when this module is off.
class ModManager : public IModule {
private:
	static ModManager* s_instance;

	// Group 1: EPPL and world height/structure limits.
	bool epplPiston = false;      // remove the piston push limit (0C -> FF)
	bool epplAnimation = false;   // piston moving-block animation optimization
	bool structureLimit = false;  // structure block size limits
	bool netherHeight = false;    // Nether build height 256

	// Group 2: command limits.
	bool fillLimit = false;       // /fill volume limit
	bool tickingLimits = false;   // /tickingarea count/area limits
	bool maxPlayers = false;      // /setmaxplayers clamp

	// Group 3: gameplay mods.
	bool brisonWater = false;     // Brison mod: infinite spreading liquids
	bool unlimitedSponges = false;// sponge absorption/64 checks

	// Group 4: portals and villages.
	bool endGateway = false;      // end gateway teleport in any dimension
	bool villageSize = false;     // larger villages

	void syncPatches();
	void syncPatchesLocked();
	bool unitDesired(int unit);

public:
	ModManager();
	~ModManager();

	virtual const char* getModuleName() override;
	virtual void onEnable() override;
	virtual void onDisable() override;
	virtual void onTick(C_GameMode* gm) override;

	// Called by AutoBuilder. They apply/restore the /fill and /tickingarea
	// patches independently of the module's own enabled state, so a build can
	// temporarily exceed the vanilla limits and then fall back to whatever the
	// user selected in this module.
	static void setAutoBuilderFill(bool on);
	static void setAutoBuilderTicking(bool on);

	// True when the signatures for the corresponding patch resolve on this
	// build. AutoBuilder uses this to decide whether it may generate commands
	// above the vanilla limits. Resolving is cached, so repeated calls are cheap.
	static bool isFillPatchAvailable();
	static bool isTickingPatchAvailable();

	// True while the patch is actually applied to the running image.
	static bool isFillPatchActive();
	static bool isTickingPatchActive();
};
