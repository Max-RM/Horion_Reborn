#pragma once
#include "Module.h"
class SpeedKeep : public IModule {
private:
	uint8_t* opcode = 0;
	uint8_t* opcode1 = 0;

public:
	SpeedKeep();
	~SpeedKeep();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onEnable() override;
	virtual void onDisable() override;
};
