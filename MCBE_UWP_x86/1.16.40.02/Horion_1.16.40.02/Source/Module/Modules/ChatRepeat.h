#pragma once
#include "Module.h"

class ChatRepeat : public IModule {
private:
	int Odelay = 0;
	bool bypass = true;
	int delay = 2;
	std::string message = "BuildHelper - the best minecraft bedrock utility mod - BuildHelperbeta.club";

public:
	ChatRepeat();
	~ChatRepeat();

	inline std::string& getMessage() { return message; };
	inline int& getDelay() { return delay; };
	inline bool& getBypass() { return bypass; };

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
