#include "AutoBuilder.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdio.h>
#include <string>
#include <utility>
#include <vector>

#include <Windows.h>

#include "../ModuleManager.h"
#include "../../DrawUtils.h"
#include "../../../Utils/Logger.h"
#include "../../../Utils/Utils.h"

static constexpr long long FILL_LIMIT = 32768;  // Bedrock /fill block limit
static constexpr int TICKING_CELL = 96;         // safe ticking area edge
static constexpr int MAX_TICKING_AREAS = 10;    // Bedrock area limit per dimension

// ---------------------------------------------------------------- diagnostics
// Append-only log next to the game's roaming data. Every line is flushed and
// closed immediately, so the last line survives a hard crash. A vectored
// exception handler records the fault address and the last reached step, while
// SEH wrappers keep a fault inside the click path or the native command sender
// from killing the whole process.
static char g_abLogPath[MAX_PATH * 2] = {0};
static volatile LONG g_abLogLock = 0;
static char g_abLastStep[256] = "not started";
static volatile LONG g_abVehCount = 0;
static PVOID g_abVehHandle = nullptr;

static void abWriteLine(const char* text) {
	FILE* f = nullptr;
	if (fopen_s(&f, g_abLogPath, "a") != 0 || f == nullptr)
		return;

	SYSTEMTIME st;
	GetLocalTime(&st);
	fprintf(f, "[%02u:%02u:%02u.%03u tid=%lu] %s\n", st.wHour, st.wMinute, st.wSecond,
	        st.wMilliseconds, (unsigned long)GetCurrentThreadId(), text);
	fflush(f);
	fclose(f);
}

static void abLog(const char* fmt, ...) {
	if (g_abLogPath[0] == 0 || fmt == nullptr)
		return;
	if (InterlockedCompareExchange(&g_abLogLock, 1, 0) != 0)
		return;

	char msg[1024];
	va_list args;
	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);

	abWriteLine(msg);
	InterlockedExchange(&g_abLogLock, 0);
}

static void abStep(const char* fmt, ...) {
	char msg[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(msg, sizeof(msg), fmt, args);
	va_end(args);

	strncpy_s(g_abLastStep, msg, _TRUNCATE);
	abLog("STEP %s", msg);
}

static void abInitLogPath() {
	if (g_abLogPath[0] != 0)
		return;

	try {
		std::wstring roam = Logger::GetRoamingFolderPath();
		sprintf_s(g_abLogPath, "%S\\autobuilder_log.txt", roam.c_str());
	} catch (...) {
		char tmp[MAX_PATH] = {0};
		DWORD n = GetTempPathA(MAX_PATH, tmp);
		if (n == 0 || n >= MAX_PATH)
			return;
		sprintf_s(g_abLogPath, "%sautobuilder_log.txt", tmp);
	}
}

__declspec(noinline) static int abSehFilter(void* exceptionInfo, const char* where) {
	PEXCEPTION_POINTERS info = reinterpret_cast<PEXCEPTION_POINTERS>(exceptionInfo);
	DWORD code = 0;
	void* address = nullptr;
	if (info != nullptr && info->ExceptionRecord != nullptr) {
		code = info->ExceptionRecord->ExceptionCode;
		address = info->ExceptionRecord->ExceptionAddress;
	}

	uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Minecraft.Windows.exe"));
	unsigned long long offset = reinterpret_cast<uintptr_t>(address) >= moduleBase
	                                ? (unsigned long long)(reinterpret_cast<uintptr_t>(address) - moduleBase)
	                                : 0ull;

	char msg[512];
	sprintf_s(msg, "SEH caught in %s: code=0x%08X addr=%p exeOffset=0x%llX lastStep=%s", where,
	          code, address, offset, g_abLastStep);
	abLog("%s", msg);
	return EXCEPTION_EXECUTE_HANDLER;
}

typedef bool(__fastcall* AbSenderFn)(void*, void*);

__declspec(noinline) static bool abCallSenderRaw(AbSenderFn fn, void* self, void* command, int* faulted) {
	*faulted = 0;
	__try {
		return fn(self, command);
	} __except (abSehFilter(GetExceptionInformation(), "native command sender")) {
		*faulted = 1;
		return false;
	}
}

static LONG NTAPI abVehHandler(PEXCEPTION_POINTERS info) {
	if (info == nullptr || info->ExceptionRecord == nullptr)
		return EXCEPTION_CONTINUE_SEARCH;

	DWORD code = info->ExceptionRecord->ExceptionCode;
	// Benign control-flow exceptions: C++ EH, debug prints, thread naming, breakpoints.
	if (code == 0xE06D7363 || code == 0x40010006 || code == 0x406D1388 || code == 0x80000003)
		return EXCEPTION_CONTINUE_SEARCH;

	if (InterlockedIncrement(&g_abVehCount) > 256)
		return EXCEPTION_CONTINUE_SEARCH;

	void* address = info->ExceptionRecord->ExceptionAddress;
	uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Minecraft.Windows.exe"));
	unsigned long long offset = reinterpret_cast<uintptr_t>(address) >= moduleBase
	                                ? (unsigned long long)(reinterpret_cast<uintptr_t>(address) - moduleBase)
	                                : 0ull;

	char moduleName[MAX_PATH] = "unknown";
	HMODULE owner = nullptr;
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                       reinterpret_cast<LPCSTR>(address), &owner) && owner != nullptr) {
		char full[MAX_PATH] = {0};
		if (GetModuleFileNameA(owner, full, MAX_PATH) > 0) {
			const char* slash = strrchr(full, '\\');
			strncpy_s(moduleName, slash != nullptr ? slash + 1 : full, _TRUNCATE);
		}
	}

	abLog("VEH code=0x%08X addr=%p module=%s exeOffset=0x%llX lastStep=%s", code, address,
	      moduleName, offset, g_abLastStep);
	return EXCEPTION_CONTINUE_SEARCH;
}


AutoBuilder::AutoBuilder()
	: IModule(0, Category::WORLD, "Builds lines and cuboids with /fill and /setblock") {
	registerTextSetting("Block length", &blockLengthText, blockLengthText);
	registerIntSetting("Repeat", &repeat, repeat, 1, 1000);
	registerTextSetting("Repeat text", &repeatText, repeatText);
	registerIntSetting("Gap", &gap, gap, 0, 64);

	registerBoolSetting("Sticky mode", &stickyMode, stickyMode);
	registerBoolSetting("Lock direction", &lockDirection, lockDirection);
	registerBoolSetting("Vertical direction", &verticalDirection, verticalDirection);

	registerTextSetting("Block", &blockText, blockText);
	registerBoolSetting("Use block data", &useBlockData, useBlockData);
	registerIntSetting("Block data", &blockData, blockData, 0, 255);

	registerBoolSetting("Undo hotkeys", &undoHotkeys, undoHotkeys);
	registerBoolSetting("Undo", &undoButton, false);
	registerBoolSetting("Redo", &redoButton, false);
	registerBoolSetting("Reset buffer", &resetBuffer, false);

	registerBoolSetting("Ticking area", &useTickingArea, useTickingArea);
	registerBoolSetting("Probe far end", &probeFarEnd, probeFarEnd);
	registerIntSetting("Commands/tick", &commandsPerTick, commandsPerTick, 1, 20);

	registerBoolSetting("Render selection", &renderSelection, renderSelection);
	registerFloatSetting("Render alpha", &renderAlpha, renderAlpha, 0.05f, 1.0f);
}

