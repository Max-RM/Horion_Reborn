#include "ShakeControl.h"
ShakeControl::~ShakeControl() {
}
ShakeControl::ShakeControl() : IModule(0, Category::VISUAL, "Controls camera shake") {
}
const char* ShakeControl::getModuleName() {
	return "ShakeControl";
}
