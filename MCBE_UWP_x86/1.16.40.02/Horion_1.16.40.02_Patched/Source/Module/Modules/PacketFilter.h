#pragma once
#include "Module.h"
class PacketFilter : public IModule {
public:
	PacketFilter();
	~PacketFilter();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	bool allowAutoStart() override;
	void onEnable() override;
};