AutoBuilder::~AutoBuilder() {
	if (g_abVehHandle != nullptr) {
		RemoveVectoredExceptionHandler(g_abVehHandle);
		g_abVehHandle = nullptr;
	}
}

const char* AutoBuilder::getModuleName() {
	return "AutoBuilder";
}

void AutoBuilder::chat(const char* fmt, ...) {
	C_GuiData* gui = g_Data.getGuiData();
	if (gui == nullptr || fmt == nullptr)
		return;

	char buffer[1024];
	va_list args;
	va_start(args, fmt);
	vsprintf_s(buffer, sizeof(buffer), fmt, args);
	va_end(args);

	gui->displayClientMessageF("%s", buffer);
}

std::string AutoBuilder::trim(const std::string& text) const {
	size_t begin = text.find_first_not_of(" \t\r\n");
	if (begin == std::string::npos)
		return "";
	size_t end = text.find_last_not_of(" \t\r\n");
	return text.substr(begin, end - begin + 1);
}

std::string AutoBuilder::normalizeBlockId(std::string name) const {
	name = trim(name);
	if (name.empty())
		return "";

	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	// Block items expose their block as "item.wool", blocks as "tile.stone"
	// and some builds as "minecraft:stone". 1.16.40 command arguments take the
	// bare block id ("golden_rail", "sandstone"), so strip every wrapper.
	if (name.rfind("item.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("tile.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("minecraft:", 0) == 0)
		name = name.substr(10);

	if (name.empty())
		return "";

	// Multi-token input ("wool 1") is passed through as raw arguments.
	return name;
}

std::string AutoBuilder::posToString(const vec3_ti& pos) const {
	return std::to_string(pos.x) + " " + std::to_string(pos.y) + " " + std::to_string(pos.z);
}

// Parses a positive integer typed by the user. There is no gameplay limit:
// the only guard is a technical one so a typo cannot allocate gigabytes.
static int abParsePositive(const std::string& text, int fallback) {
	try {
		long long value = std::stoll(text);
		if (value < 1) value = 1;
		if (value > 1000000) value = 1000000;
		return static_cast<int>(value);
	} catch (...) {
		return fallback < 1 ? 1 : fallback;
	}
}

int AutoBuilder::effectiveRepeat() const {
	std::string text = trim(repeatText);
	int fallback = repeat;
	if (fallback < 1) fallback = 1;
	if (!text.empty())
		return abParsePositive(text, fallback);
	return fallback;
}

int AutoBuilder::effectiveBlockLength() const {
	std::string text = trim(blockLengthText);
	int fallback = blockLength;
	if (fallback < 1) fallback = 1;
	if (!text.empty())
		return abParsePositive(text, fallback);
	return fallback;
}

int AutoBuilder::lineLength() const {
	long long r = effectiveRepeat();
	long long bl = effectiveBlockLength();
	long long g = std::max(0, std::min(64, gap));
	long long total = r * bl + (r - 1) * g;
	if (total < 0) total = 0;
	if (total > 1000000) total = 1000000;
	return static_cast<int>(total);
}

std::string AutoBuilder::effectiveBlock() const {
	std::string custom = trim(blockText);
	if (!custom.empty()) {
		abStep("effectiveBlock custom='%s'", custom.c_str());
		return normalizeBlockId(custom);
	}

	auto lp = g_Data.getLocalPlayer();
	abStep("effectiveBlock lp=%p", (void*)lp);
	if (lp == nullptr)
		return "";

	auto stack = lp->getSelectedItem();
	abStep("effectiveBlock stack=%p", (void*)stack);
	if (stack == nullptr || !stack->isValid())
		return "";

	C_Item* item = stack->getItem();
	abStep("effectiveBlock item=%p", (void*)item);
	if (item == nullptr)
		return "";

	std::string name = item->tileName.getText();
	abStep("effectiveBlock tileName='%s'", name.c_str());
	if (name.empty()) {
		name = item->name.getText();
		abStep("effectiveBlock name='%s'", name.c_str());
		for (char& c : name) {
			if (c == ' ')
				c = '_';
		}
	}

	return normalizeBlockId(name);
}

std::string AutoBuilder::blockWithData() const {
	std::string block = effectiveBlock();
	if (block.empty())
		return "";

	if (useBlockData) {
		int data = blockData;
		if (data < 0) data = 0;
		if (data > 255) data = 255;
		// "wool 1" already carries its own data token; do not append a second one.
		if (block.find(' ') == std::string::npos)
			block += " " + std::to_string(data);
	}

	return block;
}

static vec3_ti abPlacementFromPointer(const PointingStruct* ptr) {
	vec3_ti pos = ptr->block;
	switch (ptr->blockSide) {
	case 0: pos.y -= 1; break;  // down
	case 1: pos.y += 1; break;  // up
	case 2: pos.z -= 1; break;  // north (-Z)
	case 3: pos.z += 1; break;  // south (+Z)
	case 4: pos.x -= 1; break;  // west (-X)
	case 5: pos.x += 1; break;  // east (+X)
	default: pos.y += 1; break;
	}
	return pos;
}

vec3_ti AutoBuilder::placementPosition() const {
	auto client = g_Data.getClientInstance();
	if (client == nullptr)
		return vec3_ti(0, 0, 0);

	PointingStruct* ptr = client->getPointerStruct();
	if (ptr == nullptr)
		return vec3_ti(0, 0, 0);

	return abPlacementFromPointer(ptr);
}

void AutoBuilder::captureRightClick() {
	// Called for every mouse press, before the vanilla game handles it. The
	// position is only used when a right-button press is confirmed in onTick,
	// so a left-click (block breaking) can never start a build.
	if (!GameData::canUseMoveKeys())
		return;

	auto client = g_Data.getClientInstance();
	if (client == nullptr)
		return;

	PointingStruct* ptr = client->getPointerStruct();
	if (ptr == nullptr || ptr->block == vec3_ti(0, 0, 0))
		return;

	capturedStart = abPlacementFromPointer(ptr);
	clickCaptured = true;
	abStep("captureRightClick start=%d,%d,%d", capturedStart.x, capturedStart.y, capturedStart.z);
}

vec3_ti AutoBuilder::axisFromView() const {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr)
		return vec3_ti(1, 0, 0);

	float pitch = lp->viewAngles.x * RAD_DEG;
	float yaw = lp->viewAngles.y * RAD_DEG;

	float dx = -sinf(yaw) * cosf(pitch);
	float dz = cosf(yaw) * cosf(pitch);

	// Vertical building is opt-in and only when the view is within 10 degrees of
	// straight up/down. Everything else snaps to a horizontal axis, so a normal
	// click never produces a tower or a shaft by accident.
	if (verticalDirection && fabsf(lp->viewAngles.x) >= 80.0f)
		return vec3_ti(0, lp->viewAngles.x > 0.f ? -1 : 1, 0);

	float ax = fabsf(dx);
	float az = fabsf(dz);

	if (ax >= az)
		return vec3_ti(dx >= 0.f ? 1 : -1, 0, 0);
	return vec3_ti(0, 0, dz >= 0.f ? 1 : -1);
}

vec3_ti AutoBuilder::currentDirection() const {
	if (lockDirection && lockCaptured)
		return lockedAxis;
	return axisFromView();
}

