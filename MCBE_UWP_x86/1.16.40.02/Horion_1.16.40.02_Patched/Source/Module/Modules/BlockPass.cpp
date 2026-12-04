#include "BlockPass.h"

BlockPass::BlockPass() : IModule('I', Category::MOVEMENT, "Movement through blocks") {
}

BlockPass::~BlockPass() {
}

const char* BlockPass::getModuleName() {
	return ("BlockPass");
}

void BlockPass::onTick(C_GameMode* gm) {
	gm->player->aabb.upper.y = gm->player->aabb.lower.y;
}

void BlockPass::onDisable() {
	if (g_Data.getLocalPlayer() != nullptr)
		g_Data.getLocalPlayer()->aabb.upper.y += 1.8f;
}
