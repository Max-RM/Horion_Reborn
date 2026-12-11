#include "NativeBuildReach.h"
#include "NativeCamera.h"
#include "NativeClickGui.h"
#include "NativeCombat.h"
#include "NativeConstruction.h"
#include "NativeInventory.h"
#include "NativeLocalView.h"
#include "NativeMisc.h"
#include "NativeMovement.h"
#include "NativePlayerTools.h"
#include "NativeTime.h"
#include "NativeWorldTools.h"

#include "../Common/Diagnostics.h"
#include "../Common/HookLifetime.h"
#include "../Common/ItemSnbt.h"
#include "../Common/SchematicImport.h"
#include "NativeModManager.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

#if !defined(_M_IX86)
#error The McChinaDev profile requires the MSVC x86 ABI.
#endif

namespace Horion::McChinaDev {
namespace Native {

bool matches(const std::uint8_t* base, const Profile::Signature& signature) {
	const auto pattern = signature.bytes;
	const auto count = (pattern.size() + 1) / 3;
	if (!base || pattern.empty() || (pattern.size() + 1) % 3 || signature.rva < Profile::textRva || count > Profile::textRawSize ||
	    signature.rva - Profile::textRva > Profile::textRawSize - count) return false;
	for (std::size_t i = 0; i < count; ++i) {
		if (!Win32::matchesSignatureByte(base[signature.rva + i], pattern[i * 3], pattern[i * 3 + 1])) {
			Win32::Diagnostics::write("Native binding mismatch at RVA 0x%08X (byte %u).", signature.rva, static_cast<unsigned>(i));
			return false;
		}
	}
	return true;
}

bool matchesVirtual(const std::uint8_t* base, std::uint32_t table, std::uint32_t slot, const Profile::Signature& signature) {
	const auto* thunk = Win32::field<const std::uint8_t*>(base + table, 4 * slot);
	const auto rva = reinterpret_cast<std::uintptr_t>(thunk) - reinterpret_cast<std::uintptr_t>(base);
	if (rva < Profile::textRva || rva > Profile::textRva + Profile::textRawSize - 5 || thunk[0] != 0xE9 ||
	    rva + 5 + Win32::field<std::int32_t>(thunk, 1) != signature.rva) {
		Win32::Diagnostics::write("Native slot 0x%X in table 0x%08X does not lead to RVA 0x%08X.", slot, table, signature.rva);
		return false;
	}
	return matches(base, signature);
}

std::string_view stringView(const Win32::GameString* value, std::size_t limit) {
	if (!value || value->capacity < 15 || value->length > value->capacity || value->length > limit) return {};
	const char* bytes = value->capacity < 16 ? value->inlineText : value->heapText;
	return bytes ? std::string_view(bytes, value->length) : std::string_view{};
}

LocalWorld localWorld(const std::uint8_t* base, const void* client) {
	using Win32::field;
	using Win32::hasNativeVtable;
	if (!hasNativeVtable(base, client, Profile::clientInstanceVtable)) return {};
	const auto* gameInterface = field<const std::uint8_t*>(client, Profile::clientGameOffset);
	if (!hasNativeVtable(base, gameInterface, Profile::minecraftGameInterfaceVtable)) return {};
	const auto* game = gameInterface - Profile::minecraftGameInterfaceOffset;
	if (!hasNativeVtable(base, game, Profile::minecraftGameVtable)) return {};
	const auto* server = field<const void*>(game, Profile::localServerOffset);
	if (!hasNativeVtable(base, server, Profile::serverInstanceVtable)) return {};
	const auto* player = field<const void*>(client, Profile::clientPlayerOffset);
	if (!hasNativeVtable(base, player, Profile::localPlayerVtable)) return {};
	return {server, player};
}

void* localPlayerClient(const std::uint8_t* base, const void* player) {
	if (!Win32::hasNativeVtable(base, player, Profile::localPlayerVtable)) return nullptr;
	auto* client = Win32::field<void*>(player, Profile::localPlayerClientOffset);
	return Win32::hasNativeVtable(base, client, Profile::clientInstanceVtable) &&
	       Win32::field<const void*>(client, Profile::clientPlayerOffset) == player ? client : nullptr;
}

std::optional<Win32::Position> actorPosition(const void* player) {
	if (!player) return {};
	const auto pos = Win32::field<Win32::Position>(player, Profile::actorPositionOffset);
	if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return {};
	return pos;
}

const void* clientLevel(const std::uint8_t* base, const void* client) {
	if (!Win32::hasNativeVtable(base, client, Profile::clientInstanceVtable)) return nullptr;
	const auto* game = Win32::field<const void*>(client, Profile::clientMinecraftOffset);
	if (!Win32::hasNativeVtable(base, game, Profile::minecraftVtable)) return nullptr;
	return reinterpret_cast<const void*(__thiscall*)(const void*)>(base + Profile::getClientLevel.rva)(client);
}

const void* minecraftLevel(const std::uint8_t* base, const void* minecraft) {
	if (!Win32::hasNativeVtable(base, minecraft, Profile::minecraftVtable)) return nullptr;
	return reinterpret_cast<const void*(__thiscall*)(const void*)>(base + Profile::getMinecraftLevel.rva)(minecraft);
}

bool isClientLevel(const std::uint8_t* base, const void* level) {
	return Win32::hasNativeVtable(base, level, Profile::clientLevelVtable) || Win32::hasNativeVtable(base, level, Profile::levelVtable);
}

const void* actorRegion(const std::uint8_t* base, const void* actor) {
	const auto* region = actor ? Win32::field<const void*>(actor, Profile::actorRegionOffset) : nullptr;
	return Win32::hasNativeVtable(base, region, Profile::regionVtable) ? region : nullptr;
}

const void* regionDimension(const std::uint8_t* base, const void* region) {
	return Win32::hasNativeVtable(base, region, Profile::regionVtable) ? Win32::field<const void*>(region, Profile::regionDimensionOffset) : nullptr;
}

Win32::BuildContext buildWorld(const std::uint8_t* base, const void* client) {
	const auto local = localWorld(base, client);
	if (!local) return {};
	const auto* level = clientLevel(base, client);
	if (!isClientLevel(base, level)) return {};
	const auto* dimension = regionDimension(base, actorRegion(base, local.player));
	if (!dimension || Win32::field<const void*>(dimension, Profile::dimensionLevelOffset) != level) return {};
	return {level, local.player, Win32::field<int>(dimension, Profile::dimensionIdOffset),
	        actorPosition(local.player).value_or(Win32::Position{}), local.server};
}

const void* hostedLevel(const std::uint8_t* base, const void* localServer) {
	if (!Win32::hasNativeVtable(base, localServer, Profile::serverInstanceVtable)) return nullptr;
	const auto* host = minecraftLevel(base, Win32::field<const void*>(localServer, Profile::serverMinecraftOffset));
	return Win32::hasNativeVtable(base, host, Profile::serverLevelVtable) ? host : nullptr;
}

}  // namespace Native

namespace {

using Win32::GameString;
using Win32::Position;
using Win32::field;
using Win32::hasNativeVtable;
namespace Diagnostics = Win32::Diagnostics;
namespace HookLifetime = Win32::HookLifetime;

using SubmitChat = void(__thiscall*)(void*);
struct GameApi {
	const std::uint8_t* base = nullptr;
	SubmitChat originalSubmitChat = nullptr;
	void(__thiscall* display)(void*, const GameString*, const GameString*) = nullptr;
	Native::GameStrings strings;
	bool coordinates = false;
};

GameApi api;
std::atomic<HMODULE> startupReference{nullptr};
std::atomic<bool> stopping{false};
HANDLE stopSignal = nullptr;
std::atomic<bool> sawChatSubmit{false};
std::atomic<bool> sawUnknownChatController{false};
std::atomic<bool> sawMissingChatFeedback{false};
std::atomic<unsigned> forwardedSamples{0};

void requestUnload(const char* source) {
	stopping.store(true, std::memory_order_release);
	Win32::SchematicImport::stop();
	Win32::NativeModManager::stop();
	NativeBuildReach::stop();
	NativeCamera::stop();
	NativeCombat::stop();
	NativeLocalView::stop();
	NativeMisc::stop();
	NativeMovement::stop();
	NativeTime::stop();
	NativeConstruction::stop();
	NativeInventory::stop();
	NativePlayerTools::stop();
	NativeWorldTools::stop();
	Diagnostics::write("%s: unloading Horion McChinaDev.", source);
	SetEvent(stopSignal);
}

bool updateUnloadChord(bool& armed, bool focused, bool pressed) {
	if (!focused || !pressed) {
		armed = focused;
		return false;
	}
	return std::exchange(armed, false);
}

bool waitForUnload() {
	const DWORD process = GetCurrentProcessId();
	bool armed = false;
	DWORD wait;
	while ((wait = WaitForSingleObject(stopSignal, 16)) == WAIT_TIMEOUT) {
		DWORD owner = 0;
		if (const HWND foreground = GetForegroundWindow()) GetWindowThreadProcessId(foreground, &owner);
		const bool focused = owner == process;
		const bool pressed = focused && GetAsyncKeyState(VK_CONTROL) < 0 && GetAsyncKeyState('L') < 0;
		if (updateUnloadChord(armed, focused, pressed)) {
			requestUnload("Ctrl+L");
			return true;
		}
	}
	return wait == WAIT_OBJECT_0;
}

bool matchesImage(const std::uint8_t* base) {
	if (!base) return false;
	const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < static_cast<LONG>(sizeof(*dos)) ||
	    dos->e_lfanew > static_cast<LONG>(Profile::headerSize - sizeof(IMAGE_NT_HEADERS32)))
		return false;
	const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
	    nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER32) ||
	    nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
		return false;
	Diagnostics::write("Host PE32/x86: timestamp=0x%08lX; SizeOfImage=0x%08lX; entry RVA=0x%08lX.",
	                   nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage, nt->OptionalHeader.AddressOfEntryPoint);
	if (nt->FileHeader.TimeDateStamp != Profile::timestamp || nt->OptionalHeader.SizeOfImage != Profile::imageSize ||
	    nt->OptionalHeader.AddressOfEntryPoint != Profile::entryPoint || nt->OptionalHeader.SizeOfHeaders != Profile::headerSize ||
	    nt->OptionalHeader.ImageBase != Profile::preferredBase ||
	    nt->FileHeader.NumberOfSections == 0 ||
	    static_cast<std::size_t>(dos->e_lfanew) + sizeof(*nt) +
	        sizeof(IMAGE_SECTION_HEADER) * nt->FileHeader.NumberOfSections > Profile::headerSize)
		return false;
	const auto* text = IMAGE_FIRST_SECTION(nt);
	return std::memcmp(text->Name, ".text\0\0", IMAGE_SIZEOF_SHORT_NAME) == 0 &&
	       text->VirtualAddress == Profile::textRva && text->Misc.VirtualSize == Profile::textSize &&
	       text->SizeOfRawData == Profile::textRawSize && (text->Characteristics & IMAGE_SCN_MEM_EXECUTE);
}

