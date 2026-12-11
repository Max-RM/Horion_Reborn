#pragma once
#include "Module.h"
class SwingAnim : public IModule {
public:
	SwingAnim();
	~SwingAnim();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
