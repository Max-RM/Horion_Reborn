#include "ReachTune.h"

#include <Windows.h>
#include "../../../Utils/Logger.h"
#include "../../../Utils/Utils.h"

ReachTune::ReachTune() : IModule(0, Category::COMBAT, "Adjusts interaction range") {
	this->registerFloatSetting("Range Value", &this->reachValue, this->reachValue, 3.f, 7.f);
}

ReachTune::~ReachTune() {
}

const char* ReachTune::getModuleName() {
	return ("ReachTune");
}

void ReachTune::onTick(C_GameMode* gm) {
	if (reachPtr != 0) {
		*reachPtr = reachValue;
	}
}

void ReachTune::onEnable() {
	static uintptr_t sigOffset = 0x0;
	if (sigOffset == 0x0) {

		if (g_Data.getVersion() == GAMEVERSION::g_1_16_0)
			sigOffset = FindSignature("F3 0F 10 05 ? ? ? ? 0F 2F F8 76");
		else
			sigOffset = FindSignature("F3 0F 10 05 ? ? ? ? 44 0F 2F E8 76 0B");

		if (sigOffset != 0x0) {
			int offset = *reinterpret_cast<int*>((sigOffset + 4));  // Get Offset from code
			reachPtr = reinterpret_cast<float*>(sigOffset + offset + 8);
			originalReach = *reachPtr;
		}
	}
	if (!VirtualProtect(reachPtr, sizeof(float), PAGE_EXECUTE_READWRITE, &oldProtect)) {
#ifdef _DEBUG
		logF("couldnt unprotect memory send help");
		__debugbreak();
#endif
	}
}

void ReachTune::onDisable() {
	*reachPtr = originalReach;
	if (reachPtr != 0)
		VirtualProtect(reachPtr, sizeof(float), oldProtect, &oldProtect);
}