void bindStrings() {
	if (Native::matches(api.base, Profile::assignString) && Native::matches(api.base, Profile::destroyString)) {
		api.strings.assign = reinterpret_cast<decltype(api.strings.assign)>(api.base + Profile::assignString.rva);
		api.strings.destroy = reinterpret_cast<decltype(api.strings.destroy)>(api.base + Profile::destroyString.rva);
	}
}

bool bindChatDisplay() {
	if (!api.strings || !Native::matches(api.base, Profile::displayMessage) ||
	    !Native::matchesVirtual(api.base, Profile::clientInstanceVtable, Profile::clientGuiSlot, Profile::getGuiData))
		return false;
	api.display = reinterpret_cast<decltype(api.display)>(api.base + Profile::displayMessage.rva);
	return true;
}

bool bindCoordinates() {
	for (const auto& signature : {Profile::clientFactoryInterface, Profile::clientGameStore, Profile::integratedServerStore,
	                              Profile::actorPositionStore})
		if (!Native::matches(api.base, signature)) return false;
	return Native::matchesVirtual(api.base, Profile::clientInstanceVtable, Profile::clientPlayerSlot, Profile::getLocalPlayer) &&
	       Native::matchesVirtual(api.base, Profile::localPlayerVtable, Profile::actorPositionSlot, Profile::getActorPosition);
}

