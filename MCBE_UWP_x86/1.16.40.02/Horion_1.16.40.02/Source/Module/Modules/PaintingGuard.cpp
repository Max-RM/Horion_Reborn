#include "PaintingGuard.h"

PaintingGuard::PaintingGuard() : IModule(0, Category::MISC, "Painting stability guard") {
}

PaintingGuard::~PaintingGuard() {
}

const char* PaintingGuard::getModuleName() {
	return ("PaintingGuard");
}