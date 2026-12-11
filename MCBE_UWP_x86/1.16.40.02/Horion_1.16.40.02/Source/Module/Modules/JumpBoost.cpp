#include "JumpBoost.h"

JumpBoost::JumpBoost() : IModule('G', Category::MOVEMENT, "Adds extra jumps") {
	registerBoolSetting("Legacy", &legacyMode, legacyMode);
}

JumpBoost::~JumpBoost() {
}

const char* JumpBoost::getModuleName() {
	return ("JumpBoost");
}

void JumpBoost::onTick(C_GameMode* gm) {
	if (legacyMode) {
		gm->player->onGround = true;
		return;
	}
	C_GameSettingsInput* input = g_Data.getClientInstance()->getGameSettingsInput();

	if (input == nullptr)
		return;

	if (GameData::isKeyDown(*input->spaceBarKey) && hasJumped == 0) {
		gm->player->onGround = true;
		hasJumped = 1;
	} else if (!GameData::isKeyDown(*input->spaceBarKey)) {
		hasJumped = 0;
	}
}
