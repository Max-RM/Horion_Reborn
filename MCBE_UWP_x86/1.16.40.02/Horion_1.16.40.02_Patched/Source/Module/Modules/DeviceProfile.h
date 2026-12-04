#pragma once
#include "Module.h"
class DeviceProfile : public IModule {
public:
	DeviceProfile();
	~DeviceProfile();

	int getFakedEditon();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
