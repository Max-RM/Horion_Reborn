#include "Brightness.h"

Brightness::Brightness() : IModule(0, Category::VISUAL, "Adjusts world brightness") {
}

Brightness::~Brightness() {
}

const char* Brightness::getModuleName() {
	return "Brightness";
}

void Brightness::onTick(C_GameMode* gm) {
	if (gammaPtr != nullptr && *gammaPtr != 10)
		*gammaPtr = 10;
}

void Brightness::onEnable() {
	if (gammaPtr != nullptr)
		*gammaPtr = 10;
}

void Brightness::onDisable() {
	if (gammaPtr != nullptr)
		*gammaPtr = 0.5f;
}
