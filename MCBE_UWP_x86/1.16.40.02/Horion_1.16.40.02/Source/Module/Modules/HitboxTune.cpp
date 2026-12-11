#include "HitboxTune.h"

HitboxTune::HitboxTune() : IModule(0, Category::COMBAT, "Adjusts entity hitbox size") {
	this->registerFloatSetting("Height", &this->height, this->height, 1.8f, 10);
	this->registerFloatSetting("Width", &this->width, this->width, 0.6f, 10);
}

HitboxTune::~HitboxTune() {
}

const char* HitboxTune::getModuleName() {
	return ("HitboxTune");
}

void findTarget(C_Entity* currentEntity, bool isRegularEntitie) {
	static auto hitboxMod = moduleMgr->getModule<HitboxTune>();
	
	if (currentEntity == g_Data.getLocalPlayer())  // Skip Local player
		return;

	if (currentEntity == 0)
		return;

	if (currentEntity->timeSinceDeath > 0 || currentEntity->damageTime >= 7)
		return;

	if (!Target::isValidTarget(currentEntity))
		return;

	float dist = (*currentEntity->getPos()).dist(*g_Data.getLocalPlayer()->getPos());

	if (dist < hitboxMod->range) {
		currentEntity->width = hitboxMod->width;
		currentEntity->height = hitboxMod->height;
	}
	
}

void HitboxTune::onTick(C_GameMode* gm) {
	g_Data.forEachEntity(findTarget);
}
