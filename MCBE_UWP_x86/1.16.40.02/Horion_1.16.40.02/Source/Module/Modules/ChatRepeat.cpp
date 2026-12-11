#include "ChatRepeat.h"
#include "../../../Utils/Utils.h"

ChatRepeat::ChatRepeat() : IModule(0, Category::MISC, "Repeats chat messages") {
	registerIntSetting("delay", &this->delay, this->delay, 1, 10);
	registerBoolSetting("bypass", &this->bypass, this->bypass);
}

ChatRepeat::~ChatRepeat() {
}

const char* ChatRepeat::getModuleName() {
	return ("ChatRepeat");
}

void ChatRepeat::onTick(C_GameMode* gm) {
	Odelay++;
	if (Odelay > delay * 20) {
		C_TextPacket textPacket;
		textPacket.message.setText(bypass ? (message + " | " + Utils::randomString(8)) : message);
		textPacket.sourceName.setText(g_Data.getLocalPlayer()->getNameTag()->getText());
		textPacket.xboxUserId = std::to_string(g_Data.getLocalPlayer()->getUserId());
		g_Data.getClientInstance()->loopbackPacketSender->sendToServer(&textPacket);
		Odelay = 0;
	}
}
