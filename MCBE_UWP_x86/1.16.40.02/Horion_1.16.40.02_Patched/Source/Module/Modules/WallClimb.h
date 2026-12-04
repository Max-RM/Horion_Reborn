#pragma once
#include "Module.h"
class WallClimb : public IModule {
private:
	float speed = 0.6f;
	bool dontOvershoot = true;

public:
	WallClimb();
	~WallClimb();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onMove(C_MoveInputHandler* input) override;
};
