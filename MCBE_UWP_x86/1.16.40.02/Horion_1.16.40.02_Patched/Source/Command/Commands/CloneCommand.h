#pragma once
#include "ICommand.h"

class CloneCommand : public IMCCommand {
public:
	CloneCommand();
	~CloneCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
