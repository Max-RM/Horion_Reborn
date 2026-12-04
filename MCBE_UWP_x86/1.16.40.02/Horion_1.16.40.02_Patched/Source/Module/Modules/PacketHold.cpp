#include "PacketHold.h"

PacketHold::PacketHold() : IModule(0, Category::MISC, "Buffers outgoing packets before sending") {
}

PacketHold::~PacketHold() {
	this->getMovePlayerPacketHolder()->clear();
	this->getPlayerAuthInputPacketHolder()->clear();
}

const char* PacketHold::getModuleName() {
	return ("PacketHold");
}

void PacketHold::onTick(C_GameMode* gm) {
	gm->player->fallDistance = 0.f;
}
