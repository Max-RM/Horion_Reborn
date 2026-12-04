#pragma once

#include "../../DrawUtils.h"
#include "Module.h"

class FallGuard : public IModule {
public:
	FallGuard();
	~FallGuard();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onSendPacket(C_Packet* packet) override;
};
