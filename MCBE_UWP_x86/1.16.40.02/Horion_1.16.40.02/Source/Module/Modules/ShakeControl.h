#pragma once
#include "Module.h"

class ShakeControl : public IModule{
public:
	ShakeControl();
	~ShakeControl();
	const char* getModuleName() override;
};