bool AutoBuilder::blockMatches(const vec3_ti& pos, const std::string& tile) const {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr || lp->region == nullptr)
		return false;

	C_Block* block = lp->region->getBlock(pos);
	if (block == nullptr || block->blockLegacy == nullptr)
		return false;

	C_BlockLegacy* legacy = *block->blockLegacy;
	if (legacy == nullptr)
		return false;

	std::string name = legacy->tileName.getText();
	std::string needle = tile;
	if (needle.empty())
		return false;

	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	if (name.rfind("tile.", 0) == 0)
		name = name.substr(5);
	if (name.rfind("minecraft:", 0) == 0)
		name = name.substr(10);
	if (needle.rfind("minecraft:", 0) == 0)
		needle = needle.substr(10);

	return name == needle || name.find(needle) != std::string::npos;
}

void AutoBuilder::enqueue(const std::string& command) {
	if (!command.empty())
		pendingCommands.push_back(command);
}

// ------------------------------------------------------- sender object lookup
// The native command entry point is ClientInstanceScreenModel::sendChatMessage:
//     bool ClientInstanceScreenModel::sendChatMessage(std::string* command)
// It is resolved by signature, never by a hardcoded RVA. The function only ever
// reads two fields of the object it is called on:
//     +0x18 -> network system (source of the command origin / request id)
//     +0x20 -> ClientInstance  (source of the command registry)
// Everything else it needs is reachable from those two objects, so a private
// buffer holding exactly those two pointers is a valid sender for it. That is
// also all the real model is: a thin holder for the pair.
//
// Both pointers are taken from the engine's own ScreenContext, the structure
// every screen receives in its render call and the one the engine feeds into
// make_shared<ClientInstanceScreenModel> (0x14074A690 -> 0x14069DF10):
//     ctx-0x08 -> screen vtable (ScreenContext is embedded at Screen+0x08)
//     ctx+0x08 -> ClientInstance
//     ctx+0x10 -> network system
// ScreenContext lives inside the play screen for the whole session, so the
// sender is available without opening chat and without scanning memory.
//
// Sources, in order of preference:
//   1. the exact model ChatScreenController uses, captured by the vanilla chat
//      hook (only after the first chat message);
//   2. the live ScreenContext handed to the render hook on every frame.
static void* g_abCommandSender = nullptr;  // real object, for logging only

alignas(16) static unsigned char g_abSenderBlock[0x80] = {0};  // private copy
static bool g_abSenderReady = false;
static void* g_abSenderNet = nullptr;
static void* g_abSenderClient = nullptr;
static void* g_abScreenContext = nullptr;  // last context seen by the render hook
static void* g_abContextTried = nullptr;   // context we already tried to adopt
static int g_abContextTries = 0;
static int g_abContextLogs = 0;
static int g_abRefusedCommands = 0;        // commands the dispatcher returned false for
static int g_abJobWaitTicks = 0;           // ticks spent without a usable sender

static bool abCanRead(const void* p) {
	if (p == nullptr)
		return false;

	MEMORY_BASIC_INFORMATION mbi;
	if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi))
		return false;
	if (mbi.State != MEM_COMMIT)
		return false;

	DWORD prot = mbi.Protect & 0xFF;
	if (prot == PAGE_NOACCESS || prot == PAGE_GUARD || prot == PAGE_EXECUTE)
		return false;
	return true;
}

static bool abCanReadRange(const void* p, size_t size) {
	if (size == 0)
		return abCanRead(p);
	if (!abCanRead(p))
		return false;
	return abCanRead(reinterpret_cast<const char*>(p) + size - 1);
}

static void abImageRange(uintptr_t* lo, uintptr_t* hi) {
	*lo = 0;
	*hi = 0;

	HMODULE module = GetModuleHandleA("Minecraft.Windows.exe");
	if (module == nullptr)
		return;

	auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE)
		return;

	auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const char*>(module) + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE)
		return;

	*lo = reinterpret_cast<uintptr_t>(module);
	*hi = *lo + nt->OptionalHeader.SizeOfImage;
}

static bool abInImage(const void* p) {
	static uintptr_t lo = 0;
	static uintptr_t hi = 0;
	if (lo == 0)
		abImageRange(&lo, &hi);

	uintptr_t value = reinterpret_cast<uintptr_t>(p);
	return lo != 0 && value >= lo && value < hi;
}

// A C++ object: readable and its first qword is a vtable inside the image.
static bool abHasVtable(const void* p) {
	if (!abCanReadRange(p, 8))
		return false;
	return abInImage(*reinterpret_cast<void* const*>(p));
}

// Store the two pointers as the active sender.
static void abUseSender(void* net, void* client, void* realObject, const char* source) {
	memset(g_abSenderBlock, 0, sizeof(g_abSenderBlock));
	*reinterpret_cast<void**>(g_abSenderBlock + 0x18) = net;
	*reinterpret_cast<void**>(g_abSenderBlock + 0x20) = client;
	g_abSenderNet = net;
	g_abSenderClient = client;
	g_abCommandSender = realObject;
	g_abSenderReady = true;
	abLog("sender ready from %s: object=%p net=%p client=%p", source, realObject, net, client);
}

// Diagnostic: where does the network object live inside ClientInstance? This
// proves the context really carried the engine's network object and not some
// look-alike. It only reads memory, it never calls into the game.
static void abLogNetHome(void* net, void* client) {
	for (size_t off = 0; off + 8 <= 0x1000; off += 8) {
		if (!abCanReadRange(reinterpret_cast<char*>(client) + off, 8))
			break;
		if (*reinterpret_cast<void**>(reinterpret_cast<char*>(client) + off) == net) {
			abLog("sender net == [ClientInstance+0x%X]", (unsigned)off);
			return;
		}
	}
	abLog("sender net is not a direct member of ClientInstance");
}

// Adopt a genuine ClientInstanceScreenModel (or any object carrying the same
// two fields).
static bool abAdoptModel(void* model) {
	void* client = reinterpret_cast<void*>(g_Data.getClientInstance());
	if (model == nullptr || client == nullptr || !abCanReadRange(model, 0x28))
		return false;

	void* modelClient = *reinterpret_cast<void**>(reinterpret_cast<char*>(model) + 0x20);
	void* modelNet = *reinterpret_cast<void**>(reinterpret_cast<char*>(model) + 0x18);
	if (modelClient != client || !abHasVtable(modelNet))
		return false;

	abUseSender(modelNet, client, model, "chat model");
	abLogNetHome(modelNet, client);
	return true;
}

// The network object the real chat model used lives directly in ClientInstance.
// The last run logged "sender net == [ClientInstance+0x98]" twice, so this is
// the engine's own network system and not a look-alike. Validate it before use:
// it must be a C++ object whose vtable actually has the method sendChatMessage
// calls (slot 0x188).
static void* abNetFromClient() {
	void* client = reinterpret_cast<void*>(g_Data.getClientInstance());
	if (client == nullptr || !abCanReadRange(reinterpret_cast<char*>(client) + 0x98, 8))
		return nullptr;

	void* net = *reinterpret_cast<void**>(reinterpret_cast<char*>(client) + 0x98);
	if (net == nullptr || !abHasVtable(net))
		return nullptr;

	void* vt = *reinterpret_cast<void**>(net);
	void* slot188 = reinterpret_cast<char*>(vt) + 0x188;
	if (!abCanReadRange(slot188, 8))
		return nullptr;
	if (!abInImage(*reinterpret_cast<void**>(slot188)))
		return nullptr;

	return net;
}

