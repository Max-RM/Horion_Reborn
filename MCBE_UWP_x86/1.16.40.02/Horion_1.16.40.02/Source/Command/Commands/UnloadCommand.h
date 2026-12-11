#pragma once
#include "ICommand.h"
class UnloadCommand : public IMCCommand {
public:
	UnloadCommand();
	~UnloadCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
