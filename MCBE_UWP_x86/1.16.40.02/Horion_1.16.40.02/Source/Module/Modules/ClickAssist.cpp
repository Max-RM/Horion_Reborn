#include "ClickAssist.h"

#include "../../../Utils/Target.h"

ClickAssist::ClickAssist() : IModule(0, Category::COMBAT, "Assists with timed clicks") {
	this->registerIntSetting("delay", &this->delay, this->delay, 0, 20);
}

ClickAssist::~ClickAssist() {
}

const char* ClickAssist::getModuleName() {
	return ("ClickAssist");
}
void ClickAssist::onTick(C_GameMode* gm) {
	C_LocalPlayer* localPlayer = g_Data.getLocalPlayer();
	C_Entity* target = g_Data.getClientInstance()->getPointerStruct()->entityPtr;
	
	Odelay++;
	if (target != 0 && Odelay >= delay) {
		if (!Target::isValidTarget(target))
			return;

		if (!moduleMgr->getModule<SwingAnim>()->isEnabled()) 
			localPlayer->swingArm();
		gm->attack(target);

		Odelay = 0;
	}
}
