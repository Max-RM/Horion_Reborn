#pragma once

#include "BuildCommands.h"
#include "GameProfile.h"

#include <future>

namespace BuildHelper::Win32::ItemNbt {

enum class Operation { ReadFull, ReadTag, Replace, Give };

constexpr bool isRead(Operation operation) {
	return operation == Operation::ReadFull || operation == Operation::ReadTag;
}

struct Target {
	const void* serverLevel = nullptr;
	std::uint64_t actorId = 0;
	int slot = -1;
	int dimension = 0;
	bool checkSelected = false;
};

struct Result {
	std::string message;
	std::string snbt;
};

bool install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&));
bool available();
bool serverTick(void* player);
void stop();
bool bindActorReader(bool (*matches)(const std::uint8_t*, const Profile::Signature&));
bool actorReaderAvailable();
std::string readPickedActor(const BuildContext& world);
std::optional<Target> capture(const BuildContext& world, std::optional<int> slot = {});
std::future<Result> submit(Target target, Operation operation, std::string_view snbt = {});

}  // namespace BuildHelper::Win32::ItemNbt
