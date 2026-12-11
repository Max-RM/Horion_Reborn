#pragma once
#include "ICommand.h"
class FallTestCommand : public IMCCommand {
public:
	FallTestCommand();
	~FallTestCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
