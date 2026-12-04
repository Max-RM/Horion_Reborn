#include "ItemNbt.h"

#include "Diagnostics.h"
#include "ItemSnbt.h"
#include "NativeAbi.h"
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <type_traits>
#include <utility>

namespace BuildHelper::Win32::ItemNbt {
namespace {

using Destroy = void(__thiscall*)(void*, unsigned);

// Native little-endian StringByteInput and StringByteOutput. The input borrows
// bytes for one call; the output appends to a game-owned GameString buffer.
struct ByteInput {
	const void* table;
	std::uint32_t cursor, size;
	const char* data;
};
struct ByteOutput {
	const void* table;
	GameString* text;
};
static_assert(sizeof(ByteInput) == 16 && offsetof(ByteInput, data) == 12 && sizeof(ByteOutput) == 8);

struct Api {
	const std::uint8_t* base = nullptr;
	void**(__fastcall* makeTag)(void**, std::uint8_t) = nullptr;
	void(__thiscall* loadTag)(void*, ByteInput*) = nullptr;
	void(__thiscall* writeTag)(const void*, ByteOutput*) = nullptr;
	void(__thiscall* destroyString)(GameString*) = nullptr;
	void**(__thiscall* saveStack)(const void*, void**) = nullptr;
	void*(__fastcall* makeStack)(void*, const void*) = nullptr;
	Destroy destroyStack = nullptr;
	bool(__thiscall* emptyStack)(const void*) = nullptr;
	std::uint8_t(__thiscall* maxStack)(const void*) = nullptr;
	bool(__thiscall* creative)(const void*) = nullptr;
	std::uint8_t(__thiscall* permission)(const void*) = nullptr;
	int(__thiscall* inventorySize)(const void*) = nullptr;
	const void*(__thiscall* getItem)(const void*, int) = nullptr;
	void(__thiscall* setItem)(void*, int, const void*, bool) = nullptr;
	void(__thiscall* syncInventory)(void*, bool) = nullptr;
	bool(__thiscall* saveActor)(const void*, void*) = nullptr;
};
Api api;
std::atomic<bool> ready{false};
std::atomic<bool> actorReady{false};

struct Job {
	Target target;
	Operation operation;
	std::string bytes;
	std::promise<Result> reply;
	ULONGLONG expiry;
};
std::mutex jobsMutex;
std::optional<Job> pending;

bool hasVtable(const void* object, std::uint32_t table) {
	return object && field<const void*>(object, 0) == api.base + table;
}

bool slotMatches(std::uint32_t table, std::uint32_t slot, const Profile::Signature& method) {
	return field<const void*>(api.base + table, slot * sizeof(void*)) == api.base + method.rva;
}

struct NativeTag {
	void* pointer = nullptr;
	~NativeTag() {
		if (hasVtable(pointer, Profile::compoundTagVtable))
			field<Destroy>(api.base + Profile::compoundTagVtable, 0)(pointer, 1);  // Heap allocated by Minecraft.
	}
};

struct NativeStack {
	alignas(16) std::array<std::uint8_t, Profile::itemStackSize> storage{};
	void* pointer = nullptr;
	~NativeStack() {
		if (pointer == storage.data() && hasVtable(pointer, Profile::itemStackVtable))
			api.destroyStack(pointer, 0);  // Destroy contents, not the buffer.
	}
};

struct NativeText {
	GameString value{{}, 0, 15};
	~NativeText() { api.destroyString(&value); }
	std::string_view bytes() const {
		if (value.length > value.capacity || value.length > itemNbtLimit)
			return {};
		const auto* data = value.capacity >= 16 ? value.heapText : value.inlineText;
		return data ? std::string_view(data, value.length) : std::string_view{};
	}
};

std::optional<std::string> formatTag(const NativeTag& tag, std::string& error, NbtExport mode = NbtExport::FullCompound) {
	NativeText text;
	ByteOutput output{api.base + Profile::stringByteOutputVtable, &text.value};
	api.writeTag(tag.pointer, &output);
	return decodeItemSnbt(text.bytes(), error, mode);
}

Result exportItem(const void* stack, int slot, NbtExport mode) {
	if (api.emptyStack(stack))
		return {"That slot is empty."};
	NativeTag tag;
	if (api.saveStack(stack, &tag.pointer) != &tag.pointer || !hasVtable(tag.pointer, Profile::compoundTagVtable))
		return {"Minecraft did not return an item compound."};
	std::string error;
	auto snbt = formatTag(tag, error, mode);
	if (!snbt)
		return {std::move(error)};
	return {"Slot " + std::to_string(slot) + (mode == NbtExport::ItemUserTag ? " custom tag exported as SNBT." : " exported as SNBT."),
	        std::move(*snbt)};
}

Result useInventory(void* player, const Job& job) {
	const auto* supplies = field<const void*>(player, Profile::playerInventoryOffset);
	if (!hasVtable(supplies, Profile::playerInventoryVtable))
		return {"The native player inventory is unavailable."};
	auto* inventory = field<void*>(supplies, Profile::backingInventoryOffset);
	if (!hasVtable(inventory, Profile::inventoryVtable))
		return {"The native inventory container is unavailable."};
	int slot = job.target.slot;
	const int size = std::min(api.inventorySize(inventory), 36);
	if (job.operation != Operation::Give) {
		if (slot < 0 || slot >= size)
			return {"That inventory slot is not available."};
		if (job.target.checkSelected && field<int>(supplies, Profile::selectedSlotOffset) != slot)
			return {"Selected slot changed. Try again or specify the slot number."};
	}
	if (isRead(job.operation)) {
		const auto* stack = api.getItem(inventory, slot);
		const auto mode = job.operation == Operation::ReadFull ? NbtExport::FullCompound : NbtExport::ItemUserTag;
		return hasVtable(stack, Profile::itemStackVtable) ? exportItem(stack, slot, mode) : Result{"Unknown native item layout."};
	}
	if (!api.creative(player) || !field<const void*>(player, Profile::playerPermissionsOffset) || api.permission(player) < 1)
		return {"Writing items requires local Creative mode and operator permissions."};

	if (job.operation == Operation::Give) {
		for (slot = 0; slot < size; ++slot) {
			const auto* stack = api.getItem(inventory, slot);
			if (hasVtable(stack, Profile::itemStackVtable) && api.emptyStack(stack))
				break;
		}
		if (slot >= size)
			return {"Inventory is full. No item was replaced or dropped."};
	}

	NativeTag tag;
	if (api.makeTag(&tag.pointer, 10) != &tag.pointer || !hasVtable(tag.pointer, Profile::compoundTagVtable))
		return {"Minecraft could not allocate an item compound."};
	ByteInput input{api.base + Profile::stringByteInputVtable, 0, static_cast<std::uint32_t>(job.bytes.size()), job.bytes.data()};
	api.loadTag(tag.pointer, &input);
	if (input.cursor != input.size)
		return {"Minecraft did not consume the complete item compound."};
	NativeStack item;
	item.pointer = api.makeStack(item.storage.data(), tag.pointer);
	if (item.pointer != item.storage.data() || !hasVtable(item.pointer, Profile::itemStackVtable) || api.emptyStack(item.pointer))
		return {"Minecraft rejected the item or block state in this version."};
	const auto count = field<std::uint8_t>(item.pointer, Profile::stackCountOffset);
	if (!count || count > api.maxStack(item.pointer))
		return {"Count exceeds this item's native stack limit."};
	if (job.operation == Operation::Give) {
		const auto* current = api.getItem(inventory, slot);
		if (!hasVtable(current, Profile::itemStackVtable) || !api.emptyStack(current))
			return {"That inventory slot is no longer empty."};
	}
	api.setItem(inventory, slot, item.pointer, false);
	api.syncInventory(player, slot < 9);
	return {(job.operation == Operation::Give ? "Added item to slot " : "Updated slot ") + std::to_string(slot) + '.'};
}

bool runJob(void* player) {
	std::optional<Job> work;
	{
		const std::lock_guard<std::mutex> lock(jobsMutex);
		if (!available() || !pending)
			return false;
		if (pending->expiry < GetTickCount64()) {
			pending->reply.set_value({"No matching local inventory tick; request expired."});
			pending.reset();
			return false;
		}
		const auto& target = pending->target;
		if (field<const void*>(player, Profile::actorLevelOffset) != target.serverLevel ||
		    field<std::uint64_t>(player, Profile::actorUniqueIdOffset) != target.actorId ||
		    field<int>(player, Profile::playerDimensionOffset) != target.dimension)
			return false;
		work = std::exchange(pending, std::nullopt);
	}
	try {
		work->reply.set_value(useInventory(player, *work));
	} catch (...) {
		Diagnostics::write("Item NBT: native inventory operation threw an exception.");
		work->reply.set_value({"The native inventory operation failed."});
	}
	return true;
}

std::future<Result> failure(std::promise<Result>& reply, std::future<Result> result, std::string error) {
	reply.set_value({std::move(error)});
	return result;
}

}  // namespace

bool available() { return ready.load(std::memory_order_acquire); }
bool serverTick(void* player) { return available() && hasVtable(player, Profile::serverPlayerVtable) && runJob(player); }

bool actorReaderAvailable() { return available() && actorReady.load(std::memory_order_acquire); }

bool bindActorReader(bool (*matches)(const std::uint8_t*, const Profile::Signature&)) {
	if (!available() || !matches(api.base, Profile::makeEntityHit) || !matches(api.base, Profile::actorSaveNbt) ||
	    !slotMatches(Profile::actorVtable, Profile::actorSaveSlot, Profile::actorSaveNbt))
		return false;
	api.saveActor = reinterpret_cast<decltype(api.saveActor)>(api.base + Profile::actorSaveNbt.rva);
	actorReady.store(true, std::memory_order_release);
	return true;
}

std::string readPickedActor(const BuildContext& world) {
	if (!actorReaderAvailable() || !world.level || !world.player || !world.localServer || field<int>(world.level, Profile::hitTypeOffset) != 1)
		return {};
	// Only call this immediately after native picking. Do not retain the raw
	// Actor pointer across frames or move it onto the server thread.
	const auto* actor = field<const void*>(world.level, Profile::hitActorOffset);
	if (!actor || actor == world.player || hasVtable(actor, Profile::remotePlayerVtable) || hasVtable(actor, Profile::localPlayerVtable))
		return {};
	const auto* table = field<const void*>(actor, 0);
	const auto base = reinterpret_cast<std::uintptr_t>(api.base);
	const auto address = reinterpret_cast<std::uintptr_t>(table);
	constexpr auto slot = Profile::actorSaveSlot * sizeof(void*);
	if (address < base + Profile::textRva + Profile::textSize || address - base >= Profile::imageSize - slot - sizeof(void*) ||
	    field<const void*>(table, slot) != api.base + Profile::actorSaveNbt.rva ||
	    field<const void*>(actor, Profile::actorLevelOffset) != world.level)
		return {};
	NativeTag tag;
	if (api.makeTag(&tag.pointer, 10) != &tag.pointer || !hasVtable(tag.pointer, Profile::compoundTagVtable) ||
	    !api.saveActor(actor, tag.pointer))
		return {};
	std::string error;
	auto snbt = formatTag(tag, error);
	return snbt ? std::move(*snbt) : std::string{};
}

void stop() {
	const std::lock_guard<std::mutex> lock(jobsMutex);
	ready.store(false, std::memory_order_release);
	pending.reset();
}

std::optional<Target> capture(const BuildContext& world, std::optional<int> slot) {
	if (!available() || !world.level || !hasVtable(world.player, Profile::localPlayerVtable))
		return std::nullopt;
	const auto* level = hostedLevel(api.base, world.localServer);
	if (!level)
		return std::nullopt;
	const auto actorId = field<std::uint64_t>(world.player, Profile::actorUniqueIdOffset);
	const auto* supplies = field<const void*>(world.player, Profile::playerInventoryOffset);
	if (!actorId || actorId == UINT64_MAX || !hasVtable(supplies, Profile::playerInventoryVtable))
		return std::nullopt;
	const int selected = field<int>(supplies, Profile::selectedSlotOffset);
	return Target{level, actorId, slot.value_or(selected), world.dimension, !slot};
}

std::future<Result> submit(Target target, Operation operation, std::string_view snbt) {
	std::promise<Result> reply;
	auto result = reply.get_future();
	if (!available() || !target.serverLevel || !target.actorId)
		return failure(reply, std::move(result), "No verified local inventory.");
	std::string bytes;
	if (!isRead(operation)) {
		std::string error;
		auto payload = encodeItemSnbt(snbt, error);
		if (!payload)
			return failure(reply, std::move(result), std::move(error));
		bytes = std::move(*payload);
	}
	const std::lock_guard<std::mutex> lock(jobsMutex);
	if (!available())
		return failure(reply, std::move(result), "The item editor is stopping.");
	const auto now = GetTickCount64();
	if (pending && pending->expiry >= now)
		return failure(reply, std::move(result), "The local inventory is busy.");
	if (pending)
		pending->reply.set_value({"No matching local inventory tick; request expired."});
	pending = Job{target, operation, std::move(bytes), std::move(reply), now + 3000};
	return result;
}

bool install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&)) {
	for (const auto& signature : {Profile::serverLevelIndirection, Profile::stackSaveTag, Profile::stackFromTag,
	                              Profile::stackDestroy, Profile::stackMaxCount, Profile::createNbtTag, Profile::loadCompoundTag,
	                              Profile::writeCompoundTag, Profile::stringByteRead, Profile::stringByteWrite, Profile::syncPlayerInventory,
	                              Profile::isCreativePlayer, Profile::getCommandPermission, Profile::getInventoryItem,
	                              Profile::setInventoryItem, Profile::getInventorySize, Profile::isItemStackEmpty, Profile::destroyString}) {
		if (!matches(base, signature)) {
			Diagnostics::write("Item NBT: signature mismatch at RVA %08X.", signature.rva);
			return false;
		}
	}
	api.base = base;
	if (!slotMatches(Profile::serverPlayerVtable, Profile::creativePlayerSlot, Profile::isCreativePlayer) ||
	    !slotMatches(Profile::serverPlayerVtable, Profile::commandPermissionSlot, Profile::getCommandPermission) ||
	    !slotMatches(Profile::serverPlayerVtable, Profile::syncInventorySlot, Profile::syncPlayerInventory) ||
	    !slotMatches(Profile::inventoryVtable, Profile::getInventoryItemSlot, Profile::getInventoryItem) ||
	    !slotMatches(Profile::inventoryVtable, Profile::setInventoryItemSlot, Profile::setInventoryItem) ||
	    !slotMatches(Profile::inventoryVtable, Profile::getInventorySizeSlot, Profile::getInventorySize) ||
	    !slotMatches(Profile::compoundTagVtable, Profile::tagLoadSlot, Profile::loadCompoundTag) ||
	    !slotMatches(Profile::compoundTagVtable, Profile::tagWriteSlot, Profile::writeCompoundTag) ||
	    !slotMatches(Profile::stringByteInputVtable, Profile::stringByteRawSlot, Profile::stringByteRead) ||
	    !slotMatches(Profile::stringByteOutputVtable, Profile::stringByteRawSlot, Profile::stringByteWrite) ||
	    !slotMatches(Profile::itemStackVtable, 0, Profile::stackDestroy)) {
		Diagnostics::write("Item NBT: native vtable mismatch.");
		return false;
	}
	const auto bind = [base](auto& function, const Profile::Signature& signature) {
		function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(base + signature.rva);
	};
	bind(api.makeTag, Profile::createNbtTag);
	bind(api.loadTag, Profile::loadCompoundTag);
	bind(api.writeTag, Profile::writeCompoundTag);
	bind(api.destroyString, Profile::destroyString);
	bind(api.saveStack, Profile::stackSaveTag);
	bind(api.makeStack, Profile::stackFromTag);
	bind(api.destroyStack, Profile::stackDestroy);
	bind(api.emptyStack, Profile::isItemStackEmpty);
	bind(api.maxStack, Profile::stackMaxCount);
	bind(api.creative, Profile::isCreativePlayer);
	bind(api.permission, Profile::getCommandPermission);
	bind(api.inventorySize, Profile::getInventorySize);
	bind(api.getItem, Profile::getInventoryItem);
	bind(api.setItem, Profile::setInventoryItem);
	bind(api.syncInventory, Profile::syncPlayerInventory);
	ready.store(true, std::memory_order_release);
	return true;
}

}  // namespace BuildHelper::Win32::ItemNbt