// Build the sender from a live ScreenContext.
//
// The engine stores the ClientInstance inside ScreenContext, and the network
// object right next to it. Rather than trusting one hardcoded field order we
// look for the exact ClientInstance pointer inside the structure and take the
// adjacent vtable-bearing pointer as the network object. An exact pointer match
// is unique, so this cannot pick a look-alike object, and it only reads memory.
static bool abAdoptContext(void* ctx) {
	void* client = reinterpret_cast<void*>(g_Data.getClientInstance());
	if (ctx == nullptr || client == nullptr || !abCanReadRange(ctx, 0x60))
		return false;

	// Preferred layout, confirmed against the ClientInstanceScreenModel factory:
	//   ctx+0x08 = ClientInstance, ctx+0x10 = network system.
	{
		void* ctxClient = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 0x08);
		void* ctxNet = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 0x10);
		if (ctxClient == client && abHasVtable(ctxNet)) {
			abUseSender(ctxNet, client, nullptr, "ScreenContext(+0x10)");
			abLogNetHome(ctxNet, client);
			return true;
		}
	}

	// Fallback: locate the ClientInstance inside the context and use the pointer
	// that follows it.
	for (size_t off = 0; off + 0x10 <= 0x60; off += 8) {
		if (*reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + off) != client)
			continue;
		void* net = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + off + 8);
		if (!abHasVtable(net))
			continue;
		abLog("context %p: client at +0x%X, net at +0x%X", ctx, (unsigned)off, (unsigned)(off + 8));
		abUseSender(net, client, nullptr, "ScreenContext(scan)");
		abLogNetHome(net, client);
		return true;
	}

	if (g_abContextLogs < 4) {
		g_abContextLogs++;
		abLog("context %p: no ClientInstance inside it (client=%p, [ctx]=%p [ctx+8]=%p [ctx+0x10]=%p)",
		      ctx, client,
		      abCanReadRange(ctx, 8) ? *reinterpret_cast<void**>(ctx) : nullptr,
		      abCanReadRange(reinterpret_cast<char*>(ctx) + 8, 8)
		          ? *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 8)
		          : nullptr,
		      abCanReadRange(reinterpret_cast<char*>(ctx) + 0x10, 8)
		          ? *reinterpret_cast<void**>(reinterpret_cast<char*>(ctx) + 0x10)
		          : nullptr);
	}
	return false;
}

// Called by Hooks::ChatScreenController_sendChatMessage with the exact object
// the game uses for '/'-prefixed input.
void abNotifyRealSender(void* sender) {
	if (sender == nullptr)
		return;
	if (g_abSenderReady && g_abCommandSender == sender)
		return;
	abAdoptModel(sender);
}

// Called by the render hooks with the live ScreenContext on every frame. It
// does real work only while the sender is still unknown, and at most a few
// times per distinct context, so it costs nothing during normal play.
void abNotifyScreenContext(void* ctx) {
	if (ctx == nullptr)
		return;

	g_abScreenContext = ctx;
	if (g_abSenderReady)
		return;

	if (g_abContextTried != ctx) {
		g_abContextTried = ctx;
		g_abContextTries = 0;
	}
	if (g_abContextTries >= 4)
		return;

	g_abContextTries++;
	abAdoptContext(ctx);
}

// Called once per tick while enabled. Keeps the cached sender tied to the
// current ClientInstance and re-adopts it after a world change.
static void abAdvanceSenderDiscovery(void* client) {
	if (client == nullptr)
		return;

	if (g_abSenderReady && g_abSenderClient != client) {
		abLog("ClientInstance changed, dropping cached sender");
		g_abSenderReady = false;
		g_abCommandSender = nullptr;
		g_abSenderNet = nullptr;
		g_abSenderClient = nullptr;
		g_abContextTried = nullptr;
		g_abContextTries = 0;
	}

	// Primary path, proven live on 1.16.40.02: the engine's own chat model
	// keeps [ClientInstance+0x98] in its network slot, and sendChatMessage
	// calls slot 0x188 on exactly that object. It is the game's MinecraftGame
	// instance, so no chat, screen or render context is needed.
	void* net = abNetFromClient();
	if (net != nullptr) {
		if (!g_abSenderReady || g_abSenderNet != net)
			abUseSender(net, client, nullptr, "[ClientInstance+0x98]");
		return;
	}

	if (g_abSenderReady)
		return;

	// Fallbacks, in case a build does not expose that member: a real chat model
	// or a ScreenContext, if either one shows up.
	if (g_abScreenContext == nullptr)
		return;

	if (g_abContextTried != g_abScreenContext) {
		g_abContextTried = g_abScreenContext;
		g_abContextTries = 0;
	}
	if (g_abContextTries >= 4)
		return;

	g_abContextTries++;
	abAdoptContext(g_abScreenContext);
}

bool AutoBuilder::sendCommand(const std::string& command) {
	if (command.empty())
		return true;

	if (senderDisabled)
		return false;

	auto client = g_Data.getClientInstance();
	if (client == nullptr)
		return false;

	// Vanilla Bedrock only executes text that arrives as a CommandRequestPacket.
	// A C_TextPacket containing "/fill ..." is treated as chat and never runs, so
	// call the game's own command request function instead. It is the same
	// function ChatScreenController::sendChatMessage uses for '/'-prefixed input.
	//   bool __fastcall(void* sender, std::string* command)
	typedef bool(__fastcall* SendCommandRequestFn)(void*, std::string*);
	static SendCommandRequestFn sendCommandRequest = nullptr;

	if (sendCommandRequest == nullptr) {
		uintptr_t addr = FindSignature("40 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E0 48 81 EC 20 01 00 00 48 C7 45 98 FE FF FF FF 48 89 9C 24 70 01 00 00");
		if (addr == 0) {
			abLog("sender signature not found");
			return false;
		}
		sendCommandRequest = reinterpret_cast<SendCommandRequestFn>(addr);
		uintptr_t exeBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("Minecraft.Windows.exe"));
		abLog("command function resolved at %p (exeOffset=0x%llX)", (void*)addr,
		      (unsigned long long)(addr >= exeBase ? addr - exeBase : 0));
	}

	// The sender is discovered from onTick. Until it is known the command stays
	// queued: nothing is lost and no unvalidated pointer is ever called.
	if (!g_abSenderReady) {
		static int missing = 0;
		if (++missing % 200 == 1)
			abLog("sendCommand: sender not resolved yet, keeping commands queued");
		return false;
	}

	// Keep the log readable on very large builds.
	static int loggedCommands = 0;
	if (loggedCommands < 200) {
		abLog("CMD %s", command.c_str());
		loggedCommands++;
	} else if (loggedCommands == 200) {
		abLog("CMD ... (further commands omitted)");
		loggedCommands++;
	}

	// The game function takes a non-const string, so hand it a local copy.
	std::string text = command;
	AbSenderFn rawSender = reinterpret_cast<AbSenderFn>(sendCommandRequest);

	int faulted = 0;
	bool accepted = abCallSenderRaw(rawSender, g_abSenderBlock, &text, &faulted);
	if (faulted) {
		abLog("sender call faulted, invalidating cached sender");
		g_abSenderReady = false;
		g_abCommandSender = nullptr;
		g_abSenderNet = nullptr;
		g_abSenderClient = nullptr;
		g_abContextTried = nullptr;
		g_abContextTries = 0;
		return false;
	}

	// `false` here means either "refused" or "handed to the server as a
	// CommandRequestPacket"; the native function does not distinguish the two.
	// Remember it so the job can tell the player when nothing can be placed.
	if (!accepted) {
		g_abRefusedCommands++;
		if (g_abRefusedCommands <= 5)
			abLog("sender returned false for: %s", command.c_str());
	}

	return true;
}

