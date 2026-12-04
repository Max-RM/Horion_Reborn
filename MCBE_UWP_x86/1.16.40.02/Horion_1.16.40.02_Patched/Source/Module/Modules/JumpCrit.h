#pragma once
#include "Module.h"
class JumpCrit : public IModule {
public:
	JumpCrit();
	~JumpCrit();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onSendPacket(C_Packet* packet) override;
};
