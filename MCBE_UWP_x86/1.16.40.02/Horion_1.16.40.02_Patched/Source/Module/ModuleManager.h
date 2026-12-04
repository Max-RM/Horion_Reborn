#pragma once

#include <typeinfo>
#include <vector>
#include <optional>
#include <memory>
#include <mutex>
#include <shared_mutex>

#include "../../Memory/GameData.h"

#include "Modules/TargetAssist.h"
#include "Modules/JumpBoost.h"
#include "Modules/AirGlide.h"
#include "Modules/EntityFilter.h"
#include "Modules/AutoArmor.h"
#include "Modules/AutoBuilder.h"
#include "Modules/AutoClicker.h"
#include "Modules/AutoCordsTest.h"
#include "Modules/AutoGapple.h"
#include "Modules/AutoSneak.h"
#include "Modules/AutoSprint.h"
#include "Modules/TotemSwap.h"
#include "Modules/AutoBreak.h"
#include "Modules/HopAssist.h"
#include "Modules/PacketHold.h"
#include "Modules/BowAssist.h"
#include "Modules/VoidGuard.h"
#include "Modules/ChestAssist.h"
#include "Modules/ChestOutline.h"
#include "Modules/AutoLoot.h"
#include "Modules/ClickGuiMod.h"
#include "Modules/Warp.h"
#include "Modules/PacketProbe.h"
#include "Modules/JumpCrit.h"
#include "Modules/CrystalAssist.h"
#include "Modules/HeadRoll.h"
#include "Modules/EntityOutline.h"
#include "Modules/DeviceProfile.h"
#include "Modules/QuickEat.h"
#include "Modules/QuickClimb.h"
#include "Modules/Hover.h"
#include "Modules/DetachedCam.h"
#include "Modules/Brightness.h"
#include "Modules/SlowFall.h"
#include "Modules/JumpHeight.h"
#include "Modules/HitboxTune.h"
#include "Modules/HudModule.h"
#include "Modules/ExtendedBlockReach.h"
#include "Modules/FarInteract.h"
#include "Modules/FastBreak.h"
#include "Modules/InventoryCleaner.h"
#include "Modules/InvMove.h"
#include "Modules/WaterWalk.h"
#include "Modules/Thrust.h"
#include "Modules/MeleeAssist.h"
#include "Modules/MidClick.h"
#include "Modules/Module.h"
#include "Modules/NamePlates.h"
#include "Modules/FallGuard.h"
#include "Modules/FriendFilter.h"
#include "Modules/VelocityTune.h"
#include "Modules/PacketFilter.h"
#include "Modules/SpeedKeep.h"
#include "Modules/WebPass.h"
#include "Modules/AreaBreak.h"
#include "Modules/BlockPass.h"
#include "Modules/Spectator.h"
#include "Modules/RainbowSky.h"
#include "Modules/ReachTune.h"
#include "Modules/AutoBridge.h"
#include "Modules/ChatRepeat.h"
#include "Modules/SprintPlus.h"
#include "Modules/StackLimit.h"
#include "Modules/Step.h"
#include "Modules/TimeChanger.h"
#include "Modules/TimeScale.h"
#include "Modules/AutoPillar.h"
#include "Modules/PathLine.h"
#include "Modules/ClickAssist.h"
#include "Modules/OreHighlight.h"
#include "Modules/NightMode.h"
#include "Modules/SwingAnim.h"
#include "Modules/CubeSlide.h"
#include "Modules/AirFreeze.h"
#include "Modules/Zoom.h"
#include "Modules/Teams.h"
#include "Modules/Nbt.h"
#include "Modules/NbtReadFix.h"
#include "Modules/DamageGuard.h"
#include "Modules/Freelook.h"
#include "Modules/ShakeControl.h"
#include "Modules/MoveGuard.h"
#include "Modules/FollowPathModule.h"
#include "Modules/PaintingGuard.h"
#include "Modules/Waypoints.h"
#include "Modules/WallClimb.h"
#include "Modules/Compass.h"
#include "Modules/Minimap.h"
#include "Modules/VanillaPlus.h"

#ifdef _DEBUG
#include "Modules/PacketLogger.h"
#include "Modules/TestModule.h"
#endif


class ModuleManager {
private:
	GameData* gameData;
	std::vector<std::shared_ptr<IModule>> moduleList;
	bool initialized = false;
	std::shared_mutex moduleListMutex;

public:
	~ModuleManager();
	ModuleManager(GameData* gameData);
	void initModules();
	void disable();
	void onLoadConfig(void* conf);
	void onSaveConfig(void* conf);
	void onTick(C_GameMode* gameMode);
	void onAttack(C_Entity* attackedEnt);

	void onKeyUpdate(int key, bool isDown);
	void onPreRender(C_MinecraftUIRenderContext* renderCtx);
	void onPostRender(C_MinecraftUIRenderContext* renderCtx);
	void onLevelRender();
	void onMove(C_MoveInputHandler* handler);
	void onSendPacket(C_Packet*);

	std::shared_lock<std::shared_mutex> lockModuleList() { return std::shared_lock(this->moduleListMutex); }
	std::unique_lock<std::shared_mutex> lockModuleListExclusive() { return std::unique_lock(this->moduleListMutex); }
	
	std::shared_mutex* getModuleListLock() { return &this->moduleListMutex; }

	bool isInitialized() { return initialized; };
	std::vector<std::shared_ptr<IModule>>* getModuleList();

	int getModuleCount();
	int getEnabledModuleCount();

	/*
	 *	Use as follows: 
	 *		IModule* mod = moduleMgr.getModule<NoKnockBack>(); 
	 *	Check for nullptr directly after that call, as Hooks::init is called before ModuleManager::initModules !	
	 */
	template <typename TRet>
	TRet* getModule() {
		if (!isInitialized())
			return nullptr;
		auto lock = this->lockModuleList();
		for (auto pMod : moduleList) {
			if (auto pRet = dynamic_cast<typename std::remove_pointer<TRet>::type*>(pMod.get())){
				
				return pRet;
			}
		}
		return nullptr;
	};

	// Dont Use this functions unless you absolutely need to. The function above this one works in 99% of cases
	std::optional<std::shared_ptr<IModule>> getModuleByName(const std::string name) {
		if (!isInitialized())
			return nullptr;
		std::string nameCopy = name;
		std::transform(nameCopy.begin(), nameCopy.end(), nameCopy.begin(), ::tolower);
		
		auto lock = this->lockModuleList();
		for (std::vector<std::shared_ptr<IModule>>::iterator it = this->moduleList.begin(); it != this->moduleList.end(); ++it) {
			std::shared_ptr<IModule> mod = *it;
			std::string modNameCopy = mod->getRawModuleName();
			std::transform(modNameCopy.begin(), modNameCopy.end(), modNameCopy.begin(), ::tolower);
			if (modNameCopy == nameCopy)
				return std::optional<std::shared_ptr<IModule>>(mod);
		}
		return std::optional<std::shared_ptr<IModule>>();
	}
};

extern ModuleManager* moduleMgr;
