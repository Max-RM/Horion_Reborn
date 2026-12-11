#include "JumpCrit.h"

JumpCrit::JumpCrit() : IModule(0, Category::COMBAT, "Times jumps for critical hits") {
}

JumpCrit::~JumpCrit() {
}

const char* JumpCrit::getModuleName() {
	return ("JumpCrit");
}

void JumpCrit::onSendPacket(C_Packet* packet) {
	if (packet->isInstanceOf<C_MovePlayerPacket>() && g_Data.getLocalPlayer() != nullptr) {
		C_MovePlayerPacket* movePacket = reinterpret_cast<C_MovePlayerPacket*>(packet);
		movePacket->onGround = false;
	}
}
