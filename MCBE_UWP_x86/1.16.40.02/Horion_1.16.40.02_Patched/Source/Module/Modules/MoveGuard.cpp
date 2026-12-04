#include "MoveGuard.h"

MoveGuard::MoveGuard() : IModule(0, Category::MISC, "Handles movement restrictions") {
}
MoveGuard::~MoveGuard() {
}

const char* MoveGuard::getModuleName() {
	return "MoveGuard";
}