#pragma once
#include "Module.h"
class InvMove : public IModule {
private:
	bool keyPressed = false;

public:
	InvMove();
	~InvMove();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