void AutoBuilder::drainQueue() {
	if (senderDisabled) {
		if (!pendingCommands.empty()) {
			abLog("drainQueue: sender disabled, dropping %d command(s)", (int)pendingCommands.size());
			pendingCommands.clear();
		}
		return;
	}

	int limit = std::max(1, std::min(20, commandsPerTick));
	int sent = 0;
	while (!pendingCommands.empty() && sent < limit) {
		// Keep the command queued when the game is not ready yet (loading screen,
		// menu) so nothing is silently dropped.
		if (!sendCommand(pendingCommands.front())) {
			static int failedTicks = 0;
			if (++failedTicks % 100 == 1)
				abLog("drainQueue: send failed, keeping %d command(s)", (int)pendingCommands.size());
			break;
		}
		pendingCommands.pop_front();
		sent++;
	}
}

void AutoBuilder::addSetblock(const vec3_ti& pos, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward) {
	std::string coords = posToString(pos);
	forward->push_back("/setblock " + coords + " " + block);
	backward->push_back("/setblock " + coords + " air");
}

void AutoBuilder::addFill(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward) {
	vec3_ti lo(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
	vec3_ti hi(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));

	long long dx = (long long)hi.x - lo.x + 1;
	long long dy = (long long)hi.y - lo.y + 1;
	long long dz = (long long)hi.z - lo.z + 1;
	long long volume = dx * dy * dz;

	if (volume <= FILL_LIMIT) {
		std::string coords = posToString(lo) + " " + posToString(hi);
		forward->push_back("/fill " + coords + " " + block);
		backward->push_back("/fill " + coords + " air");
		return;
	}

	// Bedrock rejects /fill above 32768 blocks, so split the box in half
	// recursively until every command fits the limit.
	if (dx >= dy && dx >= dz && dx > 1) {
		int mid = lo.x + (int)((dx - 1) / 2);
		addFill(vec3_ti(lo.x, lo.y, lo.z), vec3_ti(mid, hi.y, hi.z), block, forward, backward);
		addFill(vec3_ti(mid + 1, lo.y, lo.z), hi, block, forward, backward);
	} else if (dy >= dx && dy >= dz && dy > 1) {
		int mid = lo.y + (int)((dy - 1) / 2);
		addFill(vec3_ti(lo.x, lo.y, lo.z), vec3_ti(hi.x, mid, hi.z), block, forward, backward);
		addFill(vec3_ti(lo.x, mid + 1, lo.z), hi, block, forward, backward);
	} else if (dz > 1) {
		int mid = lo.z + (int)((dz - 1) / 2);
		addFill(vec3_ti(lo.x, lo.y, lo.z), vec3_ti(hi.x, hi.y, mid), block, forward, backward);
		addFill(vec3_ti(lo.x, lo.y, mid + 1), hi, block, forward, backward);
	} else {
		std::string coords = posToString(lo) + " " + posToString(hi);
		forward->push_back("/fill " + coords + " " + block);
		backward->push_back("/fill " + coords + " air");
	}
}

void AutoBuilder::addFillBox(const vec3_ti& a, const vec3_ti& b, const std::string& block, std::vector<std::string>* forward, std::vector<std::string>* backward) {
	addFill(a, b, block, forward, backward);
}

std::vector<std::string> AutoBuilder::makeTickingAreaCommands() {
	std::vector<std::string> commands;
	job.tickingAreaNames.clear();

	if (!useTickingArea)
		return commands;

	abStep("makeTickingAreaCommands min=%d,%d,%d max=%d,%d,%d", job.minPos.x, job.minPos.y,
	       job.minPos.z, job.maxPos.x, job.maxPos.y, job.maxPos.z);

	vec3_ti lo = job.minPos.sub(4, 4, 4);
	vec3_ti hi = job.maxPos.add(4, 4, 4);
	if (lo.y < 0) lo.y = 0;
	if (hi.y > 255) hi.y = 255;

	long long dx = (long long)hi.x - lo.x + 1;
	long long dy = (long long)hi.y - lo.y + 1;
	long long dz = (long long)hi.z - lo.z + 1;

	// Split the longest axis into safe cells. The other axes are clamped around
	// the build centre, because Bedrock only allows a limited area size.
	int axis = 0;
	long long span = dx;
	if (dy > span) { axis = 1; span = dy; }
	if (dz > span) { axis = 2; span = dz; }

	auto clampAxis = [](int& a, int& b) {
		if (b - a + 1 > TICKING_CELL) {
			int center = (a + b) / 2;
			a = center - TICKING_CELL / 2;
			b = a + TICKING_CELL - 1;
		}
	};

	if (axis != 0) clampAxis(lo.x, hi.x);
	if (axis != 1) clampAxis(lo.y, hi.y);
	if (axis != 2) clampAxis(lo.z, hi.z);

	int cells = (int)((span + TICKING_CELL - 1) / TICKING_CELL);
	if (cells < 1) cells = 1;
	if (cells > MAX_TICKING_AREAS) cells = MAX_TICKING_AREAS;

	for (int i = 0; i < cells; i++) {
		vec3_ti a = lo;
		vec3_ti b = hi;

		if (axis == 0) {
			a.x = lo.x + i * TICKING_CELL;
			b.x = std::min(hi.x, a.x + TICKING_CELL - 1);
		} else if (axis == 1) {
			a.y = lo.y + i * TICKING_CELL;
			b.y = std::min(hi.y, a.y + TICKING_CELL - 1);
		} else {
			a.z = lo.z + i * TICKING_CELL;
			b.z = std::min(hi.z, a.z + TICKING_CELL - 1);
		}

		if (a.y < 0) a.y = 0;
		if (b.y > 255) b.y = 255;

		std::string name = "ab" + std::to_string(tickingAreaCounter++) + "_" + std::to_string(i);
		job.tickingAreaNames.push_back(name);
		commands.push_back("/tickingarea add " + posToString(a) + " " + posToString(b) + " " + name);
	}

	abStep("makeTickingAreaCommands cells=%d commands=%d", cells, (int)commands.size());
	return commands;
}

