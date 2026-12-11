#include "SlowFall.h"

SlowFall::SlowFall() : IModule(0, Category::MOVEMENT, "Slow falling movement") {
	this->registerFloatSetting("value", &this->glideMod, this->glideMod, -2, 1);
}

SlowFall::~SlowFall() {
}

const char* SlowFall::getModuleName() {
	if (isEnabled()) {
		static char modName[30];  // This is kinda ghetto rn, there should be a better way to make this...
		sprintf_s(modName, 30, "SlowFall [%.2f]", glideModEffective);
		return modName;
	} else
		return ("SlowFall");
}

void SlowFall::onTick(C_GameMode* gm) {
	glideModEffective = glideMod;
	C_GameSettingsInput* input = g_Data.getClientInstance()->getGameSettingsInput();

	if (g_Data.canUseMoveKeys()) {
		if (GameData::isKeyDown(*input->spaceBarKey))
			glideModEffective += 0.2f;
		if (GameData::isKeyDown(*input->sneakKey))
			glideModEffective -= 0.2f;
	}
	gm->player->velocity.y = glideModEffective;
}

const char* SlowFall::getRawModuleName() {
	return "SlowFall";
}
