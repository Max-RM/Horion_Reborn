#pragma once
#include "ICommand.h"

class CommandBlockCommand : public IMCCommand {
public:
	CommandBlockCommand();
	~CommandBlockCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