void AutoBuilder::handleClick(C_GameMode* gm, const vec3_ti& start) {
	(void)gm;
	abStep("handleClick enter jobActive=%d sticky=%d anchor=%d start=%d,%d,%d", job.active ? 1 : 0,
	       stickyMode ? 1 : 0, hasAnchor ? 1 : 0, start.x, start.y, start.z);

	if (job.active) {
		chat("%s[AutoBuilder]%s A build is already in progress.", YELLOW, GRAY);
		return;
	}

	// Without a Block override the held item has to be a placeable block.
	if (trim(blockText).empty()) {
		auto lp = g_Data.getLocalPlayer();
		abStep("handleClick lp=%p", (void*)lp);
		auto stack = lp != nullptr ? lp->getSelectedItem() : nullptr;
		abStep("handleClick stack=%p", (void*)stack);
		if (stack == nullptr || !stack->isValid()) {
			chat("%s[AutoBuilder]%s Hold a block or type a block id in the Block field.", RED, GRAY);
			return;
		}

		C_Item* item = stack->getItem();
		abStep("handleClick item=%p", (void*)item);
		if (item == nullptr) {
			chat("%s[AutoBuilder]%s Hold a block or type a block id in the Block field.", RED, GRAY);
			return;
		}

		bool isBlock = item->isBlock();
		abStep("handleClick isBlock=%d itemId=%u", isBlock ? 1 : 0, (unsigned)item->itemId);
		if (!isBlock) {
			chat("%s[AutoBuilder]%s Hold a block or type a block id in the Block field.", RED, GRAY);
			return;
		}
	}

	if (stickyMode) {
		if (!hasAnchor) {
			anchor = start;
			hasAnchor = true;
			chat("%s[AutoBuilder]%s First corner set at %d %d %d. Right-click the opposite corner.", GREEN, GRAY, anchor.x, anchor.y, anchor.z);
			return;
		}

		vec3_ti a = anchor;
		hasAnchor = false;
		beginCuboid(a, start);
	} else {
		beginLine(start);
	}
}

__declspec(noinline) void AutoBuilder::handleClickSafe(C_GameMode* gm, const vec3_ti& start) {
	__try {
		handleClick(gm, start);
	} __except (abSehFilter(GetExceptionInformation(), "AutoBuilder::handleClick")) {
		resetAfterCrash();
	}
}

__declspec(noinline) void AutoBuilder::resetAfterCrash() {
	abLog("resetAfterCrash: hasAnchor=%d jobActive=%d pending=%d", hasAnchor ? 1 : 0,
	      job.active ? 1 : 0, (int)pendingCommands.size());
	hasAnchor = false;
	pendingCommands.clear();
	job = BuildJob();
	chat("%s[AutoBuilder]%s Click handler faulted; state reset. See autobuilder_log.txt", RED, GRAY);
}

void AutoBuilder::beginLine(const vec3_ti& start) {
	abStep("beginLine start=%d,%d,%d", start.x, start.y, start.z);
	std::string block = blockWithData();
	abStep("beginLine block='%s'", block.c_str());
	if (block.empty()) {
		chat("%s[AutoBuilder]%s No block selected.", RED, GRAY);
		return;
	}

	int r = effectiveRepeat();
	int bl = effectiveBlockLength();
	int g = std::max(0, std::min(64, gap));
	int total = lineLength();
	abStep("beginLine repeat=%d length=%d gap=%d total=%d", r, bl, g, total);
	if (total <= 0)
		return;

	vec3_ti axis = currentDirection();
	abStep("beginLine axis=%d,%d,%d", axis.x, axis.y, axis.z);

	std::vector<bool> occupied(total, false);
	for (int i = 0; i < r; i++) {
		long long base = (long long)i * (bl + g);
		if (base >= total)
			break;
		for (int j = 0; j < bl; j++) {
			long long index = base + j;
			if (index >= total)
				break;
			occupied[(size_t)index] = true;
		}
	}

	std::vector<std::string> forward;
	std::vector<std::string> backward;

	int index = 0;
	while (index < total) {
		if (!occupied[index]) {
			index++;
			continue;
		}

		int end = index;
		while (end + 1 < total && occupied[end + 1])
			end++;

		vec3_ti p1 = start.add(axis.x * index, axis.y * index, axis.z * index);
		vec3_ti p2 = start.add(axis.x * end, axis.y * end, axis.z * end);

		if (index == end)
			addSetblock(p1, block, &forward, &backward);
		else
			addFill(p1, p2, block, &forward, &backward);

		index = end + 1;
	}

	vec3_ti last = start.add(axis.x * (total - 1), axis.y * (total - 1), axis.z * (total - 1));
	vec3_ti minPos(std::min(start.x, last.x), std::min(start.y, last.y), std::min(start.z, last.z));
	vec3_ti maxPos(std::max(start.x, last.x), std::max(start.y, last.y), std::max(start.z, last.z));

	vec3_ti probePos = maxPos.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = maxPos.add(1, 0, 0);

	abStep("beginLine commands forward=%d backward=%d", (int)forward.size(), (int)backward.size());
	beginJob(std::move(forward), std::move(backward), minPos, maxPos, probePos, "structure_void");
}

void AutoBuilder::beginCuboid(const vec3_ti& a, const vec3_ti& b) {
	abStep("beginCuboid a=%d,%d,%d b=%d,%d,%d", a.x, a.y, a.z, b.x, b.y, b.z);
	std::string block = blockWithData();
	abStep("beginCuboid block='%s'", block.c_str());
	if (block.empty()) {
		chat("%s[AutoBuilder]%s No block selected.", RED, GRAY);
		return;
	}

	vec3_ti lo(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
	vec3_ti hi(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));

	std::vector<std::string> forward;
	std::vector<std::string> backward;
	addFillBox(lo, hi, block, &forward, &backward);
	abStep("beginCuboid lo=%d,%d,%d hi=%d,%d,%d forward=%d", lo.x, lo.y, lo.z, hi.x, hi.y,
	       hi.z, (int)forward.size());

	vec3_ti probePos = hi.add(0, 1, 0);
	if (probePos.y > 255)
		probePos = hi.add(1, 0, 0);

	beginJob(std::move(forward), std::move(backward), lo, hi, probePos, "structure_void");
}