enum class ChatCommand { None, Diagnose, Help, Unload, Coordinates, Copy, Reach, Nbt, Path, Waypoint, Inventory, Friend, Bind, Unbind, SaveConfig };

struct ReachRequest {
	bool update = false;
	std::optional<float> distance;
};

// Pasted chat and CJK input can use non-ASCII spaces or full-width Latin
// characters. Normalize only for matching our commands, never for forwarding.
std::optional<char> takeCommandChar(std::string_view& text) {
	const auto byte = static_cast<unsigned char>(text.front());
	if (byte < 0x80) {
		text.remove_prefix(1);
		return static_cast<char>(byte);
	}
	if (text.substr(0, 2) == "\xC2\xA0") {
		text.remove_prefix(2);
		return ' ';
	}
	if (text.substr(0, 3) == "\xE3\x80\x80") {
		text.remove_prefix(3);
		return ' ';
	}
	if (byte == 0xEF && text.size() >= 3) {
		const auto middle = static_cast<unsigned char>(text[1]);
		const auto last = static_cast<unsigned char>(text[2]);
		if ((middle == 0xBC || middle == 0xBD) && (last & 0xC0) == 0x80) {
			const int code = ((byte & 0x0F) << 12) | ((middle & 0x3F) << 6) | (last & 0x3F);
			if (code >= 0xFF01 && code <= 0xFF5E) {
				text.remove_prefix(3);
				return static_cast<char>(code - 0xFEE0);
			}
		}
	}
	return {};
}

