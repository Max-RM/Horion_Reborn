#include "PacketProbe.h"

PacketProbe::PacketProbe() : IModule(0, Category::MISC, "Sends diagnostic packets") {
}

PacketProbe::~PacketProbe() {
}

const char* PacketProbe::getModuleName() {
	return ("PacketProbe");
}

void PacketProbe::onEnable() {
	if (g_Data.getLocalPlayer() == nullptr)
		this->setEnabled(false);
}

void PacketProbe::onTick(C_GameMode* gm) {
	if (g_Data.getLocalPlayer() == nullptr)
		this->setEnabled(false);
}

void PacketProbe::onSendPacket(C_Packet* packet) {
	if (packet->isInstanceOf<PlayerAuthInputPacket>()) {
		PlayerAuthInputPacket* InputPacket = reinterpret_cast<PlayerAuthInputPacket*>(packet);
		InputPacket->pos.x = static_cast<float>(0xFFFFFFFF);
		InputPacket->pos.y = static_cast<float>(0xFFFFFFFF);
		InputPacket->pos.z = static_cast<float>(0xFFFFFFFF);
	} else if (packet->isInstanceOf<C_MovePlayerPacket>()) {
		C_MovePlayerPacket* movePacket = reinterpret_cast<C_MovePlayerPacket*>(packet);
		movePacket->Position.x = static_cast<float>(0xFFFFFFFF);
		movePacket->Position.y = static_cast<float>(0xFFFFFFFF);
		movePacket->Position.z = static_cast<float>(0xFFFFFFFF);
	}
}
