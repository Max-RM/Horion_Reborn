#include "AirFreeze.h"

AirFreeze::AirFreeze() : IModule(0, Category::MOVEMENT, "Freezes vertical movement in air") {
}

AirFreeze::~AirFreeze() {
}

const char* AirFreeze::getModuleName() {
	return ("AirFreeze");
}

void AirFreeze::onTick(C_GameMode* gm) {
	gm->player->velocity = vec3_t(0, 0, 0);
}