#pragma once
#include "Module.h"

class FastBreak : public IModule {
public:
	FastBreak();
	~FastBreak();
	// Inherited via IModule
	virtual const char* getModuleName() override;
};
