#pragma once
#include "Module.h"
class JumpHeight : public IModule {
public:
	float jumpPower = 1.8f;
	JumpHeight();
	~JumpHeight();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
