#include "SwingAnim.h"

SwingAnim::SwingAnim() : IModule(0, Category::PLAYER, "Controls swing animation") {
}

SwingAnim::~SwingAnim() {
}

const char* SwingAnim::getModuleName() {
	return ("SwingAnim");
}