std::string_view withoutSlash(std::string_view command) {
	if (!command.empty() && command.front() == '/') command.remove_prefix(1);
	if (!command.empty() && command.front() == ' ') command.remove_prefix(1);
	return command;
}

ChatCommand commandWithArgs(std::string_view token) {
	if (token == ".nbt") return ChatCommand::Nbt;
	if (token == ".path" || token == ".joe") return ChatCommand::Path;
	if (token == ".wp" || token == ".waypoint") return ChatCommand::Waypoint;
	if (token == ".inv") return ChatCommand::Inventory;
	if (token == ".friend") return ChatCommand::Friend;
	if (token == ".bind") return ChatCommand::Bind;
	if (token == ".unbind") return ChatCommand::Unbind;
	return ChatCommand::None;
}

ChatCommand chatCommand(std::string_view text, ReachRequest* reach = nullptr, std::string_view* args = nullptr) {
	if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
	std::array<char, 64> buffer{};
	std::size_t used = 0;
	bool space = false;
	while (!text.empty()) {
		const auto decoded = takeCommandChar(text);
		if (!decoded) return ChatCommand::None;
		char ch = *decoded;
		if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
			// Save the original bytes following the command word. SNBT keys and
			// values are case-sensitive and can contain spaces and UTF-8.
			const auto prefix = commandWithArgs(withoutSlash({buffer.data(), used}));
			if (prefix != ChatCommand::None) {
				if (args) *args = text;
				return prefix;
			}
			space = used != 0;
			continue;
		}
		if (used + static_cast<std::size_t>(space) == buffer.size()) return ChatCommand::None;
		if (space) buffer[used++] = ' ';
		space = false;
		if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
		buffer[used++] = ch;
	}
	// The slash key can open the same chat with a slash already in the edit box.
	const auto command = withoutSlash({buffer.data(), used});
	if (const auto prefix = commandWithArgs(command); prefix != ChatCommand::None) return prefix;
	if (command == ".bh diag") return ChatCommand::Diagnose;
	if (command == ".bh unload") return ChatCommand::Unload;
	if (command == ".bh copy") return ChatCommand::Copy;
	if (command == ".config save") return ChatCommand::SaveConfig;
	if (command == ".bh reach") return ChatCommand::Reach;
	if (command.substr(0, 10) == ".bh reach ") {
		const auto value = command.substr(10);
		if (reach) *reach = {true, value == "off" ? std::optional<float>(0.f) : Win32::readReachDistance(value)};
		return ChatCommand::Reach;
	}
	if (command == ".bh" || command.substr(0, 4) == ".bh ") return ChatCommand::Help;
	if (command == ".coords" || command == ".pos") return ChatCommand::Coordinates;
	return ChatCommand::None;
}

