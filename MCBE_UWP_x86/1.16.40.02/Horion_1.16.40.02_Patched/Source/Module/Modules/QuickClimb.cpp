#include "QuickClimb.h"

QuickClimb::QuickClimb() : IModule(0, Category::MOVEMENT, "Speeds up ladder climbing") {
}

QuickClimb::~QuickClimb() {
}

const char* QuickClimb::getModuleName() {
	return ("QuickClimb");
}
