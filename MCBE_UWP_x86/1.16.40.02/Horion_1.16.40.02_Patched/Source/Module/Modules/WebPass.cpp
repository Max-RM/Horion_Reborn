#include "WebPass.h"

WebPass::WebPass() : IModule(0, Category::MOVEMENT, "Movement inside cobwebs") {
}

WebPass ::~WebPass() {
}

const char* WebPass::getModuleName() {
	return ("WebPass");
}

void WebPass::onTick(C_GameMode* gm) {
	gm->player->web = 0.f;
}
