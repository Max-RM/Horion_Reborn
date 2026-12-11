#pragma once
#include "Module.h"
class HeadRoll : public IModule {
private:
	int counter = 0;
	bool epicStroke = false;
	bool packetMode = false;

public:
	HeadRoll();
	~HeadRoll();

	// Inherited via IModule
	virtual void onTick(C_GameMode* gm) override;
	virtual const char* getModuleName() override;
};
