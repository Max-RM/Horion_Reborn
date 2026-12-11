#pragma once
#include "Module.h"
class DamageGuard : public IModule {
private:
	int regendelay = 5;
	int regenvalue = 5;
	int delay = 0;

public:
	DamageGuard();
	~DamageGuard();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onSendPacket(C_Packet* p) override;
};