void AutoBuilder::beginJob(std::vector<std::string> forward, std::vector<std::string> backward, const vec3_ti& minPos, const vec3_ti& maxPos, const vec3_ti& probePos, const std::string& probeTile) {
	abStep("beginJob forward=%d backward=%d min=%d,%d,%d max=%d,%d,%d probe=%d,%d,%d tile='%s'",
	       (int)forward.size(), (int)backward.size(), minPos.x, minPos.y, minPos.z, maxPos.x,
	       maxPos.y, maxPos.z, probePos.x, probePos.y, probePos.z, probeTile.c_str());
	if (forward.empty()) {
		chat("%s[AutoBuilder]%s Nothing to build.", YELLOW, GRAY);
		return;
	}

	int commandCount = (int)forward.size();

	g_abRefusedCommands = 0;
	g_abJobWaitTicks = 0;

	job = BuildJob();
	job.active = true;
	job.forward = std::move(forward);
	job.backward = std::move(backward);
	job.minPos = minPos;
	job.maxPos = maxPos;
	job.probePos = probePos;
	job.probeTile = probeTile;

	if (useTickingArea) {
		std::vector<std::string> commands = makeTickingAreaCommands();
		abStep("beginJob ticking commands=%d", (int)commands.size());
		for (const std::string& command : commands)
			enqueue(command);
		job.stage = 1;
	} else {
		job.stage = probeFarEnd ? 2 : 3;
	}

	abStep("beginJob queued stage=%d pending=%d", job.stage, (int)pendingCommands.size());
	chat("%s[AutoBuilder]%s Build queued: %d command(s).", GREEN, GRAY, commandCount);
}
void AutoBuilder::updateJob() {
	if (!job.active)
		return;

	if (senderDisabled) {
		abLog("updateJob: sender disabled, cancelling build");
		cancelJob();
		return;
	}

	job.ticks++;

	// Never leave the player staring at "Build queued": if the command sender is
	// not usable after a couple of seconds, drop the job and say why.
	if (!g_abSenderReady) {
		if (++g_abJobWaitTicks > 100) {
			abLog("updateJob: no command sender after %d ticks, cancelling", g_abJobWaitTicks);
			chat("%s[AutoBuilder]%s No command sender available yet.", RED, GRAY);
			cancelJob();
			return;
		}
	} else {
		g_abJobWaitTicks = 0;
	}

	static int lastLoggedStage = -1;
	if (lastLoggedStage != job.stage) {
		lastLoggedStage = job.stage;
		abStep("updateJob stage=%d pending=%d ticks=%d", job.stage, (int)pendingCommands.size(),
		       job.ticks);
	}

	switch (job.stage) {
	case 1:
		// Let the server create the ticking area before probing.
		if (pendingCommands.empty() && job.ticks >= 10) {
			job.ticks = 0;
			job.stage = probeFarEnd ? 2 : 3;
		}
		break;
	case 2:
		if (!job.probeSent) {
			abStep("updateJob probe send pos=%d,%d,%d tile='%s'", job.probePos.x, job.probePos.y,
			       job.probePos.z, job.probeTile.c_str());
			if (sendCommand("/setblock " + posToString(job.probePos) + " " + job.probeTile)) {
				job.probeSent = true;
				job.ticks = 0;
			}
		} else {
			bool found = blockMatches(job.probePos, job.probeTile);
			if (found || job.ticks > 100) {
				abStep("updateJob probe done found=%d ticks=%d", found ? 1 : 0, job.ticks);
				// Always clean up the probe position, even on timeout: the
				// command may have arrived after the client stopped looking.
				enqueue("/setblock " + posToString(job.probePos) + " air");
				if (!found)
					chat("%s[AutoBuilder]%s Far end did not load in time, building anyway.", YELLOW, GRAY);
				job.ticks = 0;
				job.stage = 3;
			}
		}
		break;
	case 3:
		if (!job.queued) {
			abStep("updateJob queue build commands=%d", (int)job.forward.size());
			for (const std::string& command : job.forward)
				enqueue(command);
			job.queued = true;
			job.ticks = 0;
		} else if (pendingCommands.empty()) {
			job.ticks = 0;
			job.stage = 4;
		}
		break;
	case 4:
		if (!job.removeQueued) {
			abStep("updateJob finish, removing %d ticking area(s)", (int)job.tickingAreaNames.size());
			for (const std::string& name : job.tickingAreaNames)
				enqueue("/tickingarea remove " + name);
			job.removeQueued = true;
			job.ticks = 0;
		} else if (pendingCommands.empty()) {
			BuildOp op;
			op.forward = job.forward;
			op.backward = job.backward;
			undoStack.push_back(std::move(op));
			redoStack.clear();

			int commandCount = (int)job.forward.size();
			job = BuildJob();
			abStep("updateJob complete commands=%d falseReturns=%d", commandCount, g_abRefusedCommands);
			// The native entry point returns false both on refusal and when it
			// successfully hands the command to the server, so it is not a
			// verdict. Live test on 1.16.40.02 placed blocks while returning
			// false, therefore the build always reports success here.
			chat("%s[AutoBuilder]%s Build complete (%d command(s)). Undo is available.", GREEN, GRAY, commandCount);
		}
		break;
	default:
		job = BuildJob();
		break;
	}
}

void AutoBuilder::cancelJob() {
	bool hadJob = job.active;
	bool hadPending = !pendingCommands.empty();

	if (!hadJob && !hadPending)
		return;

	if (hadJob) {
		for (const std::string& name : job.tickingAreaNames)
			sendCommand("/tickingarea remove " + name);
		if (job.probeSent)
			sendCommand("/setblock " + posToString(job.probePos) + " air");
		if (g_Data.getGuiData() != nullptr)
			chat("%s[AutoBuilder]%s Build cancelled.", YELLOW, GRAY);
	}

	pendingCommands.clear();
	job = BuildJob();
}

void AutoBuilder::doUndo() {
	if (job.active) {
		chat("%s[AutoBuilder]%s Wait for the current build to finish.", YELLOW, GRAY);
		return;
	}

	if (undoStack.empty()) {
		chat("%s[AutoBuilder]%s Nothing to undo.", YELLOW, GRAY);
		return;
	}

	BuildOp op = std::move(undoStack.back());
	undoStack.pop_back();

	for (const std::string& command : op.backward)
		enqueue(command);

	int commandCount = (int)op.backward.size();
	redoStack.push_back(std::move(op));

	chat("%s[AutoBuilder]%s Undo queued (%d command(s)).", GREEN, GRAY, commandCount);
}

void AutoBuilder::doRedo() {
	if (job.active) {
		chat("%s[AutoBuilder]%s Wait for the current build to finish.", YELLOW, GRAY);
		return;
	}

	if (redoStack.empty()) {
		chat("%s[AutoBuilder]%s Nothing to redo.", YELLOW, GRAY);
		return;
	}

	BuildOp op = std::move(redoStack.back());
	redoStack.pop_back();

	for (const std::string& command : op.forward)
		enqueue(command);

	int commandCount = (int)op.forward.size();
	undoStack.push_back(std::move(op));

	chat("%s[AutoBuilder]%s Redo queued (%d command(s)).", GREEN, GRAY, commandCount);
}

void AutoBuilder::onEnable() {
	abInitLogPath();
	g_abVehCount = 0;
	if (g_abVehHandle == nullptr)
		g_abVehHandle = AddVectoredExceptionHandler(1, abVehHandler);

	abLog("================ AutoBuilder enabled ================");
	abStep("onEnable");

	hasAnchor = false;
	clickCaptured = false;
	rightHeld = false;
	undoButton = false;
	redoButton = false;
	prevLockDirection = false;
	prevUndoButton = false;
	prevRedoButton = false;
	prevZ = false;
	prevY = false;
	senderDisabled = false;

	// Restart sender discovery for this session. The render hook feeds the live
	// ScreenContext, and onTick retries it, so nothing has to be scanned here.
	g_abContextTried = nullptr;
	g_abContextTries = 0;
	g_abContextLogs = 0;
	g_abRefusedCommands = 0;

	// A cached sender is only valid for the ClientInstance it was built for.
	// After a world change (or a game restart that reuses this DLL) it must be
	// rediscovered instead of being silently reused.
	{
		auto client = g_Data.getClientInstance();
		if (client != nullptr && g_abSenderReady &&
		    g_abSenderClient != reinterpret_cast<void*>(client)) {
			g_abSenderReady = false;
			g_abCommandSender = nullptr;
			g_abSenderNet = nullptr;
			g_abSenderClient = nullptr;
		}
	}

	if (g_abSenderReady)
		abLog("onEnable: sender already known (real=%p net=%p)", g_abCommandSender, g_abSenderNet);
	else
		abLog("onEnable: sender not resolved yet, will adopt [ClientInstance+0x98] on the next tick");

	if (g_Data.getGuiData() != nullptr) {
		chat("%s[AutoBuilder]%s Commands work only if you have OP (operator) rights or cheats are enabled.", YELLOW, GRAY);
		chat("%s[AutoBuilder]%s Right-click to build. Repeat=%d, length=%d, gap=%d.", GRAY, WHITE, effectiveRepeat(), effectiveBlockLength(), std::max(0, gap));
		if (stickyMode)
			chat("%s[AutoBuilder]%s Sticky mode: right-click two opposite corners to fill a cuboid.", GRAY, WHITE);
		if (senderDisabled)
			chat("%s[AutoBuilder]%s Command sender was disabled after a crash. Restart the game to retry.", RED, GRAY);
		if (!g_abSenderReady)
			chat("%s[AutoBuilder]%s Locating command sender... the first build may start with a short delay.", YELLOW, GRAY);

		static bool toldLogPath = false;
		if (!toldLogPath && g_abLogPath[0] != 0) {
			toldLogPath = true;
			chat("%s[AutoBuilder]%s Log file: %s", GRAY, WHITE, g_abLogPath);
		}
	}
}

