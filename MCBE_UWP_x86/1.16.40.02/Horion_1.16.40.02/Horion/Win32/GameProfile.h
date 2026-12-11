#pragma once

#include <cstdint>
#include <string_view>

namespace Horion::Win32::Profile {

// Minecraft Bedrock UWP 1.16.40.02 x86, PE32. All addresses below are RVAs.
inline constexpr std::uint32_t timestamp = 0x5F506E23;
inline constexpr std::uint32_t textRva = 0x1000;
inline constexpr std::uint32_t textSize = 0x01EA26C9;
inline constexpr int worldCoordinateLimit = 29999999;

struct Signature {
	std::uint32_t rva;
	std::string_view bytes;  // ?? marks a byte covered by a PE base relocation.
};

// The ordinary chat and slash-command branches of ChatScreenController::sendChatMessage.
inline constexpr Signature sendChat{0x005C9360,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"81 EC 18 01 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 EC 53 "
	"56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 8B 4F 10 8B 45 08"};
inline constexpr Signature sendCommand{0x005C8ED0,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 "
	"6C 24 04 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 "
	"00 50 53 81 EC 88 00 00 00 A1 ?? ?? ?? ?? 33 C5 89 "
	"45 EC 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 8B 4F 10 8B 43 08 89"};

// Include the message kind (2) to distinguish the otherwise identical prologue
// of the other GuiData message helper at 0x00218980.
inline constexpr Signature displayClientMessage{0x00218660,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"83 EC 48 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 "
	"00 00 00 8B 45 08 C7 45 C0 0F 00 00 00 C7 45 BC 00 "
	"00 00 00 C6 45 AC 00 C7 45 FC 00 00 00 00 C7 45 D8 "
	"0F 00 00 00 C7 45 D4 00 00 00 00 C6 45 C4 00 C7 45 "
	"F0 0F 00 00 00 C7 45 EC 00 00 00 00 C6 45 DC 00 8D "
	"55 AC C6 45 FC 02 52 8D 55 C4 52 6A 00 51 68 ?? ?? "
	"?? ?? 50 8D 45 DC 50 6A 02 E8 DB F6 FF FF"};

// Use the game's allocator and string layout, not the DLL's C++ runtime ABI.
inline constexpr Signature assignString{0x000DFF70,
	"55 8B EC 56 8B F1 57 8B 7D 0C 8B 46 14 3B F8 77 27 "
	"53 8B DE 83 F8 10 72 02 8B 1E 57 FF 75 08 89 7E 10 53"};
inline constexpr Signature destroyString{0x000E0280,
	"56 8B F1 8B 4E 14 83 F9 10 72 27 8B 06 41 81 F9 00 "
	"10 00 00 72 12 8B 50 FC 83 C1 23 2B C2 83 C0 FC 83 F8 1F 77 1F 8B C2 51 50 E8 85"};

inline constexpr Signature getClientLevel{0x00119010,
	"8B 41 64 8B 40 6C 85 C0 74 04 8B 40 04 C3 33 C0 C3"};

// ClickGUI uses only the native HUD renderer, game input, and client update.
inline constexpr Signature renderScreenView{0x00690940,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"81 EC 50 01 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 "
	"57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 B5 E0 FE FF FF 8B 45"};
inline constexpr Signature updateClient{0x001120B0,
	"55 8B EC 83 E4 F8 83 EC 28 A1 ?? ?? ?? ?? 33 C4 89 "
	"44 24 24 56 8B 75 08 57 8B F9 89 74 24 0C 8B 07 FF 90 CC 00"};
inline constexpr Signature feedKey{0x00C3E4C0,
	"55 8B EC 83 EC 0C A1 ?? ?? ?? ?? 53 8A D9 8B 0D ?? "
	"?? ?? ?? 56 8B F2 88 5D F8 89 75 F4 89 4D FC 39 05 ?? ?? ?? ?? 74 23 F3 0F 7E 45 F4 66 0F D6"};
inline constexpr Signature feedMouse{0x0167FD00,
	"55 8B EC 83 EC 14 66 8B 45 14 53 8A 5D 08 8A 7D 0C "
	"56 8B F1 66 89 45 EE 8B 45 18 8D 4E 18 8B 51 04 66 "
	"89 45 F0 8B 45 1C 57 66 8B 7D 10 66 89 45 F2 8A 45"};
inline constexpr Signature drawDebugText{0x009C6240,
	"55 8B EC 83 E4 F8 83 EC 0C 8B 51 60 8B 45 0C 53 56 "
	"57 8B 79 64 89 44 24 14 3B 15 ?? ?? ?? ?? 75 08 3B "
	"3D ?? ?? ?? ?? 74 1D 8B 41 50 8B 70 14 8B 40 18 2B"};
inline constexpr Signature flushUiText{0x009C6360,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"83 EC 30 A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B D9 89 5D DC 8B 43 08 8B 7B 24 8B 40 60"};
inline constexpr Signature fillUiRectangle{0x009C8320,
	"55 8B EC 83 E4 F8 83 EC 14 83 3D ?? ?? ?? ?? 00 56 "
	"8B F1 75 28 6A 01 E8 06 C1 27 01 8B 0D ?? ?? ?? ?? "
	"83 C4 04 89 44 24 14 A3 ?? ?? ?? ?? 85 C9 74 0B"};
inline constexpr Signature isMouseGrabbed{0x001188E0,
	"56 8B F1 8B 06 8B 80 48 02 00 00 FF D0 84 C0 74 15 8B 4E 60 8B 01 8B 80 88 01 00 00"};
inline constexpr Signature grabMouse{0x0011E160,
	"56 8B F1 8B 06 8B 80 48 02 00 00 FF D0 84 C0 74 0C 8B 4E 60 5E 8B 01 FF A0 18 02 00 00 5E C3"};
inline constexpr Signature releaseMouse{0x0011E180,
	"56 8B F1 8B 06 8B 80 48 02 00 00 FF D0 84 C0 74 0C 8B 4E 60 5E 8B 01 FF A0 1C 02 00 00 5E C3"};
inline constexpr Signature uiSceneShowingMenu{0x006A71F0,
	"8B 49 18 E8 88 71 FF FF 8D 48 08 8B 01 8B 40 24 FF E0 CC CC"};
inline constexpr Signature measureUiText{0x009C61F0,
	"55 8B EC 8B 4D 08 FF 75 14 F3 0F 10 45 10 51 8B 01 F3 0F 11 04 24 FF 75 0C FF 50 18 5D C2"};

// Vanilla's LevelRendererPlayer selection pass and the line tessellator it uses.
inline constexpr Signature renderBlockSelection{0x00994B30,
	"55 8B EC 83 E4 F8 83 EC 0C 53 8B 5D 10 56 57 8B F9 "
	"8B 4D 0C 53 E8 B6 54 B7 00 50 8B CF 89 44 24 14 E8 7A F2 FF FF 84 C0 74 6E 8B 8F B0"};
inline constexpr Signature selectionScreenContextLoad{0x00994BB9,
	"8B 45 08 FF 74 24 18 FF 70 1C E8 78 F5 FF FF 5F 5E 5B 8B E5 5D C2 10 00"};
inline constexpr Signature tessellateBox{0x00993EE0,
	"56 8B F1 57 8B FA 80 BE 6C 01 00 00 00 75 41 80 BE "
	"39 01 00 00 00 75 38 E8 C3 5C 03 00 C6 46 04 04 C6 86 38 01 00 00 00 66 C7 86 6C"};
inline constexpr Signature flushWorldTessellator{0x009AF370,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"81 EC 08 01 00 00 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F2 8B D9 80 BE 39 01 00 00 00 75"};
inline constexpr Signature regionGetBlock{0x0150A000,
	"55 8B EC 83 E4 F8 83 EC 0C 56 8B 75 08 8B 56 04 85 "
	"D2 78 5C 0F BF 41 1C 3B D0 7D 54 8B 06 C1 F8 04 89 "
	"44 24 08 8B 46 08 C1 F8 04 89 44 24 0C 8D 44 24 08 50 E8 D7 F8 FF FF 8B D0 85 D2 74 31"};
inline constexpr Signature localPlayerTick{0x00842AB0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"81 EC D4 00 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 C7 85"};
inline constexpr Signature playerSelectedItem{0x0124D380,
	"8B 91 E0 09 00 00 80 7A 70 00 75 0C 8B 4A 74 FF 72 08 8B 01 FF 50 14 C3 B8 ?? ?? ?? ??"};
inline constexpr Signature isItemStackEmpty{0x013396E0,
	"80 79 17 00 74 53 8B 51 08 56 85 D2 74 04 8B 32 EB 02 33 F6 A1 ?? ?? ?? ?? 85 C0 74 04 8B"};
inline constexpr Signature setLocalPlayerPosition{0x00845080,
	"55 8B EC 8B 55 08 56 8B F1 8B 02 89 86 BC 03 00 00 8B 42 04 89 86 C0 03 00 00 "
	"8B 42 08 89 86 C4 03 00 00 E8 B8 BC 87 00"};
inline constexpr Signature setPlayerView{0x010BDFB0,
	"55 8B EC 8B 55 08 56 57 8B F9 8B 42 04 8D 8F DC 00 00 00 89 01 8B 02 8D 97 E4 00 00 00 "
	"89 87 D8 00 00 00 E8 58 55 D3 FF 8D 97"};

// The mouse/keyboard pick frame calls BlockSource::clip twice (solid and
// liquids). Its separate entity ray uses the untouched vanilla pick range.
inline constexpr Signature playScreenPickFrame{0x0059BF00,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"81 EC D4 03 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 "
	"57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 7D EC 8B 8F 28 01 00 00 8B"};
inline constexpr Signature regionClip{0x0150DF50,
	"55 8B EC 83 E4 F8 81 EC 7C 02 00 00 A1 ?? ?? ?? ?? "
	"33 C4 89 84 24 78 02 00 00 53 8B 5D 0C 56 8B 75 10 "
	"57 8B 7D 08 89 4C 24 14 8B CB 89 7C 24 4C 89 5C 24 38 89 74 24 48"};
inline constexpr Signature playScreenSolidRayCall{0x0059E31F,
	"E8 2C FC F6 00 8B 4C 24 1C 8D 89 04 06 00 00"};
inline constexpr Signature playScreenLiquidRayCall{0x0059E3EB,
	"E8 60 FB F6 00 8B 74 24 1C 8D 84 24 60 01 00"};
// After entity picking, the play screen loads the old range again, squares
// it, and discards the cursor hit if it is farther away. The following view
// direction check is independent of that comparison.
inline constexpr Signature playScreenCursorLimit{0x0059F40A,
	"F3 0F 10 44 24 54 F3 0F 59 C0 0F 2F D0 0F 87 96 00 00 00 8B 8F 28 01 00 00 8B 01"};
inline constexpr Signature playScreenCursorMiss{0x0059F4B3,
	"C7 86 1C 06 00 00 03 00 00 00 8B 8C 24 9C 02 00 00 5F 5E 33 CC E8 96 4C 6A 01"};

// Stock item use on a block and completed block breaks share this distance
// test. ItemUseOnActor is a different class and is not bound by this profile.
inline constexpr Signature validateBlockAction{0x012DF5D0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC 8C 00 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 "
	"53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 B5 78 FF FF FF 8B 5D 08"};
inline constexpr Signature blockActionStockRange{0x012DF727,
	"84 C0 74 0A F3 0F 10 25 ?? ?? ?? ?? EB 08 F3 0F 10 25 ?? ?? ?? ?? 83 7E 34 01 74 6C"};
inline constexpr Signature blockActionDistanceInputs{0x012DF73D,
	"83 7E 34 01 74 6C F3 0F 10 93 BC 03 00 00 0F 57 C0 F3 0F 2A 46 38 F3 0F 10 9B C0 03 00 00 "
	"F3 0F 10 8B C4 03 00 00 F3 0F 5C D0"};
inline constexpr Signature blockActionDistanceLimit{0x012DF796,
	"F3 0F 51 C3 0F 2F C4 76 10 80 7D 0C 00 75 0A BE 07 00 00 00 E9 08 01 00 00 0F 57 C0"};

// Per-lightmap data, not the saved gfx_gamma option. Nether creates its own
// BaseLightData instance with the same gamma field as Overworld and End.
inline constexpr Signature buildBaseLightData{0x009B3140,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"83 EC 20 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 89 4D F0 8B 75 08 8B 7D 0C C7 45 FC"};
inline constexpr Signature buildNetherLightData{0x0185EAF0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"83 EC 0C 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B 75 08 8B 7D 0C C7 45 FC 00 00 00 00 89 75"};
inline constexpr Signature baseLightGammaStore{0x009B3215,
	"E8 16 75 E4 FF 8B 06 F3 0F 11 40 14 8B 06 C7 40 20 00 00"};
inline constexpr Signature netherLightGammaStore{0x0185EB97,
	"E8 94 BB F9 FE 8B 06 F3 0F 11 40 14 8B 06 C7 40 20 00 00"};

// The Overworld's native fog tint and the transient daylight input to the
// lightmap. The latter comes from the same Dimension's sky brightness.
inline constexpr Signature overworldFogColor{0x01971450,
	"55 8B EC F3 0F 10 55 10 8B 45 0C 0F 28 CA F3 0F 59 0D ?? ?? ?? ?? F3 0F 59 15 ?? ?? ?? ?? "
	"0F 10 00 8B 45 08 F3 0F 58 0D ?? ?? ?? ?? F3 0F 58 15 ?? ?? ?? ?? 0F 11 00 F3 0F 10 00"};
inline constexpr Signature baseLightSkylightStore{0x009B31EA,
	"E8 61 26 B9 00 8B 06 F3 0F 11 40 18 8B 45 F0 8B 0E 8B 40 04 8B 80 8C 00 00 00 89 41 1C"};

// Camera setup, not the second caller that calculates the hand projection.
inline constexpr Signature cameraClientStore{0x000ED41D,
	"8B 7B 08 8D 86 D0 01 00 00 50 8D 45 E8 89 7D 88 8D 4E 0C"};
inline constexpr Signature cameraFovCall{0x000ED53C,
	"8B 4D 88 8B 01 8B 80 90 02 00 00 FF D0 F3 0F 10 4D 84 6A 01 8D 88 F0 01 00 00 E8 B5 9E 8A 00"};
inline constexpr Signature cameraFovResult{0x000ED55B,
	"F3 0F 59 05 ?? ?? ?? ?? F3 0F 11 45 80 8A 47 58 F3 0F 10 87 00 01 00 00 8A F0 88 45 96 8A 47 59"};
inline constexpr Signature dimensionLevelStore{0x01543E5B,
	"8B 45 08 89 46 24 33 C0 C7 06 ?? ?? ?? ?? C7 46 04 ?? ?? ?? ?? 66 89 46 28 89 46 2C 8A 0D ?? ?? ?? ??"};
inline constexpr Signature dimensionClockLevelLoad{0x015455F0,
	"55 8B EC 51 53 8B D9 56 57 8B 7B 24 8B B7 18 01 00 00 8B CE 85 F6 75 06 8D 8F 20 01 00 00"};

// Client and hosted server each advance their own game timer. Modify the
// scaled elapsed ticks before adding the fractional remainder and counting ticks.
inline constexpr Signature clientTimerCalls{0x0014A6C7,
	"8B 8F 20 02 00 00 66 0F 6E C0 0F 5B C0 F3 0F 5E C8 F3 0F 11 8D 74 FF FF FF E8 4B EC F5 00 "
	"F3 0F 10 8D 74 FF FF FF 8B 8F 24 02 00 00 E8 38 EC F5 00"};
inline constexpr Signature serverTimerCalls{0x01025AAB,
	"8B 4F 60 83 C4 04 0F 57 C9 E8 77 38 08 00 8B 4F 64 0F 57 C9 E8 6C 38 08 00 "
	"8B 4F 54 E8 54 43 62 00 8B 87 98 00 00 00 83 F8 02"};
inline constexpr Signature minecraftTimerStore{0x01649966,
	"8B 45 2C 8D B7 88 00 00 00 C6 45 FC 09 89 47 70 8B 45 30 89 47 74 8B 45 20 89 47 78 8B 45 24 89 47 7C"};
inline constexpr Signature clientTimerUse{0x001120D7,
	"8B 07 8B CF 8B 80 58 02 00 00 FF D0 0F 10 06 8B CF 8B 40 70 F3 0F 10 48 08 8B 07 0F 11 44 24 14 C6 44 24 28 00"};
inline constexpr Signature timerTickInput{0x010A9449,
	"F3 0F 59 CA F3 0F 11 56 1C F3 0F 59 0E F3 0F 58 4E 10 F3 0F 2C C1 3B C1 66 0F 6E C0 0F 4F C1"};
inline constexpr Signature timerTickRemainder{0x010A9456,
	"F3 0F 58 4E 10 F3 0F 2C C1 3B C1 66 0F 6E C0 0F 4F C1 0F 5B C0 89 46 04 F3 0F 5C C8 F3 0F 11 4E 10"};

// Item NBT uses retail stack/Tag constructors and the local ServerPlayer's
// normal inventory setter and sync. No client inventory transactions are forged.
inline constexpr Signature serverPlayerTick{0x0102B0D0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 1C A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B D9 83 BB BC 06 00 00 00 0F 85 A4 04 00"};
inline constexpr Signature serverLevelIndirection{0x010280A0,
	"8B 41 04 8B 40 54 8B 48 6C 85 C9 74 05 8B 49 04 EB 02 33 C9 8B 89 0C 01 00 00 8B 01 FF 60 70"};
inline constexpr Signature stackSaveTag{0x0133C1E0,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 "
	"53 83 EC 48 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 75 E0 8B"};
inline constexpr Signature stackFromTag{0x01338140,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 70 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F2 8B F9 89 7D"};
inline constexpr Signature stackDestroy{0x01337800,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 8D 7E 58 C7"};
inline constexpr Signature stackMaxCount{0x0133A4A0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 10 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 33 C0 89 45 F0 8B 51 08 85 D2 74 33 8B 3A 85 FF 74"};
inline constexpr Signature createNbtTag{0x00E85E30,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 56 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 89 75 F0 0F B6 C2 89"};
inline constexpr Signature loadCompoundTag{0x00E7F910,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 38 A1 ?? ?? ?? ?? 33 C5 89 45 EC 53 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 89 4D C0 8B 45 08 8D 79 04 33 DB 89 45 C8"};
inline constexpr Signature writeCompoundTag{0x00E7F830,
	"55 8B EC 83 E4 F8 83 EC 0C 53 8B 5D 08 56 57 8B 79 04 89 5C 24 10 8B 37 3B F7 "
	"0F 84 A5 00 00 00 8D 4E 28 E8 28 FB FF FF 8B 0B 89"};
inline constexpr Signature stringByteRead{0x00E88570,
	"55 8B EC 53 8B 5D 08 57 8B F9 8B 47 04 3B 47 08 75 08 5F 32 C0 5B 5D C2 08 00 "
	"8B 07 56 FF 50 28 8B 4F 0C 8B F0 39 75 0C 0F 42 75 0C 03"};
inline constexpr Signature stringByteWrite{0x00E88560, "55 8B EC 8B 49 04 5D E9 44 8E 25 FF CC"};
inline constexpr Signature syncPlayerInventory{0x0102C360,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC 00 01 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F1 89 B5 F4 FE FF FF 64 A1 2C 00"};
inline constexpr Signature isCreativePlayer{0x012411C0,
	"8B 81 D8 18 00 00 83 F8 01 74 1D 83 F8 04 74 18 83 F8 05 75 10 8B 89 BC 02 00 00 E8 10 F0 31 00 83 F8 01 74 03 32 C0"};
inline constexpr Signature getCommandPermission{0x01245CE0, "8B 81 F0 06 00 00 8A 00 C3 CC"};
inline constexpr Signature getInventoryItem{0x012C7C30,
	"55 8B EC 56 8B 75 08 57 85 F6 78 2E 8B 79 7C B8 AB AA AA 2A 8B 89 80 00 00 00 2B CF F7 E9 C1 FA 04 8B C2 C1 E8 1F 03 C2 3B F0"};
inline constexpr Signature setInventoryItem{0x0123B6A0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 40 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 8B 7D 08 33 DB 8B 45 0C 89 45 EC 89 5D E8 85"};
inline constexpr Signature getInventorySize{0x012C6A20,
	"8B 91 80 00 00 00 B8 AB AA AA 2A 2B 51 7C F7 EA C1 FA 04 8B C2 C1 E8 1F 03 C2 C3"};

// HitResult(Vec3, Vec3, Actor&, Vec3) stores type Entity and the freshly picked Actor pointer.
inline constexpr Signature makeEntityHit{0x0164D6F0,
	"55 8B EC 8B 45 08 F3 0F 7E 00 66 0F D6 01 8B 40 08 89 41 08 8B 45 0C F3 0F 7E 00 66 0F D6 41 0C 8B 40 08 89 41 14 "
	"8B 45 14 C7 41 18 01 00 00 00 C6 41 1C 00 C7 41 20 00 00 00 00 C7 41 24 00 00 00 00 C7 41 28 00 00 00 00 "
	"F3 0F 7E 00 66 0F D6 41 2C 8B 40 08 89 41 34 8B 45 10 89 41 38 8B C1"};
inline constexpr Signature actorSaveNbt{0x010C5260,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 4C A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B D9 89 5D C4 8B 45 08 89 45 CC 8B 03 FF 90 7C 02 00 00"};

// Player owns the GameMode; both its ordinary and SurvivalMode vtables use
// the base mining implementation, with SurvivalMode adding its trial checks.
inline constexpr Signature gameModeOwner{0x012C23C0,
	"55 8B EC 8B 45 08 0F 57 C0 89 41 08 C7 01 ?? ?? ?? ?? C7 41 0C FF FF FF FF C7 41 10 FF FF FF FF C7 41 14 FF FF FF FF"};
inline constexpr Signature playerGameModeSlotStore{0x0124ECA9,
	"8D 87 28 0E 00 00 3B C2 74 0E 8B 10 89 08 85 D2 74 70 C6 45 FC 03 EB 5E 85 C9 74 66 C6 45 FC 04"};
inline constexpr Signature gameModeStartMining{0x012C2AF0,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 53 "
	"83 EC 60 A1 ?? ?? ?? ?? 33 C5 89 45 EC 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8B 7B 08 8B 43 10"};
inline constexpr Signature survivalStartMining{0x012C5930,
	"55 8B EC 83 E4 F8 80 B9 A0 00 00 00 00 74 18 80 3D ?? ?? ?? ?? 00 74 0F 6A 00 E8 21 04 00 00 32 C0 8B E5 5D C2 0C 00 "
	"FF 75 10 FF 75 0C FF 75 08 E8 8B D1 FF FF"};
inline constexpr Signature gameModeBuild{0x012C3C90,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 58 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F9 8B 4F 08 8B 01 8B 40 34 FF D0 68 C8 00 00 00 8B 08 89 4F 2C"};
inline constexpr Signature survivalBuild{0x012C59B0,
	"55 8B EC 80 B9 A0 00 00 00 00 74 0F 80 3D ?? ?? ?? ?? 00 74 06 32 C0 5D C2 08 00 5D E9 BF E2 FF FF"};
inline constexpr Signature gameModeContinueMining{0x012C34C0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC EC 00 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F9 8A 45 0C 8B 75 10 8B 5D 08 88 45 AC 8D 45 A4 50 89 75 9C"};
inline constexpr Signature miningRateCall{0x012C3776,
	"E8 D5 1A 00 00 8B 45 A8 0F 28 C8 F3 0F 59 4D B4 8B 4F 60 F3 0F 11 45 98 F3 0F 58 4F 1C"};
inline constexpr Signature miningProgressAdd{0x012C378E,
	"F3 0F 58 4F 1C F3 0F 11 4F 1C 39 47 64 0F 8F B1 00 00 00 7C 09 3B 4D A4 0F 83 A6 00 00 00"};
inline constexpr Signature blockHardnessRead{0x012C5250,
	"55 8B EC 83 EC 08 53 56 8B 75 08 8B D9 0F 57 C0 57 F3 0F 11 45 F8 8B 46 08 8B 7B 08 8B 00 0F 2F 80 C0 00 00 00"};
inline constexpr Signature regionLoadedChunk{0x01509910,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 28 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 8B 55 08 C7 45 E4 00 00 00 00 8B 46 50 85 C0 74 13 8B 4E 48 3B 0A"};
inline constexpr Signature constructionChunkStateCheck{0x015179B0,
	"8B 45 E8 85 C0 74 28 8A 40 4C 3C 09 72 21 8B 75 EC 85 F6 74 04 F0 FF 46 04 8B 55 E8"};
// The server command area factory uses this Dimension-owned ChunkSource
// when a requested area lies outside the player's chunk view.
inline constexpr Signature constructionDimensionSource{0x00F7B607,
	"8B 55 E4 8B 12 8B B2 A4 00 00 00 68 F0 00 00 00 E8 26 8E CC 00 83 C4 04 8B F8 89 7D C8"};
inline constexpr Signature constructionDimensionIdRead{0x01646957,
	"8B 87 8C 00 00 00 8B 4D B4 89 45 B0 83 C1 04 8D 45 B0 C7 45 E4 00 00 00 00 50 8D 45 E4"};
inline constexpr Signature constructionAvailableChunk{0x01517960,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 28 A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B 7D 08 0F 57 C0 8B 55 0C 89 7D CC C7 45 E0 00 00 00 00 8B 01 52 8D 55 E8 89 7D E4 52 66 0F 13 45 E8 "
	"FF 50 0C 8B 45 E8 85 C0 74 28 8A 40 4C 3C 09"};
inline constexpr Signature constructionChunkReferenceReturn{0x01517AA3,
	"8B 16 8B CE FF 52 04 8B 45 E4 8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 5B 8B 4D F0 33 CD E8 9E C6 72 00 8B E5 5D C2 08 00"};
inline constexpr std::uint32_t constructionDimensionSourceOffset = 0xA4;
inline constexpr std::uint32_t constructionDimensionIdOffset = 0x8C;
inline constexpr std::uint32_t constructionChunkStateOffset = 0x4C;
inline constexpr std::uint32_t constructionReadyChunkState = 0x09;
inline constexpr Signature actorSetMotion{0x010C49E0,
	"55 8B EC 8B 55 08 8B 02 89 81 D4 03 00 00 8B 42 04 89 81 D8 03 00 00 8B 42 08 89 81 DC 03 00 00 5D C2 04 00"};
inline constexpr Signature blockSolidMaterial{0x01406AE0,
	"8B 81 A0 00 00 00 80 78 10 00 0F 94 C0 C2 0C 00 55 8B EC 8B 4D 08 8B 41 10 80 B8 C4 1A 00 00 00"};
inline constexpr Signature blockPlacementTarget{0x012C54D0,
	"55 8B EC 8B 41 08 53 8B 5D 0C 56 8B B0 B4 02 00 00 8B CE 57 53 E8 16 4B 24 00 8B 7D 08 8B D0 8B 43 08 8B 0B 53 "
	"89 47 08 8B 42 08 89 0F 8B 4B 04 89 4F 04 8B 08 56 8B 01 8B 80 B0 01 00 00 FF D0 84 C0 8B 45 10 75 34"};
inline constexpr Signature baseBlockMayReplace{0x01406510,
	"55 8B EC 83 E4 F8 8B 89 84 00 00 00 33 C0 83 E1 02 0B C1 74 08 B0 01 8B E5 5D C2 08 00 32 C0 8B E5 5D C2 08 00"};
inline constexpr Signature blockUseLiquidTest{0x012C4767,
	"8B 46 08 8B 08 8B 81 A0 00 00 00 8A 40 08 84 C0 75 2A 8B 85 50 FF FF FF 8B 40 08 8B 00 8B 80 A0 00 00 00 8A 40 08"};

// Client presentation: same entity span as the vanilla entity pick, native
// armor/name accessors, and camera-to-player sync after camera setup.
inline constexpr Signature regionActorSpan{0x0150B4A0,
	"53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 83 EC 48 A1 ?? ?? ?? ?? 33 C5 89 45 FC 8B 43 08 56 "
	"8B F1 89 45 D4 8B 46 60 8D 56 60 8B 4B 0C 89 42 04 8B 46 10 57 89 75 D8"};
inline constexpr Signature pickActorSpanCall{0x0059E7D6,
	"8B 44 24 28 8D 8C 24 5C 01 00 00 51 6A 01 57 8D 8C 24 8C 02 00 00 89 84 24 68 01 00 00 51 8D 8C 24 54 01 00 00 "
	"0F 57 C0 51 8B 88 B4 02 00 00 66 0F 13 84 24 58 01 00 00 E8 8D CC F6 00 8B 84 24 44 01 00 00"};
inline constexpr Signature actorVisualName{0x010C8F60,
	"8B 81 1C 01 00 00 8B 91 18 01 00 00 2B C2 C1 F8 02 B9 04 00 00 00 66 3B C8 73 10 8B 42 10 85 C0 74 09 38 48 04 75 04 83 C0 0C C3"};
inline constexpr Signature actorVisualArmor{0x010C4C20,
	"55 8B EC 8B 89 94 04 00 00 8B 01 5D FF 60 14 CC 55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00"};
inline constexpr Signature mobVisualAlive{0x0121E2E0,
	"80 B9 01 03 00 00 00 75 19 8B 01 68 ?? ?? ?? ?? FF 90 00 03 00 00 F3 0F 2C 40 4C 85 C0 7E 03 B0 01 C3 32 C0 C3"};
inline constexpr Signature actorVisualInvisible{0x010C8EE0,
	"51 6A 05 6A 00 81 C1 18 01 00 00 E8 F0 C8 00 00 59 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC 6A 0E 6A 00"};
inline constexpr Signature blockVisualNameStore{0x01404102,
	"0F 11 46 08 F3 0F 7E 40 10 66 0F D6 46 18 C7 40 10 00 00 00 00 C7 40 14 0F 00 00 00 C6 00 00 C7 45 FC 01 00 00 00"};
inline constexpr Signature overworldTime{0x01547C10,
	"55 8B EC 8B 4D 08 B8 F1 19 76 05 F7 E9 F3 0F 10 05 ?? ?? ?? ?? C1 FA 09 8B C2 C1 E8 1F 03 C2 69 C0 C0 5D 00 00 2B C8 "
	"66 0F 6E C9 0F 5B C9 F3 0F 58 4D 0C"};
inline constexpr Signature localCameraSync{0x00849420,
	"55 8B EC 83 EC 14 A1 ?? ?? ?? ?? 33 C5 89 45 F8 56 8B 75 08 57 8B F9 80 BE E9 00 00 00 00 0F 84 A7 00 00 00 "
	"83 BF FC 1A 00 00 10 0F 85 9A 00 00 00 8B 8F F8 1A 00 00 8B 01 8B 80 B8 00 00 00 FF D0"};
inline constexpr Signature localCameraSyncCall{0x0014B1E9,
	"8B 44 24 14 85 C0 74 0B FF 74 24 1C 8B C8 E8 24 E2 6F 00 8B 06 8B CE"};
inline constexpr Signature cameraEuler{0x000EAD50,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 83 EC 18 56 8B F1 57 8B 7B 08 F3 0F 10 A6 8C 00 00 00 "
	"F3 0F 10 AE 80 00 00 00 0F 28 C4 F3 0F 10 9E 84 00 00 00 F3 0F 10 BE 88 00 00 00"};
inline constexpr Signature cameraActorAngles{0x00849474,
	"80 BE E8 00 00 00 00 F3 0F 10 4D F0 F3 0F 10 1D ?? ?? ?? ?? F3 0F 59 CB F3 0F 58 8E F0 00 00 00 74 0A "
	"F3 0F 10 15 ?? ?? ?? ?? EB 08 F3 0F 10 15 ?? ?? ?? ?? F3 0F 10 45 EC 8D 4D F0 8B 07 F3 0F 59 C3 51 8B CF "
	"F3 0F 11 4D F4 F3 0F 58 86 EC 00 00 00"};
inline constexpr Signature actorVisualBounds{0x010C9E60,
	"8B 11 8D 81 98 03 00 00 50 FF 52 70 C3"};

// The handlers for button.slot1 .. button.slot9 call this same native
// selector with IClientInstance in ECX and the 1-based hotbar index in EDX.
inline constexpr Signature selectHotbar{0x001085E0,
	"56 8B F1 57 8B FA 8B 06 FF 50 60 85 C0 74 49 8B 06 8B CE FF 90 2C 03 00 00 8B C8 85 C9 74 39 8B 01 8B 80 B8 00 00 00 FF D0"};
inline constexpr Signature selectHotbarStore{0x0010861C,
	"8B 06 8B CE FF 50 60 8D 4F FF 8B 80 E0 09 00 00 83 F9 08 77 07 89 48 08 C6 40 70 00 5F 5E C3"};
inline constexpr Signature selectHotbarButton{0x00703C30,
	"55 8B EC 8B 4D 0C BA 01 00 00 00 E8 A0 49 A0 FF 5D C2 08 00"};

// Local movement and its authoritative host counterpart. The collision mode
// is chosen by Actor::move itself; no metadata, packets or saved mode changes.
inline constexpr Signature actorMove{0x010BA9F0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC 20 01 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F9 89 BD 20 FF FF FF 64 A1 2C 00 00 00 8B 75 08"};
inline constexpr Signature localActorMove{0x00843B50,
	"55 8B EC 51 56 8B F1 57 8B 7D 08 8B 8E F8 1A 00 00 8B 01 FF 90 9C 02 00 00 80 78 01 00 0F 85 B7 00 00 00"};
inline constexpr Signature playerActorMove{0x012443B0,
	"55 8B EC 51 8B 45 08 56 50 8B F1 E8 30 66 E7 FF 8B 06 8B CE FF 90 98 06 00 00 83 EC 28"};
inline constexpr Signature localMoveCall{0x00843BE3,
	"E8 08 6E 87 00 8B 06 8B CE FF 90 98 06 00 00 83 EC 28"};
inline constexpr Signature serverMoveCall{0x012443BB,
	"E8 30 66 E7 FF 8B 06 8B CE FF 90 98 06 00 00 83 EC 28"};
inline constexpr Signature actorCollisionFlag{0x010BAB1F,
	"6A 2F 8D 8F 18 01 00 00 6A 00 E8 B2 AC 01 00 84 C0 75 73 8D 85 30 FF FF FF 8B CF 50"};
inline constexpr Signature actorCollisionBranch{0x010BAB2E,
	"84 C0 75 73 8D 85 30 FF FF FF 8B CF 50"};
// FullScreenEffectRenderer's inside-block draw, after the other screen effects.
inline constexpr Signature fullScreenEffectCall{0x005A04F5,
	"F3 0F 10 46 08 F3 0F 11 04 24 FF B5 74 FF FF FF FF B5 70 FF FF FF 56 E8 1F 85 3B 00 8B 8F 28 01 00 00"};
inline constexpr Signature fullScreenEffectRender{0x00958A30,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC 98 00 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 89 75 DC 8B 7D 10 8B CF 8B 45 08 F3 0F 10 55 14 89 45 D8 8B 45 0C 89 45 CC 8B 87 B4 02 00 00 89 45 D0"};
inline constexpr Signature insideBlockOverlayDraw{0x00958EC8,
	"8D 45 E4 50 57 FF 75 D0 8D 45 BC FF 75 CC 50 E8 D4 0F 00 00 8D 45 BC 8B CE 50 8D 86 28 02 00 00 50 57 FF 75 D8 E8 CE 01 00 00"};
inline constexpr Signature insideBlockOverlayDone{0x00958EF2,
	"8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 8B 4D F0 33 CD E8 5A B2 2E 01 8B E5 5D C2 10 00"};
inline constexpr std::uint32_t insideBlockOverlayActorOffset = 0x10; // [EBP + offset]
inline constexpr Signature actorStepHeightRead{0x010BADD9,
	"F3 0F 10 87 AC 01 00 00 8D 4D 94 8B 46 18 F3 0F 11 85 40 FF FF FF 0F 10 06 89 45 AC"};

// ModManager: native result checks, their owning argument frames and stock continuations.
inline constexpr Signature modFillFrame{0x00FC769D,
	"8B F1 89 75 98 8B 45 0C 8B 7D 08 89 45 88 64 A1 2C 00 00 00 89 BD 48 FF FF FF 8B 10"};
inline constexpr Signature modFillCheck{0x00FC77CE,
	"81 F9 00 80 00 00 0F 8E ?? ?? ?? ?? 8B D1 8D 8D E4 FE FF FF E8 ?? ?? ?? ?? C7 85 FC FE FF FF 00 00 00 00 BA 00 80 00 00"};
inline constexpr Signature modFillVolumeFrame{0x00FC7786,
	"89 B5 40 FF FF FF 0F 4D C8 89 BD 50 FF FF FF 89 8D 54 FF FF FF 8B C7 2B C6 89 4D B8 2B 8D 68 FF FF FF 40 8B 75 98 41 0F AF C8 "
	"8B C2 2B 85 60 FF FF FF 40 89 95 64 FF FF FF 89 55 BC 89 7D C0 0F AF C8 89 8D 5C FF FF FF"};
inline constexpr Signature modFillContinue{0x00FC792F,
	"C7 45 E0 00 00 00 00 C7 45 FC 06 00 00 00 83 7E 04 0A 7C 62 8B BD 48 FF FF FF 8B CF 8B 07 8B 40 18 FF D0"};
inline constexpr Signature modTickingFrame{0x01646881,
	"8B C1 89 45 B4 8B 4B 10 8B 7B 08 8B 73 0C 89 4D AC 8B C8 E8 57 F6 FF FF 83 F8 0A"};
inline constexpr Signature modTickingCheck{0x01646899,
	"83 F8 0A 72 0A B8 01 00 00 00 E9 AE 01 00 00 8B 45 AC 83 78 24 64 7E 07 33 C0 E9 9E 01 00 00 C7 45 C8 00 00 00 00"};
inline constexpr Signature modPistonFrame{0x013F1FA0,
	"8B 45 08 53 56 8B F1 89 45 DC 57 8B C8 8D 5E 24 53 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 83 C1 0D"};
inline constexpr Signature modPistonPlanFrame{0x013F2118,
	"8B 5D 08 56 8B 75 0C 57 88 44 24 0F 8B F9 88 44 24 1C 8A 45 14 56"};
inline constexpr Signature modPistonCheck{0x013F20C4,
	"83 F8 0C 77 15 5F 5E B0 01 5B 8B 4D FC 33 CD E8 ?? ?? ?? ?? 8B E5 5D C2 04 00"};
inline constexpr Signature modPistonArithmetic{0x013F20AE,
	"B8 AB AA AA 2A 2B 8? C4 00 00 00 F7 E9 D1 FA 8B C2 C1 E8 1F 03 C2 83 F8 0C 77 15"};
inline constexpr Signature modPistonPlanCheck{0x013F256A,
	"83 F8 0C 0F 96 C0 5F 5E 5B 8B 4C 24 30 33 CC E8 ?? ?? ?? ?? 8B E5 5D C2 10 00 8A 44 24 0E"};
inline constexpr Signature modPistonRenderFrame{0x0093257F,
	"8B 47 1C 8B 4E 04 8B 56 08 89 45 B8 8B 06 89 45 EC 8B 46 0C 89 45 CC 8B 46 10 89 45 AC 8B 41 24 89 4D BC"};
inline constexpr Signature modPistonProgressInputs{0x009326B5,
	"F3 0F 10 82 B8 00 00 00 8B 55 C4 F3 0F 5C E0 0F B6 D2 F3 0F 11 4D CC F3 0F 10 4F 0C"};
inline constexpr Signature modPistonRenderProgress{0x009326D1,
	"F3 0F 5D 0D ?? ?? ?? ?? F3 0F 59 E1 F3 0F 58 E0 F3 0F 58 25 ?? ?? ?? ?? F3 0F 11 65 C8 83 FA 05 77 52"};
inline constexpr Signature modMovingRenderFrame{0x00931CFF,
	"8B 07 8B 56 1C 89 45 B8 8B 47 04 8B 7F 0C 89 45 D8 89 55 CC 8B 88 B0 00 00 00 89 4D D4 8B 88 B4 00 00 00"};
inline constexpr Signature modMovingRenderOffsetArgs{0x00931D9F,
	"8B 4D C8 8B 7D B8 C6 40 14 01 8D 45 A8 57 F3 0F 10 59 0C 8B 4D D8 50"};
inline constexpr Signature modMovingRenderOffsetCall{0x00931DB6,
	"E8 F5 CF AB 00 8B CE F3 0F 10 58 08 F3 0F 10 50 04 F3 0F 10 08 E8 90 21 7B FF"};
inline constexpr Signature modMovingOffsetReturn{0x013EEE0D,
	"8B 43 08 C7 00 00 00 00 00 C7 40 04 00 00 00 00 C7 40 08 00 00 00 00 5F 5E 8B E5 5D 8B E3 5B C2 08 00"};
inline constexpr Signature modLiquidSpreadFrame{0x014650F0,
	"55 8B EC 51 56 8B 75 0C 8B C1 57 FF 75 18 8B 7D 08 FF 75 14 89 45 FC 56 57 E8 02 09 00 00 84 C0 0F 84 B9 00 00 00"};
inline constexpr Signature modLiquidSpreadCall{0x014651BF,
	"FF 75 18 8B 4D FC FF 75 10 56 57 E8 71 FE FF FF 5F 5E 8B E5 5D C2 14 00"};
inline constexpr Signature modLiquidSpreadDepth{0x01465040,
	"55 8B EC 53 56 57 FF 75 10 8B D9 8D 45 10 68 ?? ?? ?? ?? 50 8B 8B F0 0D 00 00 E8 71 99 53 FF "
	"8B 00 85 C0 74 7C 8B 7D 0C 8B 75 08 8B CE 6A 03 FF 75 14 50 57"};
inline constexpr Signature modRegionDimension{0x01508DCF,
	"89 77 10 89 47 14 89 57 18 0F B7 82 96 00 00 00 66 89 47 1C C7 47 20 00 00 00 00"};
inline constexpr Signature modNetherHeight{0x019709D0,
	"68 80 00 00 00 56 FF 75 08 E8 ?? ?? ?? ?? C7 45 FC 00 00 00 00 8D 4D 0C C7 03 ?? ?? ?? ?? B8 20 00 00 00"};
inline constexpr Signature modMaxPlayersCall{0x00FE9076,
	"E8 85 8A F1 FF 8B 0D ?? ?? ?? ?? 8B F8 8B 41 6C 85 C0 74 05 8B 40 08 EB 02"};
inline constexpr Signature modMaxPlayersCheck{0x00F01B20,
	"83 F9 1E 7E 08 8D 4E 1E 8D 71 E3 EB 09 3B C8 7D 05 8B C8 83 CE FF 8B 87 FC 01 00 00 89 8F FC 01 00 00 3B C1 74 18"};
inline constexpr Signature modSpongeFrame{0x014CAECE,
	"8B 7B 08 0F 57 C0 0F 11 45 C8 C7 45 D8 00 00 00 00 6A 08 C7 45 C8 00 00 00 00"};
inline constexpr Signature modSpongeDepth1{0x014CAFFE,
	"83 F8 06 0F 83 ?? ?? ?? ?? 8D 48 01 8B 45 E0 89 45 A0 8B 45 E4 89 45 A4 8B 45 E8 89 45 A8"};
inline constexpr Signature modSpongeDepth2{0x014CB067,
	"83 F8 06 73 73 8D 48 01 8B 45 E0 89 45 90 8B 45 E4 89 45 94 8B 45 E8 89 45 98"};
inline constexpr Signature modSpongeDepth3{0x014CB0B6,
	"83 F8 06 73 24 8D 48 01 8B 45 E0 89 45 80 8B 45 E4 89 45 84 8B 45 E8 89 45 88"};
inline constexpr Signature modSpongeCount{0x014CB0F4,
	"83 FE 40 77 0B 8B 55 D8 85 D2 0F 85 ?? ?? ?? ?? 85 F6 8D 4D C8 0F 95 45 C7"};
inline constexpr std::uint32_t modFillVtable = 0x025514A8;
inline constexpr std::uint32_t modFillExecute = 0x00FC7670;
inline constexpr std::uint32_t modPlayerOriginTable = 0x02550BC8;
inline constexpr std::uint32_t modServerOriginTable = 0x02550B5C;
inline constexpr std::uint32_t modVirtualOriginTable = 0x02550AF0;
inline constexpr std::uint32_t modPlayerOriginLevel = 0x008C1A00;
inline constexpr std::uint32_t modServerOriginLevel = 0x00E13AC0;
inline constexpr std::uint32_t modVirtualOriginLevel = 0x00F7E480;
inline constexpr std::uint32_t modNetworkHandlerTable = 0x0254EE94;
inline constexpr std::uint32_t modMaxPlayersTable = 0x025516AC;
inline constexpr std::uint32_t modMaxPlayersExecute = 0x00FE9010;
inline constexpr std::uint32_t modMaxPlayersSetter = 0x00F01B00;
inline constexpr std::uint32_t modMaxPlayersContinue = 0x00F01B36;
inline constexpr std::uint32_t modTickingContinue = 0x016468B8;
inline constexpr std::uint32_t modBlockSourceDimension = 0x18;
inline constexpr std::uint32_t modPistonActorVtable = 0x02591744;
inline constexpr std::uint32_t modPistonRendererVtable = 0x0252B724;
inline constexpr std::uint32_t modPistonRenderer = 0x00932530;
inline constexpr std::uint32_t modMovingActorVtable = 0x02591560;
inline constexpr std::uint32_t modMovingRendererVtable = 0x0252B70C;
inline constexpr std::uint32_t modMovingRenderer = 0x00931CB0;
inline constexpr std::uint32_t modMovingOffset = 0x013EEDB0;
inline constexpr std::uint32_t modLiquidVtable = 0x025A5E80;
inline constexpr std::uint32_t modLiquidTick = 0x014651E0;
inline constexpr Signature actorOnGroundWrite{0x010BBEEC,
	"88 8D 44 FF FF FF 88 8F 5C 01 00 00 84 D2 75 04"};
inline constexpr Signature actorFallDistanceClear{0x010C179E,
	"C7 86 58 01 00 00 00 00 00 00 80 7D 0C 00 0F 84"};
inline constexpr Signature actorInWater{0x010BA080,
	"8A 81 C9 01 00 00 C3 CC CC CC CC CC CC CC CC CC 8A 81 CA 01 00 00 C3"};
inline constexpr Signature actorInLava{0x010BA2B0,
	"55 8B EC 83 EC 38 F3 0F 10 15 ?? ?? ?? ?? F3 0F 10 0D ?? ?? ?? ?? 56 8B F1 F3 0F 10 86 9C 03 00 00 F3 0F 58 05 ?? ?? ?? ??"};
inline constexpr Signature playerSleeping{0x01241850,
	"8A 81 B8 18 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 83 E4 F8 53 8A 5D 08 56 8D B1 18 01 00 00"};
inline constexpr Signature actorSneaking{0x010C5200,
	"6A 01 6A 00 81 C1 18 01 00 00 E8 D1 05 01 00 C3 55 8B EC 83 EC 08 53 8B 5D 08"};
inline constexpr Signature localSetSneaking{0x008453F0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 44 A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F1 8B 06 8B 80 6C 01 00 00 FF D0 8B 5D 08"};
inline constexpr Signature mobSprinting{0x0121FDA0,
	"6A 03 6A 00 81 C1 18 01 00 00 E8 31 5A EB FF C3 56 8B F1 8B 06 8B 80 18 04 00 00"};
inline constexpr Signature localSetSprinting{0x008454D0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 3C A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F1 8B 06 8B 80 18 04 00 00 FF D0 8B 5D 08 3A D8"};
inline constexpr Signature localJumpFromGround{0x00848F20,
	"56 57 8B F9 6A 05 6A 5B 8D 8F 18 01 00 00 E8 AD C8 88 00 84 C0 75 13 6A 04 6A 5B 8D 8F 18 01 00 00 E8 9A C8 88 00"};
inline constexpr Signature mobJumpPower{0x0121FB10,
	"55 8B EC 83 EC 10 56 8B F1 80 7E 10 00 74 3A 80 7E 10 00 8D 4E 08 74 3C E8 93 4F F4 FF 85 C0 74 28 8B 48 4C 85 C9"};
inline constexpr Signature mobJumpMotion{0x0121ED39,
	"8B 80 3C 04 00 00 FF D0 D8 4C 24 10 B8 93 24 49 92 8B 35 ?? ?? ?? ?? D9 5C 24 14 F3 0F 10 4C 24 14 F3 0F 11 8F D8 03 00 00"};
inline constexpr Signature mobAscendLadder{0x012256C0,
	"C7 81 D8 03 00 00 CD CC 4C 3E C3 CC CC CC CC CC C7 81 D8 03 00 00 9A 99 19 3E C3"};
inline constexpr Signature localCauseFallDamage{0x00847770,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 64 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F9 89 7D B4 F3 0F 10 45 08 8D 45 90 6A 00"};
inline constexpr Signature mobCauseFallDamage{0x0121B0F0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 1C A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B D9 F3 0F 10 4D 08 E8 E9 4E 00 00 0F 57 C9 F3 0F 11 45 E4"};
inline constexpr Signature mobKnockback{0x0121A400,
	"55 8B EC 83 E4 F8 83 EC 08 56 57 8B F9 E8 DE B6 FF FF 84 C0 0F 84 6F 01 00 00 8B B7 BC 02 00 00 83 EC 54 8B CC"};
inline constexpr Signature serverKnockback{0x0102AB20,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 48 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 75 EC "
	"F3 0F 10 45 20 83 EC 14 F3 0F 11 44 24 10 F3 0F 10 45 1C"};
inline constexpr Signature serverKnockbackCall{0x0102AB8B,
	"E8 70 F8 1E 00 8B 86 18 04 00 00 F3 0F 7E 86 D4 03 00 00"};
inline constexpr Signature webEntityInside{0x015042D0,
	"55 8B EC 56 8B 75 10 8B CE 8B 06 FF 90 7C 02 00 00 3D 3F 01 00 00 75 24 80 BE 78 07 00 00 01 74 1B 80 BE 7C 07 00 00 00 74 12"};
inline constexpr Signature playerItemUseTime{0x012440C0,
	"8B 81 C8 0C 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 51 56 8B F1 8D 8E 60 0C 00 00"};
inline constexpr Signature craftingControllerStore{0x002D9EC6,
	"C7 06 ?? ?? ?? ?? C7 86 68 08 00 00 00 00 00 00 C7 86 6C 08 00 00 00 00 00 00 0F 57 C0 0F 11 86 70 08 00 00"};
// The actor-type virtual call survives the NoWeb detour at the function entry.
inline constexpr Signature webActorTypeCall{0x015042DB,
	"FF 90 7C 02 00 00 3D 3F 01 00 00 75 24 80 BE 78 07 00"};
// The integrated ServerLevel owns the DBStorage. The snapshot routine reads its saved-world directory.
inline constexpr Signature serverLevelStorageUse{0x01029390,
	"56 8B F1 8B 8E F4 1E 00 00 85 C9 74 05 E8 9E 05 5C 00 8B 8E 24 1C 00 00 5E 85 C9 74 05 8B 01 FF 60 38 C3"};
inline constexpr Signature dbStorageSnapshot{0x01610640,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 B8 48 11 00 00 E8 35 46 63 00 A1 ?? ?? ?? ??"};
inline constexpr Signature dbStoragePathRead{0x01610720,
	"8D 4E 70 0F 57 C0 C7 45 EC 00 00 00 00 83 C4 20 66 0F D6 45 E4 83 BE 84 00 00 00 10 8B 40 0C "
	"89 85 C0 FB FF FF 72 03 8B 4E 70 85 C9 0F 84 B4 04 00 00 FF B6 80 00 00 00"};
inline constexpr Signature chestControllerStore{0x0180B8AF,
	"C7 06 ?? ?? ?? ?? 83 F8 FF 74 1F 8D 43 1C 50 8D 45 E4 50 E8 B9 00 00 00 50 8D 8E 68 08 00 00 E8 6D 66 91 FE"};
inline constexpr Signature clientTopScreenName{0x00117800,
	"55 8B EC 83 E4 F8 83 EC 08 56 57 8B F9 8B 07 FF 90 38 03 00 00 8B 17 8B CF 8B F0 FF 92 3C 03 00 00 "
	"89 74 24 0C 8D 4C 24 08 8B 75 08 56 89 44 24 0C E8 1A 82 56 00 5F 8B C6 5E 8B E5 5D C2 04 00"};
inline constexpr Signature clientSceneStack{0x0011A7F0,
	"8B 81 40 03 00 00 C3 CC CC CC CC CC CC CC CC CC 8B 49 60 8B 01 FF A0 E0 01 00 00"};
inline constexpr Signature clientMainSceneStack{0x0011A800,
	"8B 49 60 8B 01 FF A0 E0 01 00 00 CC CC CC CC CC 56 8B F1 8B 06 8B 80 48 02 00 00 FF D0 8B 16"};
inline constexpr Signature sceneStackTop{0x0067ED00,
	"8B 41 04 3B 41 08 75 03 33 C0 C3 8B 41 08 8B 40 F8 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC 53 8B D9 56 57 8B 73 3C"};
inline constexpr Signature sceneStackPriority{0x0067FA97,
	"8B 42 04 8B 48 08 39 48 04 74 3A 8B 49 F8 85 C9 74 0E 8B 01 8D 55 BC 52 FF 90 00 01 00 00 EB 1B"};

// Player helpers use the integrated server's native inventory methods and
// the same local pick, game mode and scene ownership checks as the other tools.
inline constexpr Signature gameModeAttack{0x012C2850,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 54 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F9 68 C0 00 00 00 C7 45 E8 00 00 00 00 E8 B5 1B 98 00"};
inline constexpr Signature survivalAttack{0x012C58A0,
	"55 8B EC 80 B9 A0 00 00 00 00 74 0F 80 3D ?? ?? ?? ?? 00 74 06 32 C0 5D C2 04 00 5D E9 8F CF FF FF"};
inline constexpr Signature localPlayerSwing{0x008452C0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 2C A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F1 80 BE 74 05 00 00 00 74 18"};
inline constexpr Signature mobAttackAnimation{0x0121F730,
	"55 8B EC 83 EC 08 F3 0F 10 81 6C 06 00 00 F3 0F 10 89 68 05 00 00 F3 0F 5C C8 F3 0F 11 45 F8 0F 57 C0 "
	"0F 2F C1 F3 0F 11 4D FC 76 0D F3 0F 58 0D ?? ?? ?? ?? F3 0F 11 4D FC D9 45 FC D8 4D 08 D8 45 F8 8B E5 5D C2 04 00"};
inline constexpr Signature playerStartItemUse{0x012436A0,
	"55 8B EC 83 E4 F8 51 53 56 8B F1 57 8B 7D 08 8B CF 8D 9E 60 0C 00 00 53 E8 83 87 0F 00 84 C0 74 24 "
	"8A 47 16 3A 43 16 75 1C 8B 8E E0 09 00 00 8B 86 C4 0C 00 00 3B 41 08 75 0B 8A 86 C0 0C 00 00 3A 41 70 74 6C"};
inline constexpr Signature playerItemUseStore{0x0124371A,
	"89 86 C8 0C 00 00 8B 86 BC 02 00 00 80 B8 C4 1A 00 00 00 75 22 6A 04 6A 00 8D 8E 18 01 00"};
inline constexpr Signature armorItemConstructor{0x012E7DE0,
	"55 8B EC 83 EC 08 56 FF 75 0C 8B F1 FF 75 08 89 75 FC E8 D9 62 04 00 8B 45 18 8B 4D 10 89 86 40 01 00 00 "
	"C7 06 ?? ?? ?? ?? 8D 14 85 00 00 00 00 8B 44 0A 04 89 86 44 01 00 00"};
inline constexpr Signature serverSetArmor{0x0102D8A0,
	"55 8B EC 57 FF 75 0C 8B F9 FF 75 08 E8 AF 1B 22 00 FF 75 08 8B CF E8 35 3B 1F 00 5F 5D C2 08 00"};
inline constexpr Signature serverSetOffhand{0x0102D980,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 2C A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 8B 45 08 50 E8 7C 1B 22 00 0F 57 C0 8D 4D C8 56 B2 77 66 0F D6 45 E8"};
inline constexpr Signature playerEquippedTotem{0x01250460,
	"53 56 57 8B F9 6A 01 8B 8F 98 04 00 00 8B 01 FF 50 14 8B 35 ?? ?? ?? ?? 8B C8 80 79 17 00 74 2F 8B 41 08 85 C0"};
inline constexpr Signature actorHandsStore{0x010B5595,
	"8D 8F 98 04 00 00 C6 45 F3 00 E8 6C E2 01 00 C7 87 9C 04 00 00 00 00 00 00 C7 87 A0 04 00 00"};
inline constexpr Signature handContainerConstructorStore{0x01663467,
	"C7 06 ?? ?? ?? ?? 89 46 7C C7 01 00 00 00 00 C7 41 04 00 00 00 00 C7 41 08 00 00 00 00 51 C6 45 FC 01 FF 76 7C E8 4F 89 BD FF 8B C6"};
inline constexpr Signature handContainerGetStack{0x016634B0,
	"55 8B EC 56 8B 75 08 57 85 F6 78 31 8B B9 80 00 00 00 B8 AB AA AA 2A 8B 89 84 00 00 00 2B CF F7 E9 C1 FA 04 8B C2 C1 E8"};
inline constexpr Signature playerDropStack{0x0124D180,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC 34 01 00 00 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F9 83 BF B4 02 00 00 00 0F 84 56 01 00 00 8D 8F 60 0C 00 00"};
inline constexpr Signature stackCopy{0x013379D0,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 51 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 64 A3 00 00 00 00 "
	"8B F9 89 7D F0 8B 75 08 56 E8 BD 16 00 00 C7 45 FC 00 00 00 00 8D 4F 58 C7 07 ?? ?? ?? ?? C7 01 00 00 00 00 C6 41 04 00"};
inline constexpr Signature stackCanMerge{0x0133A550,
	"55 8B EC 56 57 8B F9 8B 47 08 85 C0 74 04 8B 00 EB 02 33 C0 8B 75 08 8B 4E 08 85 C9 74 04 8B 09 EB 02 33 C9 "
	"3B C1 0F 85 A1 00 00 00 8B CE E8 1D FF FF FF 3C 01 0F 86 92 00 00 00"};
inline constexpr Signature chestBlockConstructorStore{0x01435496,
	"C7 06 ?? ?? ?? ?? 50 C7 45 F0 9A 99 79 3F C7 45 F4 33 33 73 3F C7 45 F8 9A 99 79 3F C7 45 E4 CD CC CC 3C"};

inline constexpr Signature playerImmobile{0x01244990,
	"56 8B F1 80 BE C8 01 00 00 00 75 46 6A 10 6A 00 8D 8E 18 01 00 00 E8 35 0E E9 FF 84 C0 75 33 8B 06 8B CE 68 ?? ?? ?? ??"};
inline constexpr Signature paintingRender{0x008BC290,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 60 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B D9 64 A1 2C 00 00 00 8B 10"};
inline constexpr Signature chestStackRead{0x002BF820,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 1C 53 56 57 A1 ?? ?? ?? ?? 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B 55 08 83 7A 10 00 74"};
inline constexpr Signature chestAutoPlace{0x002BE860,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC B4 00 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 "
	"53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B D9 8B 03"};
inline constexpr Signature chestAutoPlaceCallback{0x002C9190,
	"55 8B EC 8B 45 10 8B 49 04 FF 30 FF 75 0C 68 FF FF FF 7F E8 B8 56 FF FF 33 C0 5D C2 0C 00 CC CC 55 8B EC 8B 45 10 8B 49"};
inline constexpr Signature chestCanInteract{0x005452B0,
	"56 57 8B F9 8B B7 00 06 00 00 8B 4E 10 8B 01 FF 50 60 85 C0 74 5B 8B 4E 10 8B 01 FF 50 60 8B C8 8B 10 "
	"8B 82 7C 01 00 00 FF D0 84 C0 74 43 8B 4E 10 8B 01 FF 50 60 80 B8 01 03 00 00 00 75 32 "
	"8B 87 00 06 00 00 8B B7 68 08 00 00 8B 48 10 8B 01 FF 50 60 8B C8 E8 F6 3A 30 00"};
inline constexpr Signature chestLeave{0x003AAEC0,
	"C6 81 B8 05 00 00 01 C3 CC CC CC CC CC CC CC CC 55 8B EC 83 E4 F8 83 EC 14"};
inline constexpr Signature chestManagerStack{0x01279C60,
	"55 8B EC 83 EC 0C A1 ?? ?? ?? ?? 33 C5 89 45 FC 8B 45 08 56 57 8B F1 C7 45 F8 00 00 00 00 8B 78 18 50 8D"};
inline constexpr Signature containerModelStack{0x012A0640,
	"55 8B EC 56 8B 75 08 57 85 F6 78 2B 8B 79 6C B8 AB AA AA 2A 8B 49 70 2B CF F7 E9 C1 FA 04 8B C2 C1 E8 1F 03 C2 3B F0 7D 0E"};
inline constexpr Signature flyingItemRender{0x001AD630,
	"55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 81 EC B4 02 00 00 A1 ?? ?? ?? ?? 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B F9 8B 5D 0C 8D 45 D0 50 89 9D 44 FD FF"};
inline constexpr Signature flyingItemElapsed{0x001AD6CC,
	"0F 2F 0D ?? ?? ?? ?? F3 0F 11 8D 4C FD FF FF 76 7B C6"};

inline constexpr std::uint32_t paintingRendererVtable = 0x0252B2A0;
inline constexpr std::uint32_t paintingVtable = 0x025792BC;
inline constexpr std::uint32_t paintingRenderSlot = 0x2;
inline constexpr std::uint32_t playerImmobileSlot = 0x55;
inline constexpr std::uint32_t flyingItemRendererVtable = 0x024E9900;
inline constexpr std::uint32_t flyingItemRenderSlot = 0xF;
inline constexpr std::uint32_t chestStackSlot = 0x32;
inline constexpr std::uint32_t chestCanInteractSlot = 0x23;
inline constexpr std::uint32_t chestLeaveSlot = 0xD;
inline constexpr std::uint32_t chestLeaveRequestedOffset = 0x5B8;
inline constexpr std::uint32_t chestManagerOffset = 0x85C;
inline constexpr std::uint32_t chestManagerVtable = 0x025D0A10;
inline constexpr std::uint32_t chestManagerStackSlot = 0x2;
inline constexpr std::uint32_t levelContainerModelVtable = 0x0257FC8C;
inline constexpr std::uint32_t containerModelStackSlot = 0x8;

inline constexpr std::uint32_t clientInstanceVtable = 0x024E5FAC;
inline constexpr std::uint32_t minecraftGameVtable = 0x024E8938;
inline constexpr std::uint32_t minecraftGameInterfaceVtable = 0x024E8960;
inline constexpr std::uint32_t minecraftGameInterfaceOffset = 0x18;
inline constexpr std::uint32_t clientFactoryGameArg = 0x001720AE;  // LEA of the IMinecraftGame base before constructing ClientInstance
inline constexpr std::uint32_t localPlayerVtable = 0x02528D94;
inline constexpr std::uint32_t guiDataVtable = 0x024EB944;
inline constexpr std::uint32_t serverInstanceVtable = 0x025528E8;
inline constexpr std::uint32_t screenModelClientOffset = 0x10;
inline constexpr std::uint32_t clientGameOffset = 0x60;  // IMinecraftGame*, not the complete MinecraftGame object
inline constexpr std::uint32_t clientMinecraftOffset = 0x64;
inline constexpr std::uint32_t clientPlayerOffset = 0xAC;
inline constexpr std::uint32_t clientGuiOffset = 0x37C;
inline constexpr std::uint32_t localServerOffset = 0x1C0;  // MinecraftGame's own ServerInstance
inline constexpr std::uint32_t playerPositionOffset = 0x3BC;
inline constexpr std::uint32_t playerFeetYOffset = 0x39C;  // AABB lower Y
inline constexpr std::uint32_t playerDimensionOffset = 0xB4;

inline constexpr std::uint32_t uiContextVtable = 0x0252D3CC;
inline constexpr std::uint32_t uiSceneVtable = 0x025206D4;
inline constexpr std::uint32_t uiSceneShowingMenuSlot = 0x2F;
inline constexpr std::uint32_t hudControllerVtable = 0x024FB820;
inline constexpr std::uint32_t screenModelVtable = 0x0251D52C;
inline constexpr std::uint32_t screenModelControlVtable = 0x0251EA74;
inline constexpr std::uint32_t primaryMouse = 0x024E2700;
inline constexpr std::uint32_t uiContextClientOffset = 0x4;
inline constexpr std::uint32_t uiContextSceneOffset = 0x70;
inline constexpr std::uint32_t uiContextFontOffset = 0x58;
inline constexpr std::uint32_t uiSceneViewOffset = 0x18;
inline constexpr std::uint32_t uiViewControllerOffset = 0x38;
inline constexpr std::uint32_t sceneStackVtable = 0x0251FC24;
inline constexpr std::uint32_t sceneStackTopSlot = 0x9;
inline constexpr std::uint32_t sceneStackBeginOffset = 0x4;
inline constexpr std::uint32_t sceneStackEndOffset = 0x8;
inline constexpr std::uint32_t clientMainSceneStackSlot = 0xCF;
inline constexpr std::uint32_t clientSceneStackSlot = 0xCE;
inline constexpr std::uint32_t clientTopScreenNameSlot = 0x75;
inline constexpr std::uint32_t uiControllerModelOffset = 0x600;
inline constexpr std::uint32_t guiRawSizeOffset = 0xC;
inline constexpr std::uint32_t guiScaledSizeOffset = 0x1C;

inline constexpr std::uint32_t levelBlockHitOffset = 0x604;
inline constexpr std::uint32_t hitTypeOffset = 0x61C;
inline constexpr std::uint32_t hitFaceOffset = 0x620;
inline constexpr std::uint32_t hitBlockOffset = 0x624;
inline constexpr std::uint32_t hitActorOffset = 0x63C;
inline constexpr std::uint32_t playerPitchYawOffset = 0xD8;
inline constexpr std::uint32_t playerRegionOffset = 0x2B4;
inline constexpr std::uint32_t playerClientOffset = 0x1AF8;
inline constexpr std::uint32_t playerInventoryOffset = 0x9E0;
inline constexpr std::uint32_t playerGameModeOffset = 0xE28;
inline constexpr std::uint32_t playerMotionOffset = 0x3D4;
inline constexpr std::uint32_t actorSetMotionSlot = 0x25;
inline constexpr std::uint32_t localPlayerTickSlot = 0x27;
inline constexpr std::uint32_t actorMoveSlot = 0x13;
inline constexpr std::uint32_t actorSetPositionSlot = 0xC;
inline constexpr std::uint32_t actorOnGroundOffset = 0x15C;
inline constexpr std::uint32_t actorStepHeightOffset = 0x1AC;
inline constexpr std::uint32_t actorFallDistanceOffset = 0x158;
inline constexpr std::uint32_t actorWaterSlot = 0x40;
inline constexpr std::uint32_t actorLavaSlot = 0x44;
inline constexpr std::uint32_t playerSleepingSlot = 0x59;
inline constexpr std::uint32_t actorSneakingSlot = 0x5B;
inline constexpr std::uint32_t actorSetSneakingSlot = 0x5C;
inline constexpr std::uint32_t mobSprintingSlot = 0x106;
inline constexpr std::uint32_t mobSetSprintingSlot = 0x107;
inline constexpr std::uint32_t mobJumpPowerSlot = 0x10F;
inline constexpr std::uint32_t playerGroundJumpSlot = 0x151;
inline constexpr std::uint32_t mobLadderSlot = 0x14D;
inline constexpr std::uint32_t actorFallDamageSlot = 0xAD;
inline constexpr std::uint32_t mobKnockbackSlot = 0x102;
inline constexpr std::uint32_t playerItemUseSlot = 0x11D;
inline constexpr std::uint32_t playerItemUseTimerOffset = 0xCC8;
inline constexpr std::uint32_t mobAttackAnimationSlot = 0x11C;
inline constexpr std::uint32_t localPlayerSwingSlot = 0xCC;
inline constexpr std::uint32_t gameModeAttackSlot = 0xE;
inline constexpr std::uint32_t setArmorSlot = 0x8F;
inline constexpr std::uint32_t setOffhandSlot = 0x98;
inline constexpr std::uint32_t equippedTotemSlot = 0x99;
inline constexpr std::uint32_t playerDropStackSlot = 0xD8;
inline constexpr std::uint32_t armorItemVtable = 0x02582EA4;
inline constexpr std::uint32_t armorItemSlotOffset = 0x140;
inline constexpr std::uint32_t armorItemDefenseOffset = 0x144;
inline constexpr std::uint32_t actorHandContainerOffset = 0x498;
inline constexpr std::uint32_t handContainerVtable = 0x025BE27C;
inline constexpr std::uint32_t stackUserTagOffset = 0x10;
inline constexpr std::uint32_t nativeEmptyStack = 0x02B27228;
inline constexpr std::uint32_t chestBlockVtable = 0x02599C64;
inline constexpr std::uint32_t webBlockVtable = 0x025B6690;
inline constexpr std::uint32_t webEntityInsideSlot = 0x68;
inline constexpr std::uint32_t craftingControllerVtable = 0x024F5564;
inline constexpr std::uint32_t chestControllerVtable = 0x025C10C4;
inline constexpr std::uint32_t gameModePlayerOffset = 0x8;
inline constexpr std::uint32_t gameModeVtable = 0x0258220C;
inline constexpr std::uint32_t survivalModeVtable = 0x0258225C;
inline constexpr std::uint32_t gameModeStartMiningSlot = 0x1;
inline constexpr std::uint32_t gameModeContinueMiningSlot = 0x3;
inline constexpr std::uint32_t gameModeBuildSlot = 0x6;
inline constexpr std::uint32_t gameModeMiningProgressOffset = 0x1C;
inline constexpr std::uint32_t blockSourceVtable = 0x025B7F44;
inline constexpr std::uint32_t blockSourceHeightOffset = 0x1C;
inline constexpr std::uint32_t itemStackVtable = 0x02587CD8;
inline constexpr std::uint32_t stackItemOffset = 0x8;
inline constexpr std::uint32_t itemIdOffset = 0x56;
inline constexpr std::uint32_t itemTileNameOffset = 0x58;
inline constexpr std::uint32_t itemNameOffset = 0x70;
inline constexpr std::uint32_t itemBlockOffset = 0x11C;
inline constexpr std::uint32_t blockVtable = 0x025946F8;
inline constexpr std::uint32_t blockLegacyOffset = 0x8;
inline constexpr std::uint32_t blockVisualNameOffset = 0x8;
inline constexpr std::uint32_t blockLegacyVtable = 0x02594720;
inline constexpr std::uint32_t airBlockVtable = 0x02591F08;
inline constexpr std::uint32_t bedrockBlockVtable = 0x025939F4;
inline constexpr std::uint32_t blockLegacyHardnessOffset = 0xC0;
inline constexpr std::uint32_t blockMaterialOffset = 0xA0;
inline constexpr std::uint32_t materialBlocksMotionOffset = 0x10;
inline constexpr std::uint32_t materialLiquidOffset = 0x8;
inline constexpr std::uint32_t blockMayReplaceSlot = 0x6C;
inline constexpr std::uint32_t commandBlockVtable = 0x0259B124;
inline constexpr std::uint32_t structureBlockVtable = 0x025B2A58;
inline constexpr std::uint32_t levelRendererPlayerVtable = 0x0252CC4C;
inline constexpr std::uint32_t rendererClientOffset = 0x10B0;
inline constexpr std::uint32_t clientLevelRendererSlot = 0xA4;
inline constexpr std::uint32_t levelRendererPlayerOffset = 0x1F0;
inline constexpr std::uint32_t rendererCameraOriginOffset = 0x2D0;
inline constexpr std::uint32_t rendererSelectionMaterialOffset = 0x1070;
inline constexpr std::uint32_t playScreenVtable = 0x0251C9DC;
inline constexpr std::uint32_t playScreenPickSlot = 0x61;
inline constexpr std::uint32_t playScreenClientOffset = 0x128;
inline constexpr std::uint32_t cursorLimitStackOffset = 0x54;
inline constexpr std::uint32_t hitPointInResultOffset = 0x2C;
inline constexpr std::uint32_t itemUseBlockTransactionVtable = 0x025821DC;
inline constexpr std::uint32_t validateBlockActionSlot = 0x3;
inline constexpr std::uint32_t blockActionKindOffset = 0x34;
inline constexpr std::uint32_t blockActionPositionOffset = 0x38;
inline constexpr std::uint32_t blockActionDistanceRegister = 0x3;
inline constexpr std::uint32_t blockActionLimitRegister = 0x4;
inline constexpr std::uint32_t baseLightBuilderVtable = 0x0252D078;
inline constexpr std::uint32_t netherLightBuilderVtable = 0x025C5384;
inline constexpr std::uint32_t lightDataBuilderSlot = 0x4;
inline constexpr std::uint32_t baseLightDataVtable = 0x024E6504;
inline constexpr std::uint32_t lightDataGammaOffset = 0x14;
inline constexpr std::uint32_t lightDataSkylightOffset = 0x18;
inline constexpr std::uint32_t overworldDimensionVtable = 0x025D1EC4;
inline constexpr std::uint32_t overworldFogSlot = 0x27;
inline constexpr std::uint32_t overworldTimeSlot = 0x35;
inline constexpr std::uint32_t dimensionLevelOffset = 0x24;
inline constexpr std::uint32_t cameraClientFrameOffset = 0x78; // [EBP - offset]
inline constexpr std::uint32_t rendererGetFov = 0x00997410;
inline constexpr std::uint32_t handFovCall = 0x005A08B8;
inline constexpr std::uint32_t cameraQuaternionOffset = 0x80;
inline constexpr std::uint32_t cameraFrontOffset = 0xE8;
inline constexpr std::uint32_t cameraSyncEnabledOffset = 0xE9;
inline constexpr std::uint32_t cameraPitchBiasOffset = 0xEC;
inline constexpr std::uint32_t cameraYawBiasOffset = 0xF0;
inline constexpr std::uint32_t optionsGetGamma = 0x007FA730;
inline constexpr std::uint32_t actorRenderScreenContextOffset = 0x1C;
inline constexpr std::uint32_t screenContextTessellatorOffset = 0x68;
inline constexpr std::uint32_t screenContextColorOffset = 0x1C;
inline constexpr std::uint32_t tessellatorTranslationOffset = 0xBC;
inline constexpr std::uint32_t tessellatorBlockedOffset = 0x139;
inline constexpr std::uint32_t tessellatorBuildingOffset = 0x16C;

inline constexpr std::uint32_t serverMinecraftVtable = 0x025BDDB0;
inline constexpr std::uint32_t serverLevelVtable = 0x02552AB4;
inline constexpr std::uint32_t serverLevelStorageSlot = 0x1C;
inline constexpr std::uint32_t serverLevelStorageOffset = 0x1C24;
inline constexpr std::uint32_t dbStorageVtable = 0x025BCF5C;
inline constexpr std::uint32_t dbStorageSnapshotSlot = 0x15;
inline constexpr std::uint32_t dbStoragePathOffset = 0x70;
inline constexpr std::uint32_t serverPlayerVtable = 0x02552BF0;
inline constexpr std::uint32_t remotePlayerVtable = 0x02529748;
inline constexpr std::uint32_t actorVtable = 0x02555F68;
inline constexpr std::uint32_t pigVtable = 0x02560720;
inline constexpr std::uint32_t actorSaveSlot = 0x9B;
inline constexpr std::uint32_t actorBoundsOffset = 0x398;
inline constexpr std::uint32_t actorNameSlot = 0x38;
inline constexpr std::uint32_t actorTypeSlot = 0x9F;
inline constexpr std::uint32_t hitResultSize = 0x5C;
inline constexpr std::uint32_t actorArmorSlot = 0x90;
inline constexpr std::uint32_t actorArmorContainerOffset = 0x494;
inline constexpr std::uint32_t actorAliveSlot = 0x5F;
inline constexpr std::uint32_t actorInvisibleSlot = 0x34;
inline constexpr std::uint32_t playerInventoryVtable = 0x02579F70;
inline constexpr std::uint32_t inventoryVtable = 0x02579734;
inline constexpr std::uint32_t compoundTagVtable = 0x0254B310;
inline constexpr std::uint32_t stringByteInputVtable = 0x0254B6F0;
inline constexpr std::uint32_t stringByteOutputVtable = 0x0254B720;
inline constexpr std::uint32_t serverMinecraftOffset = 0x54;
inline constexpr std::uint32_t serverTimerOffset = 0x60;
inline constexpr std::uint32_t minecraftLevelHandleOffset = 0x6C;
inline constexpr std::uint32_t minecraftTimerOffset = 0x70;
inline constexpr std::uint32_t advanceTimer = 0x010A9330;
inline constexpr std::uint32_t levelHandleLevelOffset = 0x4;
inline constexpr std::uint32_t actorLevelOffset = 0x2BC;
inline constexpr std::uint32_t actorUniqueIdOffset = 0xC8;
inline constexpr std::uint32_t playerPermissionsOffset = 0x6F0;
inline constexpr std::uint32_t selectedSlotOffset = 0x8;
inline constexpr std::uint32_t backingInventoryOffset = 0x74;
inline constexpr std::uint32_t itemStackSize = 0x60;
inline constexpr std::uint32_t stackCountOffset = 0x16;
// Exclusive bound of the data RVAs used by this profile. Extra PE sections are allowed.
inline constexpr std::uint32_t nativeDataEnd = nativeEmptyStack + itemStackSize;

inline constexpr std::uint32_t serverTickSlot = 0x27;
inline constexpr std::uint32_t creativePlayerSlot = 0xD5;
inline constexpr std::uint32_t commandPermissionSlot = 0xBE;
inline constexpr std::uint32_t syncInventorySlot = 0x142;
inline constexpr std::uint32_t getInventoryItemSlot = 0x5;
inline constexpr std::uint32_t setInventoryItemSlot = 0xA;
inline constexpr std::uint32_t getInventorySizeSlot = 0xE;
inline constexpr std::uint32_t tagWriteSlot = 0x2;
inline constexpr std::uint32_t tagLoadSlot = 0x3;
inline constexpr std::uint32_t stringByteRawSlot = 0x9;

}  // namespace Horion::Win32::Profile