void* chatClient(const void* controller) {
	const auto* model = field<const void*>(controller, Profile::chatControllerModelOffset);
	if (!hasNativeVtable(api.base, model, Profile::screenModelVtable)) return nullptr;
	auto* client = field<void*>(model, Profile::screenModelClientOffset);
	return hasNativeVtable(api.base, client, Profile::clientInstanceVtable) ? client : nullptr;
}

void report(void* client, std::string_view message) {
	Diagnostics::write("%.*s", static_cast<int>(message.size()), message.data());
	auto* gui = client ? field<void*>(client, Profile::clientGuiOffset) : nullptr;
	if (!api.display || !hasNativeVtable(api.base, gui, Profile::guiDataVtable)) {
		if (!sawMissingChatFeedback.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("The game's chat feedback could not be verified; see this log for command responses.");
		return;
	}
	const Native::GameText text(api.strings, message);
	const GameString empty{{}, 0, 15};
	api.display(gui, text.get(), &empty);
}

void reportCoordinates(void* client) {
	if (!api.coordinates) return report(client, "[Horion McChinaDev] The local position bindings did not match this EXE.");
	const auto position = Native::actorPosition(Native::localWorld(api.base, client).player);
	if (!position) return report(client, "[Horion McChinaDev] Join a locally hosted world first.");
	char summary[192]{};
	std::snprintf(summary, sizeof(summary), "[Horion McChinaDev] X: %.2f  Y: %.2f  Z: %.2f",
	              static_cast<double>(position->x), static_cast<double>(position->y), static_cast<double>(position->z));
	report(client, summary);
}

void __fastcall onSubmitChat(void* controller, void*) {
	if (stopping.load(std::memory_order_acquire)) return api.originalSubmitChat(controller);
	if (!sawChatSubmit.exchange(true, std::memory_order_relaxed))
		Diagnostics::write("Native chat submit callback reached.");
	if (!hasNativeVtable(api.base, controller, Profile::chatControllerVtable)) {
		if (!sawUnknownChatController.exchange(true, std::memory_order_relaxed))
			Diagnostics::write("Chat submit used a different controller type; forwarded to Minecraft.");
		return api.originalSubmitChat(controller);
	}
	auto* text = reinterpret_cast<GameString*>(static_cast<std::uint8_t*>(controller) + Profile::chatControllerTextOffset);
	constexpr auto chatLimit = Win32::itemSnbtLimit + 128;
	const auto input = Native::stringView(text, UINT32_MAX).substr(0, chatLimit);
	const bool oversized = text->length > chatLimit;
	ReachRequest reach;
	std::string_view args;
	const auto command = chatCommand(input, &reach, &args);
	if (command == ChatCommand::None) {
		if (forwardedSamples.load(std::memory_order_relaxed) < 8 &&
		    forwardedSamples.fetch_add(1, std::memory_order_relaxed) < 8) {
			const auto first = input.find_first_not_of(" \t\r\n");
			const char* prefix = "empty or unreadable";
			if (first != input.npos) {
				const auto byte = static_cast<unsigned char>(input[first]);
				prefix = byte == '.' ? "dot" : byte == '/' ? "slash" : byte >= 0x80 ? "non-ASCII" : "other";
			}
			Diagnostics::write("Chat submit forwarded: length=%u; capacity=%u; prefix=%s.", text->length, text->capacity, prefix);
		}
		return api.originalSubmitChat(controller);
	}
	auto* client = chatClient(controller);
	// The native submit routine clears these same fields. Retain the game's
	// allocation, and consume recognized commands before it routes them.
	char* bytes = text->capacity < 16 ? text->inlineText : const_cast<char*>(text->heapText);
	text->length = 0;
	bytes[0] = '\0';
	try {
		if (command == ChatCommand::Unload) {
			report(client, "[Horion McChinaDev] Unloading.");
		} else if (command == ChatCommand::Help) {
			report(client, "[Horion McChinaDev] Commands: .bh diag, .bh unload, .coords, .bh copy, .bh reach, .nbt, .path, .wp, .inv, .friend, .bind, .unbind, .config save");
		} else if (command == ChatCommand::Coordinates) {
			reportCoordinates(client);
		} else if (command == ChatCommand::Copy) {
			report(client, NativeClickGui::copyLastExport(client));
		} else if (command == ChatCommand::Reach) {
			report(client, NativeClickGui::buildReachCommand(client, reach.update, reach.distance));
		} else if (command == ChatCommand::Nbt) {
			report(client, oversized ? "[NBT] SNBT exceeds the 32 KiB limit." : NativeClickGui::itemCommand(client, args));
		} else if (command == ChatCommand::Path) {
			report(client, oversized ? "[Movement] Path command is too long." : NativeClickGui::pathCommand(client, args));
		} else if (command == ChatCommand::Waypoint) {
			report(client, oversized ? "[Waypoints] Waypoint command is too long." : NativeClickGui::waypointCommand(client, args));
		} else if (command == ChatCommand::Inventory) {
			report(client, oversized ? "[InventoryCleaner] Inventory command is too long." : NativeClickGui::inventoryCommand(client, args));
		} else if (command == ChatCommand::Friend) {
			report(client, oversized ? "[Friends] Friend command is too long." : NativeClickGui::friendCommand(client, args));
		} else if (command == ChatCommand::Bind || command == ChatCommand::Unbind || command == ChatCommand::SaveConfig) {
			report(client, NativeClickGui::settingsCommand(client, args, command == ChatCommand::Unbind, command == ChatCommand::SaveConfig));
		} else {
			report(client, NativeClickGui::available() ? "[Horion McChinaDev] Desktop x86 chat active. ClickGUI: Insert in a local world."
			                                           : "[Horion McChinaDev] Desktop x86 chat active. ClickGUI unavailable.");
			const auto log = Diagnostics::logPath();
			if (!log.empty()) report(client, "[Horion McChinaDev] Log: " + log);
		}
	} catch (...) {
		Diagnostics::write("Error processing a local Horion chat command.");
	}
	if (command == ChatCommand::Unload) requestUnload(".bh unload");
}

void installChatHook() {
	if (!Native::matches(api.base, Profile::submitChat)) return;
	auto* target = const_cast<std::uint8_t*>(api.base + Profile::submitChat.rva);
	void* original = nullptr;
	auto status = HookLifetime::create(target, reinterpret_cast<void*>(&onSubmitChat), &original);
	if (status == MH_OK) {
		api.originalSubmitChat = reinterpret_cast<SubmitChat>(original);
		status = MH_EnableHook(target);
	}
	if (status != MH_OK) {
		Diagnostics::write("Could not install the native chat hook: %s.", MH_StatusToString(status));
		return;
	}
	Diagnostics::write("Native chat submit hook installed. Use .bh diag in the in-game chat (T).");
}

bool detachHooks(HMODULE self) {
	const auto status = MH_DisableHook(MH_ALL_HOOKS);
	if (status != MH_OK && status != MH_ERROR_DISABLED) {
		Diagnostics::write("Could not disable the native hooks: %s.", MH_StatusToString(status));
		return false;
	}
	const auto deadline = GetTickCount64() + 2000;
	do {
		if (HookLifetime::quiescent(self)) return MH_Uninitialize() == MH_OK;
		Sleep(20);
	} while (GetTickCount64() < deadline);
	return false;
}

[[noreturn]] void leaveStartup(HMODULE self) {
	if (stopSignal) CloseHandle(stopSignal);
	Diagnostics::shutdown();
	FreeLibraryAndExitThread(self, 0);
}

DWORD WINAPI initialize(void*) {
	const auto self = startupReference.load(std::memory_order_acquire);
	if (!self) return 0;
	Diagnostics::initialize();
	Diagnostics::write("McChinaDev desktop x86 adapters built %s %s.", __DATE__, __TIME__);
	api.base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
	if (!matchesImage(api.base)) {
		Diagnostics::write("Unsupported McChinaDev image; no hook installed.");
		leaveStartup(self);
	}
	if (reinterpret_cast<std::uintptr_t>(api.base) != Profile::preferredBase) {
		Diagnostics::write("McChinaDev requires the preferred base 0x%08X; loaded at %p. No hook installed.",
		                   Profile::preferredBase, static_cast<const void*>(api.base));
		leaveStartup(self);
	}
	stopSignal = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!stopSignal) {
		Diagnostics::write("Could not create the unload event; no hook installed.");
		leaveStartup(self);
	}
	bindStrings();
	if (!bindChatDisplay()) Diagnostics::write("Native chat feedback unavailable; diagnostics are written to the log.");
	api.coordinates = bindCoordinates();
	Diagnostics::write("Local position binding: %s.", api.coordinates ? "verified" : "unavailable");
	const auto hookStatus = MH_Initialize();
	const bool hooksInitialized = hookStatus == MH_OK;
	if (hooksInitialized) {
		installChatHook();
		if (api.coordinates && api.strings) {
			if (!NativeClickGui::install(api.base, api.strings)) Diagnostics::write("ClickGUI unavailable: native bindings did not install.");
		} else {
			Diagnostics::write("ClickGUI unavailable: local-world or string binding did not match.");
		}
	} else {
		Diagnostics::write("MinHook initialization failed: %s.", MH_StatusToString(hookStatus));
	}
	Diagnostics::write("Ctrl+L is available while the McChinaDev window has focus.");
	while (waitForUnload()) {
		if (NativeClickGui::prepareUnload(api.display != nullptr) && (!hooksInitialized || detachHooks(self))) {
			Diagnostics::write("Horion McChinaDev unloaded.");
			FreeLibrary(self);  // Release the caller's single LoadLibrary reference.
			leaveStartup(self);
		}
		if (!ResetEvent(stopSignal)) break;
		Diagnostics::write("Unload deferred: native cleanup is pending. Release Ctrl+L and press it again to retry.");
	}
	Diagnostics::write("Could not wait for an unload request; DLL retained.");
	return 0;
}

}  // namespace

void Native::showMessage(void* client, std::string_view text) { report(client, text); }

}  // namespace Horion::McChinaDev

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
	if (reason != DLL_PROCESS_ATTACH) return TRUE;
	if (const HANDLE worker = CreateThread(nullptr, 0, &Horion::McChinaDev::initialize, nullptr, 0, nullptr)) {
		// Loader notifications finish before the new thread enters initialize.
		HMODULE self = nullptr;
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(module), &self))
			Horion::McChinaDev::startupReference.store(self, std::memory_order_release);
		else
			OutputDebugStringA("[Horion McChinaDev] Could not retain the DLL for initialization.\n");
		CloseHandle(worker);
	} else {
		OutputDebugStringA("[Horion McChinaDev] Could not start initialization.\n");
	}
	return TRUE;
}