void AutoBuilder::onDisable() {
	abStep("onDisable");
	// The command buffer and any running job survive a disable/enable cycle:
	// onTick only runs while the module is enabled, so the build simply pauses
	// and resumes. "Reset buffer" in the module clears it explicitly.
	if (job.active || !pendingCommands.empty())
		chat("%s[AutoBuilder]%s Paused, buffer kept. Use \"Reset buffer\" to clear it.", YELLOW, GRAY);

	hasAnchor = false;
	clickCaptured = false;
	rightHeld = false;

	if (g_abVehHandle != nullptr) {
		RemoveVectoredExceptionHandler(g_abVehHandle);
		g_abVehHandle = nullptr;
	}
	abLog("AutoBuilder disabled");
}

void AutoBuilder::onTick(C_GameMode* gm) {
	// A different BlockSource means the player is in another world. Drop any
	// queued commands and undo history so nothing leaks into the new session.
	{
		auto lp = g_Data.getLocalPlayer();
		void* region = lp != nullptr ? reinterpret_cast<void*>(lp->region) : nullptr;
		if (region != lastRegion) {
			if (lastRegion != nullptr) {
				bool hadWork = job.active || !pendingCommands.empty() ||
				               !undoStack.empty() || !redoStack.empty();
				if (hadWork)
					abLog("world changed, clearing buffer/undo (region=%p)", region);
			}
			lastRegion = region;
			// Discard without sending anything: the old world is gone.
			pendingCommands.clear();
			job = BuildJob();
			undoStack.clear();
			redoStack.clear();
			hasAnchor = false;
			clickCaptured = false;
			rightHeld = false;
		}
	}

	// Release the one-capture-per-press latch as soon as the button is up, even
	// if the rest of the tick bails out (menu, chat, unavailable sender).
	if (!GameData::isRightClickDown()) {
		rightHeld = false;
	}

	// Direction lock is captured at the moment the checkbox is turned on.
	if (lockDirection && !prevLockDirection) {
		lockedAxis = axisFromView();
		lockCaptured = true;
		chat("%s[AutoBuilder]%s Direction locked: %d %d %d.", GREEN, GRAY, lockedAxis.x, lockedAxis.y, lockedAxis.z);
	}
	if (!lockDirection)
		lockCaptured = false;
	prevLockDirection = lockDirection;

	// Leaving sticky mode discards a half-finished first corner.
	if (!stickyMode)
		hasAnchor = false;

	// Undo / Redo checkboxes act as one-shot buttons.
	if (undoButton) {
		undoButton = false;
		doUndo();
	}
	if (redoButton) {
		redoButton = false;
		doRedo();
	}

	// One-shot buffer reset. Clears queued commands and aborts a running job.
	if (resetBuffer) {
		resetBuffer = false;
		bool hadWork = job.active || !pendingCommands.empty();
		cancelJob();
		pendingCommands.clear();
		job = BuildJob();
		chat("%s[AutoBuilder]%s %s", GREEN, GRAY, hadWork ? "Buffer reset." : "Buffer is already empty.");
	}

	// Ctrl+Z / Ctrl+Y only while the hotkeys checkbox is enabled and the player
	// is actually controlling the world (not typing in chat or the ClickGui).
	if (undoHotkeys && GameData::canUseMoveKeys()) {
		bool ctrl = GameData::isKeyDown(VK_CONTROL);
		bool z = ctrl && GameData::isKeyDown('Z');
		bool y = ctrl && GameData::isKeyDown('Y');

		if (z && !prevZ)
			doUndo();
		if (y && !prevY)
			doRedo();

		prevZ = z;
		prevY = y;
	} else {
		prevZ = false;
		prevY = false;
	}

	// Resolve the native command sender. It is the engine's own network object
	// at [ClientInstance+0x98], so this succeeds on the first tick without any
	// chat input or screen context.
	{
		auto client = g_Data.getClientInstance();
		if (client != nullptr)
			abAdvanceSenderDiscovery(reinterpret_cast<void*>(client));
	}

	updateJob();
	drainQueue();

	if (senderDisabled) {
		// A click captured while the sender was unavailable must not fire later.
		clickCaptured = false;
		return;
	}

	if (!GameData::canUseMoveKeys()) {
		// The player is typing, in a menu or opening a chest: drop the pending
		// click instead of building as soon as the screen closes.
		clickCaptured = false;
		return;
	}

	// Builds are driven by a press captured in the mouse hook, and only while
	// the right button is actually held. The latch makes one physical press
	// produce at most one build, so a held button never repeats.
	if (GameData::isRightClickDown()) {
		if (clickCaptured && !rightHeld) {
			clickCaptured = false;
			rightHeld = true;
			abStep("right click captured");
			handleClickSafe(gm, capturedStart);
		}
	} else {
		clickCaptured = false;
	}
}

void AutoBuilder::onLevelRender() {
	if (!renderSelection)
		return;

	auto client = g_Data.getClientInstance();
	if (client == nullptr || g_Data.getLocalPlayer() == nullptr)
		return;

	auto clickGui = moduleMgr->getModule<ClickGuiMod>();
	if (clickGui != nullptr && clickGui->isEnabled())
		return;

	auto drawBox = [this](const vec3_ti& lo, const vec3_ti& hi, float r, float g, float b) {
		vec3_t lower = lo.toFloatVector();
		vec3_t upper = hi.add(1, 1, 1).toFloatVector();
		DrawUtils::setColor(r, g, b, renderAlpha);
		DrawUtils::drawBox3d(lower, upper);
	};

	if (hasAnchor)
		drawBox(anchor, anchor, 0.2f, 0.8f, 1.0f);

	if (job.active) {
		drawBox(job.minPos, job.maxPos, 0.2f, 1.0f, 0.2f);
		return;
	}

	PointingStruct* ptr = client->getPointerStruct();
	if (ptr == nullptr || ptr->block == vec3_ti(0, 0, 0))
		return;

	if (stickyMode && hasAnchor) {
		vec3_ti current = placementPosition();
		vec3_ti lo(std::min(anchor.x, current.x), std::min(anchor.y, current.y), std::min(anchor.z, current.z));
		vec3_ti hi(std::max(anchor.x, current.x), std::max(anchor.y, current.y), std::max(anchor.z, current.z));
		drawBox(lo, hi, 1.0f, 0.6f, 0.2f);
	} else if (!stickyMode) {
		vec3_ti start = placementPosition();
		vec3_ti axis = currentDirection();
		int total = lineLength();
		if (total > 0) {
			vec3_ti last = start.add(axis.x * (total - 1), axis.y * (total - 1), axis.z * (total - 1));
			vec3_ti lo(std::min(start.x, last.x), std::min(start.y, last.y), std::min(start.z, last.z));
			vec3_ti hi(std::max(start.x, last.x), std::max(start.y, last.y), std::max(start.z, last.z));
			drawBox(lo, hi, 1.0f, 0.6f, 0.2f);
		}
	}
}
