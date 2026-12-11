#include "DamageGuard.h"

DamageGuard::DamageGuard() : IModule(0, Category::MISC, "Handles health regeneration") {
	registerIntSetting("regen delay", &this->regendelay, this->regendelay, 1, 20);
	registerIntSetting("regen value", &this->regenvalue, this->regenvalue, 1, 20);
}

DamageGuard::~DamageGuard() {
}

const char* DamageGuard::getModuleName() {
	return "DamageGuard";
}

void DamageGuard::onTick(C_GameMode* gm) {
	delay++;
	if (delay >= regendelay) {
		delay = 0;
		gm->player->causeFallDamage((float) regenvalue);
	}
}

void DamageGuard::onSendPacket(C_Packet* p) {
	if (p->isInstanceOf<C_MovePlayerPacket>()) {
		C_MovePlayerPacket* movePacket = reinterpret_cast<C_MovePlayerPacket*>(p);
		movePacket->onGround = true;
	} else if (p->isInstanceOf<C_ActorFallPacket>()) {
		C_ActorFallPacket* fallPacket = reinterpret_cast<C_ActorFallPacket*>(p);
		fallPacket->fallDistance = 0.f;
	}
}
