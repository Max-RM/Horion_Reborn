#include "PacketFilter.h"

PacketFilter::PacketFilter() : IModule(VK_NUMPAD7, Category::MISC, "Filters outgoing packets") {
}

PacketFilter::~PacketFilter() {
}

const char* PacketFilter::getModuleName() {
	return ("PacketFilter");
}
bool PacketFilter::allowAutoStart() {
	return false;
}
void PacketFilter::onEnable() {
	if(!g_Data.isInGame())
		this->setEnabled(false);
}
