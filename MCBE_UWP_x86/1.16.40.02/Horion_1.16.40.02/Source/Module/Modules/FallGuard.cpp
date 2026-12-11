#include "FallGuard.h"

FallGuard::FallGuard() : IModule(VK_NUMPAD3, Category::MOVEMENT, "Handles fall damage") {
}

FallGuard::~FallGuard() {
}

const char* FallGuard::getModuleName() {
	return ("FallGuard");
}

void FallGuard::onSendPacket(C_Packet* packet) {
	if (g_Data.getLocalPlayer() != nullptr && g_Data.getLocalPlayer()->fallDistance > 2.f) {
		if (packet->isInstanceOf<C_MovePlayerPacket>()) {
			C_MovePlayerPacket* movePacket = reinterpret_cast<C_MovePlayerPacket*>(packet);
			movePacket->onGround = true;
		} else if (packet->isInstanceOf<C_ActorFallPacket>()) {
			C_ActorFallPacket* fallPacket = reinterpret_cast<C_ActorFallPacket*>(packet);
			fallPacket->fallDistance = 0.f;
		}
	}
}
