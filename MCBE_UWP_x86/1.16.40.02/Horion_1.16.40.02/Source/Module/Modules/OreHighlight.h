#pragma once
#include "Module.h"
class OreHighlight : public IModule {
public:
	OreHighlight();
	~OreHighlight();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
