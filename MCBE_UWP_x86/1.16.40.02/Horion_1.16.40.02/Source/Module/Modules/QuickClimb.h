#pragma once
#include "Module.h"
class QuickClimb : public IModule {
public:
	QuickClimb();
	~QuickClimb();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
