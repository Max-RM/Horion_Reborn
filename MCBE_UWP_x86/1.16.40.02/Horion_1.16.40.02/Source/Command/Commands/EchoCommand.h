#pragma once
#include "ICommand.h"
class EchoCommand : public IMCCommand {
public:
	EchoCommand();
	~EchoCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
