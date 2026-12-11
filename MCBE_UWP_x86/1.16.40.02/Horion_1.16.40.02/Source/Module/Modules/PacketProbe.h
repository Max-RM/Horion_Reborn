#pragma once
#include "Module.h"
class PacketProbe : public IModule {
public:
	PacketProbe();
	~PacketProbe();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onSendPacket(C_Packet* packet) override;
	virtual void onEnable() override;
	virtual void onTick(C_GameMode* gm) override;
};
