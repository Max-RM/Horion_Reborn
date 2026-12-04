#include "OreHighlight.h"

OreHighlight::OreHighlight() : IModule(VK_NUMPAD6, Category::VISUAL, "Highlights selected blocks") {
}

OreHighlight::~OreHighlight() {
}

const char* OreHighlight::getModuleName() {
	return ("OreHighlight");
}
