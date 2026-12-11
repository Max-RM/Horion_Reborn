#include "FastBreak.h"

FastBreak::FastBreak() : IModule(VK_NUMPAD4, Category::WORLD, "Speeds up block breaking") {
}

FastBreak::~FastBreak() {
}

const char* FastBreak::getModuleName() {
	return ("FastBreak");
}
