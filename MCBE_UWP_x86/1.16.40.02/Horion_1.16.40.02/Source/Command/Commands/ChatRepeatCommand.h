#pragma once
#include "ICommand.h"
#include <sstream>

class ChatRepeatCommand : public IMCCommand {
public:
	ChatRepeatCommand();
	~ChatRepeatCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
