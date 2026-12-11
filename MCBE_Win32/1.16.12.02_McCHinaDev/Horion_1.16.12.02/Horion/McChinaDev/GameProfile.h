#pragma once

#include <cstdint>
#include <string_view>

namespace Horion::McChinaDev::Profile {

// The desktop ModSDKClient PE32 supplied as unpacked_Minecraft.Windows.exe.
// Its relocations are stripped. Code signatures use the preferred image base.
inline constexpr std::uint32_t timestamp = 0x60B77733;
inline constexpr std::uint32_t preferredBase = 0x00420000;
inline constexpr std::uint32_t imageSize = 0x0859B000;
inline constexpr std::uint32_t entryPoint = 0x00005754;
inline constexpr std::uint32_t headerSize = 0x00000600;
inline constexpr std::uint32_t textRva = 0x00001000;
inline constexpr std::uint32_t textSize = 0x04F61000;
inline constexpr std::uint32_t textRawSize = 0x04F60800;
inline constexpr std::uint32_t visualVtableEnd = 0x0610A000;

struct Signature {
	std::uint32_t rva;
	std::string_view bytes;
};

inline constexpr Signature submitChat{0x00672490,
	"55 8B EC 6A FF 68 8B 17 AE 04 64 A1 00 00 00 00 50 81 EC 84 00 00 00 A1 24 1F 5C 06 "
	"33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 75 98 C7 45 C4 00 00 00 00 8B 8E 20 06 00 00"};
inline constexpr Signature displayMessage{0x005CA320,
	"55 8B EC 6A FF 68 08 33 AD 04 64 A1 00 00 00 00 50 83 EC 48 53 56 57 A1 24 1F 5C 06 "
	"33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B D9 8B 7D 08"};
inline constexpr Signature assignString{0x0034CA50,
	"55 8B EC 83 EC 0C 8B 45 08 53 56 8B F1 89 45 FC 57 8B 7D 0C 8B 4E 14 89 4D F4 3B F9"};
inline constexpr Signature destroyString{0x0033F8F0,
	"56 8B F1 8B 4E 14 83 F9 10 72 27 8B 06 41 81 F9 00 10 00 00 72 12 8B 50 FC 83 C1 23 "
	"2B C2 83 C0 FC 83 F8 1F 77 1F 8B C2 51 50 E8 D3 9E CF FF"};
inline constexpr Signature getGuiData{0x00406BE0,
	"8B 81 BC 04 00 00 C3 CC CC CC CC CC CC CC CC CC 8B 81 BC 04"};

// Independent read-only position bindings, anchored in the desktop client factory
// and integrated ServerInstance startup, rather than the UWP object's layout.
inline constexpr Signature clientFactoryInterface{0x00457694,
	"8D 42 08 8A 4B 04 83 C2 18 51 56 50 52 52 8B CF E8 1D E3 C8 FF 8B 45 94 EB 02"};
inline constexpr Signature clientGameStore{0x003F1438,
	"C7 07 84 B4 39 05 C7 47 08 88 BB 39 05 C7 47 44 A4 BB 39 05 C7 47 48 D0 BB 39 05 "
	"C7 47 54 00 00 00 00 89 47 64 C7 47"};
inline constexpr Signature integratedServerStore{0x004990EC,
	"E8 13 0E BF FF 8B C8 EB 02 33 C9 8D 86 DC 01 00 00 8D 95 20 E4 FF FF 89 45 E0 3B C2 74 0E 8B 10 89 08 85 D2"};
inline constexpr Signature getLocalPlayer{0x004072A0,
	"8B 81 B4 00 00 00 C3 CC CC CC CC CC CC CC CC CC 8B 81 B4 00"};
inline constexpr Signature getActorPosition{0x02218A10,
	"8D 81 EC 03 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 53 56 8B F1 57"};
inline constexpr Signature actorPositionStore{0x0222EAAB,
	"89 86 EC 03 00 00 8B 42 04 89 86 F0 03 00 00 8B 42 08 89 86 F4 03 00 00 E8 59 1D E2 FD 80 BE B8 00 00 00"};

inline constexpr Signature renderScreenView{0x00C5CFC0,
	"55 8B EC 6A FF 68 13 1D B8 04 64 A1 00 00 00 00 50 81 EC AC 01 00 00 A1 24 1F 5C 06 "
	"33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 BD 5C FE FF FF 8B 45 08"};
inline constexpr Signature updateClient{0x00406010,
	"55 8B EC 83 EC 20 A1 24 1F 5C 06 33 C5 89 45 FC 53 56 8B F1 57 8B 7D 08 8B 06 8B 80 E4 00 00 00 FF D0 8B 16 8B CE"};
inline constexpr Signature windowProc{0x01541280,
	"55 8B EC E8 5D 22 AC FE FF 75 14 FF 75 10 FF 75 0C FF 75 08 50 E8 D6 61 AF FE 5D C2 10 00"};
inline constexpr Signature windowProcRegistration{0x0153DCDC,
	"C7 85 0C FE FF FF DE 6D 42 00 C7 85 10 FE FF FF 00 00 00 00"};
inline constexpr Signature uiContextFields{0x012F4FB0,
	"8B 45 0C 89 41 08 C7 01 40 6F 4B 05 89 79 04"};
inline constexpr Signature uiContextSceneStore{0x012F50DD,
	"8B 45 10 89 81 94 00 00 00 8B C1 0F 11 81 98 00"};
inline constexpr Signature uiSceneRenderPath{0x00C62803,
	"57 56 FF 77 14 E8 23 84 3B FF 8B 4F 18 8D 85 14 FF FF FF 50 C6 45 FC 03 E8 33 ED 4A FF"};
inline constexpr Signature uiHudControllerLoad{0x00C5DB80,
	"8B 85 5C FE FF FF 52 8B 48 38 8B 01 FF 50 08 8B 85 68"};
inline constexpr Signature guiViewportStore{0x005CD440,
	"55 8B EC 8B 45 08 0F 10 00 0F 11 41 0C F3 0F 7E 40 10 66 0F D6 41 1C C6 41 24 01 5D C2 04 00"};
inline constexpr Signature getFont{0x005BC5B0,
	"56 8B F1 83 3E 00 75 40 6A 01 68 B8 BE 3B 05 68 98 BD 3B 05 6A 28 6A 00 6A 00 68 58 BE 3B 05 68 D0 BE"};
inline constexpr Signature measureUiText{0x012F9730,
	"55 8B EC 8B 4D 08 FF 75 14 F3 0F 10 45 10 51 8B 01 F3 0F 11 04 24 FF 75 0C FF 50 20 5D C2 10 00 CC CC"};
inline constexpr Signature drawUiText{0x012F74A0,
	"55 8B EC 83 EC 0C 53 8B 5D 0C 56 8B F1 57 8D 4E 50 E8 1B 1D E2 FE 8B 4D 1C 8D 7E 24 83 C6 70 C7 45 F4"};
inline constexpr Signature flushUiText{0x012F9300,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 6A FF 68 10 82 C2 04 64 A1 00 00 00 00 50"};
inline constexpr Signature fillUiRectangle{0x012F82A0,
	"55 8B EC 83 EC 10 56 8B F1 E8 8B 30 D6 FE 8B 55 0C 8B C8 8D 45 F0 50 8B 45 08 83 EC 10 F3 0F 10 02 F3"};
inline constexpr Signature clientTopScene{0x00408680,
	"56 8B F1 8B 06 FF 90 68 03 00 00 8B C8 E8 01 60 C9 FF 8B 16 8B CE 84 C0 74 0E FF 92 6C 03 00 00 8B C8 5E "
	"E9 81 0F C5 FF FF 92 68 03 00 00 8B C8 5E E9 73 0F C5 FF"};
inline constexpr Signature clientSceneStack{0x004064E0,
	"8B 81 80 04 00 00 C3 CC CC CC CC CC CC CC CC CC 8A 81 CC 04 00 00"};
inline constexpr Signature clientMainSceneStack{0x00407350,
	"8B 49 64 8B 01 FF A0 F8 01 00 00 CC CC CC CC CC 8B 41 64 C3 CC CC CC CC"};
inline constexpr Signature mainSceneStackLoad{0x004A61DF,
	"8B 86 5C 01 00 00 5E C3 CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature sceneStackTop{0x00C0CE80,
	"8B 41 04 3B 41 08 75 03 33 C0 C3 8B 41 08 8B 40 F8 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC 55 8B EC"};
inline constexpr Signature isMouseGrabbed{0x004073A0,
	"56 8B F1 8B 06 8B 80 74 02 00 00 FF D0 84 C0 74 15 8B 4E 64 8B 01 8B 80 98 01 00 00 FF D0 84 C0 74 04 B0 01 5E C3"};
inline constexpr Signature grabMouse{0x00408E30,
	"56 8B F1 8B 06 8B 80 74 02 00 00 FF D0 84 C0 74 0C 8B 4E 64 5E 8B 01 FF A0 30 02 00 00 5E C3"};
inline constexpr Signature releaseMouse{0x004104F0,
	"56 8B F1 8B 06 8B 80 74 02 00 00 FF D0 84 C0 74 0C 8B 4E 64 5E 8B 01 FF A0 34 02 00 00 5E C3"};
inline constexpr Signature mouseGrabState{0x004A62F0,
	"8A 81 68 01 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 0F B6 45 0C"};
inline constexpr Signature mouseGrabStore{0x004A8C58,
	"80 BE 68 01 00 00 00 75 4A E8 30 DA B9 FF 8B C8 8B 10 FF 92 A0 02 00 00 8B C8 E8 BF 31 B8 FF "
	"84 C0 75 30 8D 45 E8 C6 86 68 01 00 00 01 50"};
inline constexpr Signature mouseReleaseStore{0x004B5B46,
	"8D 45 E8 C6 86 68 01 00 00 00 50 E8 5F B5 B8 FF 83 C4 04 8B C8 C7 45 FC 00 00 00 00 E8 36 50 BD FF 8B C8 8B 10 FF 52"};
inline constexpr Signature setActorRotation{0x0222EDC0,
	"55 8B EC 8B 45 08 56 8B F1 51 F3 0F 10 40 04 F3 0F 11 04 24 F3 0F 11 86 DC 00 00 00 8B 00 "
	"89 86 D8 00 00 00 E8 3C F7 EC FD D9 5D 08 F3 0F 10 45 08 F3 0F 5C"};

// The desktop builders return temporary BaseLightData via a unique_ptr out
// argument. The camera and fog paths both originate in the client renderer.
inline constexpr Signature getClientLevel{0x00407130,
	"8B 49 68 E9 66 E8 CD FF CC CC CC CC CC CC CC CC 8B 41 74 C3"};
inline constexpr Signature getMinecraftLevel{0x03009520,
	"8B 41 6C 85 C0 74 04 8B 40 04 C3 33 C0 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature getClientRenderer{0x00407140,
	"8B 41 74 C3 CC CC CC CC CC CC CC CC CC CC CC CC 8B 49 74 E8 44 7E CB FF 8B C8 E9 8F 41 C5 FF"};
inline constexpr Signature getPlayerRenderer{0x0125B2C0,
	"8D 81 30 02 00 00 C3 CC CC CC CC CC CC CC CC CC 8D 81 30 02 00 00 C3 CC CC CC CC CC CC CC CC CC 8B 81 1C 02 00 00 C3"};
inline constexpr Signature rendererClientStore{0x01284F00,
	"8B 45 C4 8D 8B FC 14 00 00 8B 7D 94 89 83 F0 14 00 00 8B 45 98 89 83 F8 14 00 00 8B 45 20 89 BB F4 14 00 00"};
inline constexpr Signature buildBaseLightData{0x012BE870,
	"55 8B EC 6A FF 68 F8 33 C2 04 64 A1 00 00 00 00 50 83 EC 20 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 89 4D EC 8B 75 08 8B 7D 0C 89 75 E4"};
inline constexpr Signature buildNetherLightData{0x035B6100,
	"55 8B EC 6A FF 68 78 11 FC 04 64 A1 00 00 00 00 50 83 EC 0C 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B 75 08 8B 7D 0C 89 75 E8 C7 45"};
inline constexpr Signature baseLightDataConstructor{0x012BDF90,
	"C7 01 E8 BB 39 05 0F 10 05 D8 DA 5B 06 C7 41 14 00 00 00 00 C7 41 18 00 00 00 00 0F 11 41 04"};
inline constexpr Signature baseLightGammaStore{0x012BE967,
	"8B C8 E8 7B 58 D7 FE 8B 06 D9 5D F0 F3 0F 10 45 F0 F3 0F 11 40 14 8B 06 C7 40 20 00 00 00 00"};
inline constexpr Signature netherLightGammaStore{0x035B61B4,
	"8B C8 E8 2E E0 A7 FC 8B 06 D9 5D F0 F3 0F 10 45 F0 F3 0F 11 40 14 8B 06 C7 40 20 00 00 00 00"};
inline constexpr Signature baseLightSkylightStore{0x012BE925,
	"8B 06 0F 11 40 04 8B 45 EC 8B 48 04 E8 0C A8 DE FE 8B 06 D9 5D F0 F3 0F 10 45 F0 F3 0F 11 40 18 8D 45 F0 50"};
inline constexpr Signature dimensionLevelLoad{0x02D39FB0,
	"55 8B EC 51 56 57 8B F9 8B 4F 24 E8 D5 DD 2E FD 51 8B CC 8B F0 6A 01 E8 F7 0B 32 FD 8B CE E8 A8 C9 3E FD 0F 57 C0 84 C0 75"};
inline constexpr Signature setupCameraFog{0x0127CDD0,
	"55 8B EC 6A FF 68 CB EC C1 04 64 A1 00 00 00 00 50 81 EC 90 00 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 75 98 8B 45 08 51 8B 8E 78 09 00 00"};
inline constexpr Signature setupPlayerFogCall{0x01296FC2,
	"F3 0F 10 45 0C F3 0F 11 04 24 50 E8 17 FE DA FE 8B 8F F0 14 00 00 8B 01 8B 40 70 FF D0"};
inline constexpr Signature cameraFogColorCall{0x0127D78B,
	"8B 8E 78 09 00 00 8D 95 6C FF FF FF 51 0F 10 00 0F 11 07 8B 01 F3 0F 10 45 90 F3 0F 11 04 24 57 "
	"8B 80 9C 00 00 00 52 FF D0 8B CF 0F 10 00 0F 11 07"};
inline constexpr Signature overworldFogColor{0x0396B9D0,
	"55 8B EC F3 0F 10 55 10 8B 45 0C 0F 28 CA F3 0F 59 0D E4 0A 75 05 F3 0F 59 15 20 63 5B 05 0F 10 00 8B 45 08 "
	"F3 0F 58 0D A8 29 3B 05"};
inline constexpr Signature rendererGetFov{0x0128D740,
	"55 8B EC 83 EC 18 A1 24 1F 5C 06 33 C5 89 45 FC 80 7D 0C 00 F3 0F 10 05 48 D9 4A 05 56 8B F1 F3 0F 11 45 F8 "
	"0F 84 99 00 00 00 8B 8E F8 14 00 00"};
inline constexpr Signature rendererFovResult{0x0128D915,
	"D9 45 EC F3 0F 5D 05 AC 27 4B 05 F3 0F 11 45 EC D8 4D EC E8 99 E1 DE FE 8B E5 5D C2 08 00"};
inline constexpr Signature worldCameraFovCall{0x003665B2,
	"8B 8D 74 FF FF FF 8B 01 8B 80 B8 02 00 00 FF D0 8B C8 E8 D3 89 D5 FF F3 0F 10 45 10 6A 01 51 8B C8 F3 0F 11 04 24 "
	"E8 CC DF CC FF D8 0D C8 13 39 05 D9 9D 64 FF FF FF"};
inline constexpr Signature handCameraFovCall{0x00A847E5,
	"8B 01 8B 80 B8 02 00 00 FF D0 8B C8 E8 A6 A7 63 FF F3 0F 10 46 08 6A 00 51 8B C8 F3 0F 11 04 24 E8 9F FD 5A FF "
	"F3 0F 10 85 5C FD FF FF 8D 8D D0 FC FF FF F3 0F 5E 85 58 FD FF FF D8 0D C8 13 39 05"};

// Client input updates the camera first, then syncs its heading to LocalPlayer.
inline constexpr Signature getClientCameraManager{0x004062D0,
	"8B 81 A8 00 00 00 C3 CC CC CC CC CC CC CC CC CC 8B 81 A8 00 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC "
	"83 EC 0C A1 24 1F 5C 06 33 C5 89 45 FC A1 70 93"};
inline constexpr Signature getActiveCamera{0x003651C0,
	"55 8B EC 51 56 8B F1 80 3E 00 74 2D 68 C0 EB BE 06 8D 45 FC C7 45 FC 00 00 00 00 50 8D 4E 0C E8 3C 85 CE FF "
	"8B 45 FC 3B 46 10 74 0D 8D 48 28 E8 9B 78 CB FF 5E 8B E5 5D C3 8D 86 18 02 00 00 5E 8B E5 5D C3"};
inline constexpr Signature inputCameraLookup{0x0045300E,
	"8B 07 8B CF 8B 40 6C FF D0 8B 17 8B CF 89 45 B8 8B 92 C4 02 00 00 FF D2 8B C8 89 45 BC E8 D6 9F C2 FF 8B D0 8B 45 B8 89 55 B4 85 C0"};
inline constexpr Signature inputCameraSync{0x0045306E,
	"E8 AE 71 CB FF 8B 45 B8 85 C0 74 0A FF 75 B4 8B C8 E8 31 FC BB FF 8B 07 8B CF 8B 80 64"};
inline constexpr Signature localPlayerCameraSync{0x00FA73C0,
	"55 8B EC 83 EC 14 A1 24 1F 5C 06 33 C5 89 45 FC 56 57 8B 7D 08 8B F1 8B CF E8 7B 84 14 FF 84 C0 0F 84 A2 00 00 00"};
inline constexpr Signature cameraSyncEnabled{0x0035F7B0,
	"8A 81 E9 00 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 83 EC 0C 56 8B 75 08 8D 45 F4 57 50 8B F9"};
inline constexpr Signature cameraHeadingDispatch{0x00FA742A,
	"8B CE E8 A6 07 13 FF 8B C8 E8 15 B0 12 FF 57 56 8B C8 E8 DA 80 0A FF 8D 45 EC 8B CF 50 E8 2D DA 16 FF"};
inline constexpr Signature cameraHeadingTail{0x00FA7441,
	"8D 45 EC 8B CF 50 E8 2D DA 16 FF 8D 4D F4 51 8B CE F3 0F 10 48 04 F3 0F 10 00 8B 06 F3 0F 11 45 F4 F3 0F 11 4D F8 FF 50 4C "
	"F3 0F 10 45 F8 8B 86 C8 06 00 00 51 8B CE 89 86 CC 06 00 00 F3 0F 11 04 24 E8 CC D8 14 FF"};
inline constexpr Signature cameraHeadingDone{0x00FA7488,
	"8B 4D FC 5F 33 CD 5E E8 32 46 0D FF 8B E5 5D C2 04 00 CC CC CC CC CC"};
inline constexpr Signature cameraActorAngles{0x0035F7C0,
	"55 8B EC 83 EC 0C 56 8B 75 08 8D 45 F4 57 50 8B F9 C7 06 00 00 00 00 C7 46 04 00 00 00 00 E8 12 67 D1 FF 80 BF E8 00 00 00 00"};
inline constexpr Signature cameraAngleBias{0x0035F7E3,
	"80 BF E8 00 00 00 00 F3 0F 10 45 F8 F3 0F 10 15 84 14 39 05 F3 0F 59 C2 F3 0F 58 87 F0 00 00 00 F3 0F 11 46 04 74 0A "
	"F3 0F 10 0D 6C 15 39 05 EB 08 F3 0F 10 0D 6C 0D 39 05 F3 0F 10 45 F4 8B C6 F3 0F 59 C2 F3 0F 58 87 EC 00 00 00 5F F3 0F 59 C1 "
	"F3 0F 11 06 5E 8B E5 5D C2 04 00"};
inline constexpr Signature cameraEuler{0x0035EF60,
	"55 8B EC 83 EC 18 56 8B F1 57 8B 7D 08 F3 0F 10 A6 8C 00 00 00 F3 0F 10 AE 80 00 00 00 0F 28 C4 F3 0F 10 9E 84 00 00 00 "
	"F3 0F 10 BE 88 00 00 00 0F 28 D3 F3 0F 59 C4"};
inline constexpr Signature cameraSetOrientation{0x003612C0,
	"55 8B EC 8B 45 08 0F 10 00 0F 11 81 80 00 00 00 5D C2 04 00 CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature findCameraController{0x00364D20,
	"55 8B EC 53 56 57 8B F9 8B 4D 0C E8 8B C9 CB FF 8B 57 18 8B 77 0C 23 D0 8D 1C D5 00 00 00 00 8B 34 33 8B 47 0C 8B 4F 04"};
inline constexpr Signature cameraControllerSelect{0x003664A2,
	"8D 4F 0C 89 85 74 FF FF FF 8D 87 D0 01 00 00 50 8D 85 68 FF FF FF C7 85 68 FF FF FF 00 00 00 00 50 E8 1D EE C9 FF "
	"F3 0F 10 45 10 83 EC 08 8B 85 68 FF FF FF F3 0F 11 44 24 04 F3 0F 10 45 0C F3 0F 11 04 24 FF B5 74 FF FF FF 3B 47 10 0F 84 8B 06 00 00 8D 70 28"};
inline constexpr Signature cameraFallbackController{0x00366B80,
	"8D 4F 50 E8 FC 32 DA FF 8D 4F 50 E8 4A 32 CB FF 8B F0 81 C7 18 02 00 00"};
inline constexpr Signature cameraBehaviorLayout{0x00362390,
	"55 8B EC 51 8B D1 33 C9 53 56 57 8B 82 14 01 00 00 33 FF 8B B2 10 01 00 00 8B D8 2B DE 89 55 FC 83 C3 03 C1 EB 02 "
	"3B F0 0F 47 D9 85 DB 74 18 90 8B 0E 52 8D 55 08 52 8B 01 FF 50 10"};
inline constexpr Signature firstPersonHeading{0x00357CB0,
	"55 8B EC F3 0F 10 05 80 14 39 05 56 8B 75 08 57 51 8B F9 F3 0F 10 4E 04 F3 0F 5C 0D 88 14 39 05 F3 0F 59 0D C8 13 39 05 F3 0F 5C C1"};
inline constexpr Signature orbitHeading{0x0035A6A0,
	"55 8B EC 56 8B 75 08 57 51 8B F9 F3 0F 10 46 04 F3 0F 59 05 C8 13 39 05 F3 0F 11 04 24 E8 EF F0 D2 FF F3 0F 10 47 30 83 C4 04 D9 5F 24 "
	"F3 0F 10 0E F3 0F 59 0D C8 13 39 05 0F 2F C8 77 09 F3 0F 10 47 2C F3 0F 5F C1 F3 0F 11 47 28 B0 01 5F 5E 5D C2 08 00"};

// The normal play-screen pick writes the same solid hit consumed by vanilla.
inline constexpr Signature getSolidHit{0x02D7E8F0,
	"8D 81 A0 0B 00 00 C3 CC CC CC CC CC CC CC CC CC 56 8B F1 83 BE 50 21 00"};
inline constexpr Signature solidHitStoreCall{0x00A82190,
	"E8 F5 C9 6A FF 8B C8 E8 79 4B 68 FF 6A 5C 8D 85 B0 FE FF"};
inline constexpr Signature clearSolidHit{0x00A83211,
	"8B 8D 74 FE FF FF E8 6E B9 6A FF C7 40 18 03 00 00 00 8B 4D FC 5F 33 CD 5E E8 97 88 5F FF 8B E5"};
inline constexpr Signature getActorRegion{0x02218D70,
	"56 8B F1 83 BE D8 02 00 00 00 75 43 6A 01 68 34 60 59 05 68 00 57 59 05 68 63 12 00 00 6A 00 6A 00"};
inline constexpr Signature regionDimensionLoad{0x02CBF969,
	"E8 29 9B 36 FD 84 C0 75 09 E8 04 AF 43 FD 84 C0 74 06 FF 15 44 B3 13 07 8B 46 18 5E C3"};
inline constexpr Signature getDimensionId{0x02D39180,
	"55 8B EC 8B 45 08 8B 89 8C 00 00 00 89 08 5D C2 04 00 CC CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature getRegionBlock{0x02CBF190,
	"55 8B EC 83 EC 08 56 8B 75 08 57 8B F9 8B 56 04 85 D2 78 3B 0F BF 47 1C 3B D0 7D 33 56 8D 4D F8 E8 4F 74"};
inline constexpr Signature useBlockLegacy{0x02AB8A70,
	"8B 41 08 8B 08 8B 01 FF A0 00 02 00 00 CC CC CC 55 8B EC 8B 41 08 6A 01"};
inline constexpr Signature localPlayerTick{0x00FA2910,
	"55 8B EC 6A FF 68 9A 2B BE 04 64 A1 00 00 00 00 50 81 EC 34 01 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9"};
inline constexpr Signature localPlayerClientStore{0x00F9995A,
	"89 87 D8 25 00 00 C7 87 DC 25 00 00 02 00 00 00 66 C7 87 E4 25 00 00 00 00 C6 87 E6 25 00 00 00"};
inline constexpr Signature hudModelConstructorCall{0x00757314,
	"8B 45 08 89 01 8B 45 0C 89 41 04 8B CE E8 BD C9 93 FF C7 86 10 06 00 00 10 61 3E 05 C7 06 24 61 3E 05"};
inline constexpr Signature hudModelStore{0x0067E8B0,
	"8B 45 08 89 86 00 06 00 00 89 8E 04 06 00 00 83 EC 08 C6 45 FC 02 8B CC C7 01 00 00 00 00 C7 41 04 00 00 00 00"};
inline constexpr Signature executeWorldCommand{0x00AC8BC0,
	"55 8B EC 6A FF 68 EA 0A B5 04 64 A1 00 00 00 00 50 83 EC 78 A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 8B 4E 10 32 DB"};
inline constexpr Signature playerSelectedItem{0x026DE9B0,
	"8B 89 80 10 00 00 E9 F7 5B 96 FD CC CC CC CC CC 55 8B EC 8B 89 80 10"};
inline constexpr Signature inventorySelectedItem{0x026EE020,
	"8B D1 80 BA A0 00 00 00 00 75 0F 8B 8A A4 00 00 00 FF 72 08 8B 01 FF 50 14 C3 B8 20 C0 C1 06 C3"};
inline constexpr Signature isItemStackEmpty{0x028C3430,
	"56 8B F1 80 7E 40 00 74 5B 8B 46 08 85 C0 74 04 8B 08 EB 02 33 C9 A1 F0 B8 C1 06 85 C0 74 04 8B 00 EB"};
inline constexpr Signature getItemId{0x02898770,
	"66 8B 41 5A C3 CC CC CC CC CC CC CC CC CC CC CC 55 8B EC FF 75 10 8B 4D 0C E8 07"};
inline constexpr Signature woodenAxeRegistration{0x02903175,
	"6A 0A 68 C4 52 63 05 8D 8D C8 ED FF FF C7 85 D8 ED FF FF 00 00 00 00 C7 85 DC ED FF FF 0F 00 00 00 C6 85 C8 ED FF FF 00 "
	"E8 19 EB 75 FD 68 34 C8 C1 06 8D 45 DC C7 45 FC 35 00 00 00 50 8D 85 C8 ED FF FF C7 45 DC 0F 01 00 00 50 8D 85 DC FE FF FF 50 E8 D2 AE 7E FD"};
inline constexpr Signature itemBlockHolderLoad{0x02829890,
	"55 8B EC 8B D1 8B 82 24 01 00 00 85 C0 74 0F 8B 08 85 C9 74 09 E8 45 76 80 FD 5D C2 04 00"};
inline constexpr Signature blockLegacyNameStore{0x02ABBEC7,
	"8D 7E 20 A0 C8 13 55 06 88 86 D8 00 00 00 8D 46 38 57 50 FF 75 E0 C6 86 CF 00 00 00 01 E8 E7 1C 00 00 83 C4 0C"};

// Sample the same actor bounds and relative-world camera as the desktop renderer.
inline constexpr Signature visualActorSpan{0x02CBD6C0,
	"55 8B EC 83 EC 08 A1 24 1F 5C 06 33 C5 89 45 FC 8B 45 0C 8B 55 10 56 8B 75 08 85 C0 74 0E 6A 00 89 45 F8 8D 45 F8 "
	"52 50 6A 01 EB 08 FF 75 14 52 6A 00 6A 00 56 E8 46 E7 40 FD 8B 4D FC 8B C6 33 CD 5E E8 BF E3 3B FD 8B E5 5D C2 10 00"};
inline constexpr Signature visualActorSpanCall{0x00A825D1,
	"E8 5F FC 5B FF 6A 01 8D 8D 94 FE FF FF 51 56 8D 4D A8 51 8B C8 E8 7D 6D 62 FF 8B 7D AC 0F 57 C9 8B 45 A8"};
inline constexpr Signature visualActorBounds{0x0220D840, "8B 11 8D 81 C8 03 00 00 50 FF 52 78 C3 CC CC CC 55 8B EC 81 EC 8C 00 00 00"};
inline constexpr Signature visualActorInvisible{0x0221E370,
	"8D 81 18 01 00 00 6A 05 50 E8 EE 7E E8 FD 83 C4 08 C3 CC CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature visualActorName{0x02218540,
	"6A 04 81 C1 18 01 00 00 E8 15 DB E5 FD C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC 8B 81 40 01"};
inline constexpr Signature visualItemName{0x02898B68,
	"8D 41 74 50 8D 4D D8 89 7D B8 E8 4B DB 7B FD 83 7D EC 10 8D 45 D8 8B 75 E8"};
inline constexpr Signature visualSetupCall{0x00A85805,
	"0F 11 04 24 8B C8 FF 77 10 E8 30 2E 67 FF 8B 06 8B CE FF 77 10 FF 90 B4 01 00 00 8D 4D E8 C7 45 FC FF FF FF FF"};
inline constexpr Signature visualPerspectiveCall{0x01296BA1,
	"8D 45 A8 50 E8 0A E4 E2 FE 8B 4D F4 0F 10 00 0F 11 01 0F 10 40 10 0F 11 41 10 0F 10 40 20 0F 11 41 20 0F 10 40"};
inline constexpr Signature visualCameraStore{0x01296E0A,
	"F3 0F 7E 83 D4 05 00 00 83 EC 0C 8B 83 DC 05 00 00 8B D4 8B CF 66 0F D6 02 89 42 08 E8 7E E7 DD FE "
	"0F 10 06 8B 45 F4 5F 0F 11 83 34 13 00 00 0F 10 46 10 0F 11 83 44 13 00 00 0F 10 46 20 0F 11 83 54 13 00 00 0F 10 46 30 "
	"5E 0F 11 83 64 13 00 00 0F 10 00 0F 11 83 74 13 00 00 0F 10 40 10 0F 11 83 84 13 00 00 0F 10 40 20 0F 11 83 94 13 00 00 "
	"0F 10 40 30 0F 11 83 A4 13 00 00 5B 8B E5 5D C2 08 00"};
inline constexpr Signature visualServerStorage{0x020E4D50,
	"56 8B F1 8B 8E CC 24 00 00 85 C9 74 05 E8 D7 FB F7 FD 8B 8E E8 21 00 00 85 C9 74 05 8B 01 FF 50 38 "
	"8B CE 5E E9 40 A6 04 FE CC CC"};
inline constexpr Signature visualDbSnapshot{0x02F9AD90,
	"55 8B EC 6A FF 68 95 72 F2 04 64 A1 00 00 00 00 50 B8 FC 11 00 00 E8 89 22 0D FD A1 24 1F 5C 06 33 C5 89 45 F0 56 57 "
	"50 8D 45 F4 64 A3 00 00 00 00 89"};
inline constexpr Signature visualDbPath{0x02F9B036,
	"83 C7 70 8B F0 89 BD 94 FB FF FF 8B CF 83 7F 14 10 72 02 8B 0F 85 C9 0F 84 AE 08 00 00 FF 77 10 C7 85 58 FB FF FF 00 00 00 00"};
inline constexpr Signature setLocalPlayerPosition{0x00FA6080,
	"55 8B EC 56 FF 75 08 8B F1 E8 2A 8B 08 FF 8B 06 8B CE FF 90 A8 05 00 00 5E 5D C2 04 00"};
inline constexpr Signature renderBlockSelection{0x01296450,
	"55 8B EC 83 EC 70 A1 24 1F 5C 06 33 C5 89 45 FC 8B 45 08 8B 55 10 53 57 8B F9 89 45 94 8B 4D 0C 52 89 4D 98 89 55 9C 8B 01 FF 50 08"};
inline constexpr Signature renderBlockSelectionCall{0x00A854E8,
	"8B CF 8B F0 E8 99 96 6A FF FF B5 94 FD FF FF 83 C0 20 8B CE 50 53 8D 85 9C FD FF FF 50 E8 5F 08 60 FF 8D 8D 9C FD FF FF C7 45 FC FF FF"};
inline constexpr Signature selectionScreenContext{0x010C7B70,
	"8B 41 1C C3 CC CC CC CC CC CC CC CC CC CC CC CC 8B 41 1C 8B 40 68 C3 CC CC CC CC CC CC CC CC CC 56"};
inline constexpr Signature selectionRenderState{0x01288BE5,
	"50 F3 0F 10 87 D4 05 00 00 0F 57 C1 8B 76 68 8B CE F3 0F 11 45 A0 F3 0F 10 87 D8 05 00 00 0F 57 C1 F3 0F 11 45 A4"};
inline constexpr Signature selectionDrawCalls{0x01288C1B,
	"E8 CD 1B DF FE 8D 45 E0 50 56 E8 4E 23 E3 FE 83 C4 08 8B CE 68 60 27 C4 06 E8 B4 1B DF FE 8B 45 B4 "
	"68 F8 DA 5B 06 8B 48 1C E8 89 9B DE FE 8D 87 B0 14 00 00 50 56 FF 75 B4 E8 74 D4 E1 FE 8B 4D FC 83 C4 0C"};
inline constexpr Signature tessellateSelectionBox{0x01298070,
	"55 8B EC 56 57 8B 7D 08 8B CF 6A 00 6A 00 6A 04 E8 D5 48 E6 FE 8B 75 0C 83 EC 0C 8B CF F3 0F 10 46 08 F3 0F 11 44 24 08"};
inline constexpr Signature flushSelectionBox{0x012B3160,
	"55 8B EC 6A FF 68 CB 22 C2 04 64 A1 00 00 00 00 50 81 EC 04 01 00 00 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B 75 0C 8B CE"};
inline constexpr Signature setTessellatorTranslation{0x01301150,
	"55 8B EC 8B 55 08 8B 02 89 81 BC 00 00 00 8B 42 04 89 81 C0 00 00 00 8B 42 08 89 81 C4 00 00 00 5D C2 04 00"};
inline constexpr Signature tessellatorBegin{0x012FFAA0,
	"55 8B EC 56 8B F1 80 BE 39 01 00 00 00 8A 86 6C 01 00 00 75 57 84 C0 75 58 57 E8 8B 91 D2 FE 8A 45 08"};
inline constexpr Signature setRenderColor{0x015D43D0,
	"55 8B EC 8B 45 08 0F 10 00 C6 41 10 01 0F 11 01 5D C2 04 00 CC CC CC CC CC CC CC CC CC CC CC CC 55 8B EC 51 C7 41 10 00 00 00 00"};

// The desktop pick finishes entity selection before checking the block cursor's range.
inline constexpr Signature playScreenPick{0x00A81DA0,
	"55 8B EC 81 EC 48 02 00 00 A1 24 1F 5C 06 33 C5 89 45 FC F3 0F 10 45 08 56 57 8B F9 F3 0F 11 85 80 FE FF FF "
	"89 BD 50 FE FF FF 8B 8F 28 01 00 00 8B 01 8B 80 8C 02 00 00 FF D0"};
inline constexpr Signature playScreenPickCall{0x00A85DC1,
	"0F 10 46 08 51 8B CF C6 45 FC 0A F3 0F 11 04 24 E8 3E A7 5D FF 8B 07 8B CF FF 90 E0 01 00"};
inline constexpr Signature playScreenRenderPrep{0x00A856C0,
	"55 8B EC 6A FF 68 92 AB B4 04 64 A1 00 00 00 00 50 81 EC 2C 04 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00"};
inline constexpr Signature playScreenPickActorStore{0x00A81EC2,
	"89 85 78 FE FF FF 8B 11 8B 52 6C FF D2 89 85 58 FE FF FF C7 45 F0 00 00 00 00 C7 45 F4"};
inline constexpr Signature regionClip{0x02CB9D40,
	"55 8B EC 81 EC 64 02 00 00 A1 24 1F 5C 06 33 C5 89 45 FC 80 7D 20 00 8B 45 08 53 56 8B 75 0C 8B D9 57 8B 7D 10 "
	"89 85 78 FE FF FF 89 B5 7C FE FF"};
inline constexpr Signature solidCursorRay{0x00A82165,
	"F3 0F 11 85 88 FE FF FF 50 F3 0F 11 8D 8C FE FF FF F3 0F 11 95 90 FE FF FF E8 21 DD 60 FF 8B 8D 74 FE FF FF 8D 85 34 FF"};
inline constexpr Signature liquidCursorRay{0x00A82243,
	"8D 45 F0 50 8D 85 B0 FE FF FF 50 F3 0F 11 85 90 FE FF FF E8 49 DC 60 FF 8B B5 74 FE FF FF 8D 85 B0 FE FF FF 50 8B CE "
	"E8 AB 14 58 FF 8B C8 E8 9F 4A 68 FF F3 0F"};
inline constexpr Signature getLiquidHit{0x02D7EB20,
	"8D 81 FC 0B 00 00 C3 CC CC CC CC CC CC CC CC CC 8D 81 7C 21 00 00 C3"};
inline constexpr Signature finalPickStage{0x00A8309D,
	"8B 8D 74 FE FF FF E8 E2 BA 6A FF 8B 40 18 83 F8 03 0F 84 6F 01 00 00 83 F8 02 0F 84 66 01 00 00 8B 8D 74 FE FF FF "
	"E8 C2 BA 6A FF 8B 8D 74 FE FF FF"};
inline constexpr Signature finalPickLimit{0x00A83153,
	"E8 B8 6D 59 FF F3 0F 10 8D 54 FE FF FF F3 0F 59 C9 D9 9D 4C FE FF FF F3 0F 10 85 4C FE FF FF 0F 2F C1 "
	"0F 87 96 00 00 00 8B 8F 28 01 00 00 8B"};

inline constexpr Signature blockUseValidation{0x0280A810,
	"55 8B EC 6A FF 68 A1 48 E6 04 64 A1 00 00 00 00 50 81 EC C8 00 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 BD 38 FF FF FF 8B 5D 08 8B CB"};
inline constexpr Signature blockUseStockRange{0x027C6F60,
	"55 8B EC 51 8B 49 08 8B 01 8B 80 54 03 00 00 FF D0 C7 45 FC 00 00 40 41 84 C0 75 07 C7 45 FC 00 00 E0 40 D9 45 FC 8B E5 5D C3"};
inline constexpr Signature blockUseRangeInput{0x0280A8FC,
	"8B 8B 70 17 00 00 E8 08 DA 7F FD 83 7F 34 01 D8 05 68 15 39 05 D9 9D 48 FF FF FF 74 44 8D 47 38 50 "
	"8D 8D 2C FF FF FF E8 89 CF 88 FD 8D 85 2C FF FF FF 8B CB 50 E8 DB 8F 90 FD"};
inline constexpr Signature blockUseCompare{0x0280A944,
	"0F 2F 85 48 FF FF FF 76 10 80 7D 0C 00 75 0A BE 07 00 00 00 E9 51 01 00 00 0F 57 C0 C7 45 EC 00 00 00 00 66"};
inline constexpr Signature serverLevelOwner{0x020DB580,
	"8B 4E 54 E8 16 A4 00 FE 8B C8 E8 A7 44 F5 FD 8B C8 5E 8B 10 FF 62 70 CC CC"};
inline constexpr Signature actorUniqueIdAccess{0x02219D90,
	"55 8B EC 8B 81 C8 00 00 00 83 EC 08 23 81 CC 00 00 00 56 8D B1 C8 00 00 00 83 F8 FF 75 19 8B 89 E0 02 00"};

// Item SNBT and equipment changes use the integrated ServerPlayer tick.
inline constexpr Signature serverInventoryTickEntry{0x020EF9A0,
	"55 8B EC 6A FF 68 48 53 DB 04 64 A1 00 00 00 00 50 83 EC 1C A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 83 BF 4C 09 00 00 00 0F 85"};
inline constexpr Signature tagFactory{0x01D32870,
	"55 8B EC 6A FF 68 65 44 D4 04 64 A1 00 00 00 00 50 51 56 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 0F B6 45 0C 8B 75 08 89 75 F0 83 F8 0B 0F 87 C2 02 00 00 FF 24 85"};
inline constexpr Signature compoundDestroy{0x01D29780,
	"55 8B EC 6A FF 68 D0 2D D4 04 64 A1 00 00 00 00 50 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B D9 C7 03 F8 D1 52 05"};
inline constexpr Signature loadCompoundTag{0x01D2CA30,
	"55 8B EC 6A FF 68 21 36 D4 04 64 A1 00 00 00 00 50 83 EC 44 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 89 4D B4 8B 45 08 8D 79 04"};
inline constexpr Signature writeCompoundTag{0x01D2E870,
	"55 8B EC 83 EC 10 56 57 8B 79 04 8B 37 3B F7 74 70 53 8D 5E 10 C6 45 FF 00 0F BE 43 38 8D 4B 18 83 F8 0C 73 6E 8B 04 85 A0 D6 52 05 51 8D"};
inline constexpr Signature stringByteRead{0x01D3EEE0,
	"55 8B EC 53 8B 5D 08 57 8B F9 8B 47 04 3B 47 08 75 08 5F 32 C0 5B 5D C2 08 00 8B 07 56 FF 50 28 8B 4F 0C 8B F0 39 75 0C 0F 42 75 0C 03 4F 04 56 51 53 E8 5B"};
inline constexpr Signature stringByteWrite{0x01D3F9D0,
	"55 8B EC 8B 49 04 5D E9 9C B4 38 FE CC CC CC CC 55 8B EC 6A FF 68 00 64 D4 04"};
inline constexpr Signature stackSave{0x028C4150,
	"55 8B EC 6A FF 68 3A D8 E7 04 64 A1 00 00 00 00 50 83 EC 48 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 75 EC 8B 7D 08 89 7D C4 C7 45 F0 00 00 00"};
inline constexpr Signature stackLoad{0x028C3A60,
	"55 8B EC 56 FF 75 08 8B F1 E8 1E C3 81 FD 8B 4E 08 85 C9 74 0F 8B 09 85 C9 74 09 8B 01 56 FF 90 34 01 00 00 5E 5D C2 04 00"};
inline constexpr Signature stackDestroy{0x028B80D0,
	"55 8B EC 6A FF 68 00 C0 E7 04 64 A1 00 00 00 00 50 51 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8D BE 88 00 00"};
inline constexpr Signature stackCopy{0x028B2F10,
	"55 8B EC 6A FF 68 36 B5 E7 04 64 A1 00 00 00 00 50 51 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B D9 89 5D F0 8B 7D 08"};
inline constexpr Signature stackCountDecode{0x000F60D7, "E9 04 27 29 03 E9 6F 5F EA 03 E9 CA C1 91 02"};
inline constexpr Signature stackCountSaveCall{0x028C432A, "83 C1 18 E8 A5 1D 83 FD 50 83 EC 18 8B"};
inline constexpr Signature stackCountStore{0x03388520,
	"55 8B EC 66 A1 70 50 C4 06 56 8B F1 0F BF D0 F3 0F 10 0C 95 4C BB 55 06 8B 4E 18 66 89 46 14 8B 45 08 0F B6 00 66 0F 6E C0 0F 5B C0"};
inline constexpr Signature stackCountStoreCall{0x028BD71A,
	"51 8D 4F 18 E8 A4 65 7B FD 8B 4F 08 85 C9 74 3D 8B 09 85 C9 74 37 A1 E8 C6 C1 06 85 C0 74"};
inline constexpr Signature stackMaxCount{0x028C1100,
	"55 8B EC 6A FF 68 29 D5 E7 04 64 A1 00 00 00 00 50 83 EC 1C 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F9 33 DB 89 5D EC 8B 77 0C 85 F6 74 45 83 EC 08 8B CC 68"};
inline constexpr Signature stackCanMerge{0x028C35E0,
	"55 8B EC 56 57 8B F9 8B 47 08 85 C0 74 04 8B 00 EB 02 33 C0 8B 75 08 8B 4E 08 85 C9 74 04 8B 09 EB 02 33 C9 3B C1 0F 85 ED 00 00 00 8B CE E8 DF 9C 78 FD 3C 01 0F 86 DE 00 00 00"};
inline constexpr Signature inventorySet{0x026B9300,
	"55 8B EC 6A FF 68 39 09 E4 04 64 A1 00 00 00 00 50 83 EC 40 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8B 7D 08 33 DB 8B 45 0C 89 45"};
inline constexpr Signature inventorySize{0x027CC380,
	"8B 91 80 00 00 00 B8 39 8E E3 38 2B 51 7C F7 EA C1 FA 05 8B C2 C1 E8 1F 03 C2 C3 "
	"CC CC CC CC CC CC CC CC CC CC CC CC CC CC "
	"CC CC CC CC CC CC CC 55 8B EC 83"};
inline constexpr Signature inventorySync{0x020F2850,
	"55 8B EC 6A FF 68 7C 58 DB 04 64 A1 00 00 00 00 50 81 EC 0C 01 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8A 45 08 8B 0D"};
inline constexpr Signature getCommandPermission{0x026DD1B0,
	"81 C1 80 09 00 00 E9 C4 5D 9E FD CC CC CC CC CC 55 8B EC 8B 45 08 8B"};
inline constexpr Signature permissionPointer{0x026B6A00, "8B 09 E9 FF 1E 9D FD CC CC CC CC CC CC CC CC CC 55 8B EC"};
inline constexpr Signature permissionByte{0x026BB3F0, "8A 01 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC 83 C1"};
inline constexpr Signature getArmor{0x02214BD0, "55 8B EC 8B 89 E8 04 00 00 8B 01 5D FF 60 14 CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature setArmor{0x020F2E20,
	"55 8B EC 6A FF 68 D8 58 DB 04 64 A1 00 00 00 00 50 83 EC 34 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 7D CC 8B 45 0C 8B"};
inline constexpr Signature getOffhand{0x02218650,
	"8B 89 EC 04 00 00 6A 01 8B 01 FF 50 14 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC 55 8B EC 51 53 56"};
inline constexpr Signature setOffhand{0x020F38B0,
	"55 8B EC 6A FF 68 28 5A DB 04 64 A1 00 00 00 00 50 83 EC 4C A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B C1 89 45 C4 8B 7D 08 89 7D C0 E8 03 FA F9 FD"};
inline constexpr Signature armorFields{0x02819785,
	"8B 45 18 8D BE B8 01 00 00 89 86 A8 01 00 00 8D 4F 04 C7 06 A4 DE 61 05 6A 00 8B 44 83 04 89 86 AC 01 00 00 8B 45 14 89 86 B0 01 00 00 89 9E B4 01"};
inline constexpr Signature totemRegistryUse{0x026DD73A,
	"A1 84 C6 C1 06 85 C0 74 04 8B 00 EB 02 33 C0 3B C8 75 06 8B C7 5F 5E 5B C3 8B 8B 80 10 00 00 E8 54 6E 96 FD 8B F0 80 7E 40 00"};
inline constexpr Signature chestBlockStore{0x02B2821E,
	"C7 06 04 B7 65 05 C7 45 E4 9A 99 79 3F C7 45 E8 33 33 73 3F C7 45 EC 9A 99 79 3F C7 45 D8 CD CC CC 3C"};
inline constexpr Signature mobAttackAnimation{0x02688A00,
	"55 8B EC 83 EC 08 F3 0F 10 81 7C 08 00 00 F3 0F 10 89 74 07 00 00 F3 0F 5C C8 F3 0F 11 45 F8 0F 57 C0 "
	"0F 2F C1 F3 0F 11 4D FC 76 0D F3 0F 58 0D 6C 0D 39 05 F3 0F 11 4D FC D9 45 FC D8 4D 08 D8 45 F8 8B E5 5D C2 04 00"};

// Misc helpers use the ordinary HUD chat, local movement and renderer paths.
inline constexpr Signature worldChat{0x00ACC410,
	"55 8B EC 6A FF 68 A6 11 B5 04 64 A1 00 00 00 00 50 81 EC 08 01 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 8B 4E 10 8B 45 08"};
inline constexpr Signature worldChatSubmit{0x006729B2,
	"8D 45 A0 50 E8 E7 87 9B FF 3C 01 75 2E 8B 8E 08 06 00 00 8B 01 C7 45 94 00 00 00 00"};
inline constexpr Signature playerImmobile{0x026E0830,
	"56 8B F1 E8 75 E0 A2 FD 84 C0 75 12 8B 06 8B CE 8B 80 68 01 00 00 FF D0 84 C0 75 02 5E C3 B0 01 5E C3 CC CC CC CC CC CC"};
inline constexpr Signature paintingRender{0x010BF640,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 6A FF 68 EB F3 BF 04 64 A1 00 00 00 00 50 53 81 EC A0 00 00 00 "
	"A1 24 1F 5C 06 33 C5 89 45 EC 56 57 50"};
inline constexpr Signature paintingActorLoad{0x010BF6D2,
	"6A 00 68 F8 A0 BF 06 8D 4D DC E8 8A 8C 01 FF 8B 75 D4 8B CE C7 45 FC 03 00 00 00 E8 7F 49 02 FF 8B 4D BC 89 45 B8 E8 1D 51 F7 FE"};
inline constexpr Signature renderDataActor{0x01021D00,
	"8B 01 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC 8B 41 30 C3 CC CC CC CC CC CC CC CC CC CC CC CC 55 8B EC 8D"};
inline constexpr Signature flyingItemRender{0x00503480,
	"55 8B EC 6A FF 68 23 03 AC 04 64 A1 00 00 00 00 50 81 EC B8 02 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B D9 89 9D 50 FD FF FF"};
inline constexpr Signature flyingItemAge{0x005034F3,
	"F2 0F 10 85 3C FD FF FF F2 0F 5C 43 D8 66 0F 5A C0 0F 2F 05 D0 F8 3A 05 F3 0F 11 85 54 FD FF FF"};
inline constexpr Signature flyingItemElapsed{0x00503504,
	"0F 2F 05 D0 F8 3A 05 F3 0F 11 85 54 FD FF FF 0F 86 21 01 00 00 3B DE 0F 84 BC 00"};
inline constexpr Signature flyingItemInterp{0x0050363A,
	"8D 45 B0 6A 07 50 E8 F8 7A BD FF 83 C4 08 F3 0F 10 8D 54 FD FF FF F3 0F 59 0D A4 02 3B 05 8B 4D D4 F3 0F 10 43 E0"};

inline constexpr Signature playerDropStack{0x026DB680,
	"55 8B EC 6A FF 68 36 38 E4 04 64 A1 00 00 00 00 50 81 EC C4 01 00 00 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F9 E8 BA 52 96 FD 84 C0 0F 84 89 01 00 00 8D 8F B8 14 00 00"};
inline constexpr Signature playerStartItemUse{0x026E98E0,
	"55 8B EC 83 EC 14 A1 24 1F 5C 06 33 C5 89 45 FC 8B 45 08 53 56 8B F1 89 45 F0 57 8D 8E B8 14 00 00 51 8B C8 "
	"E8 37 15 9A FD 84 C0 74 39 8B 8E 80 10 00 00"};
inline constexpr Signature playerItemUseStore{0x026E9A02,
	"8B 45 0C 89 86 50 15 00 00 E8 C7 E1 9E FD 8B C8 E8 4D F5 9E FD 84 C0 75 0B 6A 01 6A 04 8B CE"};
inline constexpr Signature playerStartFoodCall{0x0288EC83,
	"74 13 8B 75 08 8B CE E8 42 36 89 FD 50 56 8B CF E8 D8 AF 84 FD 5F 5E 5D C2 08 00"};

// The mob reader uses the hit just written by the native player pick.
inline constexpr Signature makeEntityHit{0x0300FD00,
	"55 8B EC 8B 45 08 F3 0F 7E 00 66 0F D6 01 8B 40 08 89 41 08 8B 45 0C F3 0F 7E 00 66 0F D6 41 0C 8B 40 08 89 41 14 "
	"8B 45 14 C7 41 18 01 00 00 00 C6 41 1C 00 C7 41 20 00 00 00 00 C7 41 24 00 00 00 00 C7 41 28 00 00 00 00 F3 0F 7E 00 66 0F D6 41 2C 8B 40 08 89 41 34 8B 45 10 89 41 38 8B C1"};
inline constexpr Signature actorSave{0x0222AD10,
	"55 8B EC 6A FF 68 07 32 DD 04 64 A1 00 00 00 00 50 83 EC 54 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 8B 06 8B 7D 08 89 7D B8 8B 80 7C 02 00 00 FF D0"};
inline constexpr Signature actorType{0x022170B0, "8B 81 2C 03 00 00 C3 CC CC CC CC CC CC CC CC CC E8 F8 29 E7 FD 85 C0 74"};

// The world's helpers use the local player's native GameMode and terrain.
inline constexpr Signature gameModeOwner{0x027BFD00,
	"55 8B EC 8B 45 08 0F 57 C0 89 41 08 C7 01 54 18 61 05 C7 41 0C FF FF FF FF C7 41 10 FF FF FF FF"};
inline constexpr Signature gameModeAttack{0x027C5980,
	"55 8B EC 6A FF 68 D0 D3 E5 04 64 A1 00 00 00 00 50 83 EC 54 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9"};
inline constexpr Signature survivalAttack{0x027C8BE0,
	"55 8B EC 80 B9 A0 00 00 00 00 74 0F 80 3D CD AF C1 06 00 74 06 32 C0 5D C2 04 00 5D E9 7F 95 88 FD CC CC CC CC CC CC CC"};
inline constexpr Signature localPlayerSwing{0x00FA6D20,
	"55 8B EC 6A FF 68 88 32 BE 04 64 A1 00 00 00 00 50 83 EC 34 A1 24 1F 5C 06 33 C5 89 45 F0 56 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 E8 A5 17 14 FF"};
inline constexpr Signature combatEntityPick{0x00A82DC1,
	"8D 45 CC 50 56 8D 85 40 FF FF FF 50 8D 85 34 FF FF FF 50 8D 8D B8 FD FF FF E8 A3 E7 57 FF 8B 8D 74 FE FF FF "
	"50 E8 9F BD 6A FF 8B C8 E8 52 9F 5B FF 8B BD 50 FE FF FF"};
inline constexpr Signature crystalActorConstructor{0x0391F0A5,
	"C7 06 3C 98 74 05 C7 86 C0 06 00 00 00 00 00 00 C7 86 C4 06 00 00 00 00 00 00 C7 86 C8 06 00 00 00 00 00 00"};
inline constexpr Signature bowItemConstructor{0x0282BEA0,
	"C7 06 14 07 62 05 E8 1F 90 83 FD 6A 04 8B CE C6 45 FC 01 C6 46 24 01 E8 68 C8 7D FD 8B C6"};
inline constexpr Signature bowUseDurationStore{0x028D2C51,
	"68 40 19 01 00 8B CE C7 46 20 00 00 00 00 C6 46 24 00 E8 35 4C 81 FD 8B C6 8B 4D F4"};
inline constexpr Signature crystalItemConstructor{0x0395CF5B,
	"80 8E CB 00 00 00 01 8B C6 C7 06 2C F1 74 05 5E 8B E5 5D C2 08 00"};
inline constexpr Signature playerGameModeStore{0x026E79BC,
	"89 97 70 17 00 00 8B 97 74 17 00 00 89 87 74 17 00 00 8B C1 89 95 8C FA FF FF 85 D2 0F 84 3F"};
inline constexpr Signature gameModeBuild{0x027C5CC0,
	"55 8B EC 6A FF 68 70 D4 E5 04 64 A1 00 00 00 00 50 83 EC 58 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F9 8B 4F 08 8B 01 8B 40 38 FF D0 8B 08 89 4F 2C"};
inline constexpr Signature survivalBuild{0x027C8C10,
	"55 8B EC 80 B9 A0 00 00 00 00 74 0F 80 3D CD AF C1 06 00 74 06 32 C0 5D C2 08 00 5D E9 B4 EE 8D FD"};
inline constexpr Signature gameModeStartMining{0x027C7960,
	"55 8B EC 6A FF 68 CC D6 E5 04 64 A1 00 00 00 00 50 81 EC 80 00 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 8B 45 08 89 45 A0 8B 45 10"};
inline constexpr Signature survivalStartMining{0x027C8D80,
	"55 8B EC 80 B9 A0 00 00 00 00 74 16 80 3D CD AF C1 06 00 74 0D 6A 00 E8 17 40 95 FD 32 C0 5D C2 0C 00 5D E9 EA 26 89 FD"};
inline constexpr Signature gameModeContinueMining{0x027C6200,
	"55 8B EC 6A FF 68 E7 D4 E5 04 64 A1 00 00 00 00 50 81 EC 04 01 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"53 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 7D 9C 8B 45 08 8B 5D 10 89 45 A4"};
inline constexpr Signature miningProgressInput{0x027C6587,
	"8D 45 8C 50 8D 77 60 56 F3 0F 59 05 AC F2 39 05 F3 0F 58 47 1C F3 0F 11 47 1C E8 34 5B 8A FD 83 C4 08 84 C0 0F 84 AB 00 00 00"};
inline constexpr Signature miningProgressAdd{0x027C6597,
	"F3 0F 58 47 1C F3 0F 11 47 1C E8 34 5B 8A FD 83 C4 08 84 C0 0F 84 AB 00 00 00 6A 00 68 40"};
inline constexpr Signature regionChunkCall{0x02CBF1AC,
	"56 8D 4D F8 E8 4F 74 3E FD 8D 45 F8 8B CF 50 E8 85 B5 3E FD 8B F8 85 FF 74 19 56 8D 4D 08"};
inline constexpr Signature regionLoadedChunk{0x02CBF410,
	"55 8B EC 6A FF 68 F1 64 EE 04 64 A1 00 00 00 00 50 83 EC 20 53 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F1 C7 45 EC 00 00 00 00"};
inline constexpr Signature constructionChunkStateCheck{0x02CD347E,
	"E8 ED 74 33 FD 8A 00 3C 09 72 21 8B 75 EC 85 F6 74 04 F0 FF 46 04 8B 55 E8"};
inline constexpr Signature constructionChunkStateAddress{0x02CE56B0,
	"8D 41 4C C3 CC CC CC CC CC CC CC CC CC CC CC CC 8B 41 68 C3"};
inline constexpr Signature constructionDimensionSourceCall{0x01F314ED,
	"8B 4D C0 8B 09 E8 CA E8 0D FE 68 F0 00 00 00 89 45 CC E8 80 67 12 FE 8B F0 83 C4 04 89 75 D0"};
inline constexpr Signature constructionDimensionSource{0x02D38E50,
	"8B 81 A4 00 00 00 C3 CC CC CC CC CC CC CC CC CC 8B 81 B4 00 00 00 C3"};
inline constexpr Signature constructionAvailableChunk{0x02CD3420,
	"55 8B EC 6A FF 68 F8 76 EE 04 64 A1 00 00 00 00 50 83 EC 24 A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 "
	"8D 45 F4 64 A3 00 00 00 00 8B 7D 08 0F 57 C0 8B 55 0C 89 7D EC 8B 01 52 8D 55 E8 89 7D E4 52 C7 45 D0 00 00 00 00 66 0F 13 45 E8 FF 50 0C"};
inline constexpr Signature constructionChunkReferenceReturn{0x02CD3547,
	"4F 75 07 8B 16 8B CE FF 52 04 8B 45 E4 8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 5B 8B 4D F0 33 CD E8 5A 85 3A FD 8B E5 5D C2 08 00"};
inline constexpr std::uint32_t constructionDimensionSourceOffset = 0xA4;
inline constexpr std::uint32_t constructionChunkStateOffset = 0x4C;
inline constexpr std::uint32_t constructionReadyChunkState = 0x09;
inline constexpr Signature baseBlockMayReplace{0x02ABE4C0,
	"8B 89 84 00 00 00 33 C0 83 E1 02 0B C1 74 05 B0 01 C2 08 00 32 C0 C2 08 00 CC CC CC CC CC CC CC"};
inline constexpr Signature blockMaterialLoad{0x02ABE844,
	"8B 88 A0 00 00 00 E8 A4 60 5F FD 84 C0 0F 94 C0 C2 0C 00 CC CC CC CC CC CC CC"};
inline constexpr Signature materialBlocksMotion{0x02F4D650,
	"8A 41 10 C3 CC CC CC CC CC CC CC CC CC CC CC CC 8A 41 11 C3 CC CC CC CC CC CC CC CC CC CC CC CC "
	"55 8B EC 8B 45 08 0F 10 41 14 0F 11 00 5D C2 04 00 CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC 55"};
inline constexpr Signature materialIsLiquid{0x02F4D7C0,
	"8A 41 08 C3 CC CC CC CC CC CC CC CC CC CC CC CC 8A 41 05 C3 CC CC CC CC CC CC CC CC CC CC CC CC "
	"8A 41 07 C3 CC CC CC CC CC CC CC CC CC CC CC CC 8A 41 12 C3 CC CC CC CC CC CC CC CC CC CC CC CC 80 79 05 00"};
inline constexpr Signature blockHardnessRead{0x02AC0510,
	"D9 81 C0 00 00 00 C3 CC CC CC CC CC CC CC CC CC 33 C0 C2 0C 00 CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature actorFeetStore{0x022076F1,
	"8B 4A 04 89 8E CC 03 00 00 8B 4A 08 89 8E D0 03 00 00 8B CE 8B 42 0C 89 86 D4 03 00 00 8B 42 10 89 86 D8 03"};
inline constexpr Signature actorMotionStore{0x02203543,
	"F3 0F 11 97 04 04 00 00 F3 0F 11 8F 08 04 00 00 F3 0F 11 87 0C 04 00 00 8B 07 C7 87 58 01 00 00 00 00 00"};
inline constexpr Signature actorSetMotion{0x0221F9A0,
	"55 8B EC 8B 55 08 8B 02 89 81 04 04 00 00 8B 42 04 89 81 08 04 00 00 8B 42 08 89 81 0C 04 00 00 5D C2 04 00"};

// Local movement uses the desktop actor state and the native jump dispatch.
inline constexpr Signature actorOnGround{0x02230840,
	"8A 81 5C 01 00 00 C3 CC CC CC CC CC CC CC CC CC 80 B9 DA 04 00 00 00"};
inline constexpr Signature actorInWater{0x0221DEF0,
	"8A 81 CD 01 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 83 EC 1C A1 24 1F 5C 06 33"};
inline constexpr Signature actorInLava{0x0221DB90,
	"55 8B EC 83 EC 2C A1 24 1F 5C 06 33 C5 89 45 FC 53 56 57 8B F9 C7 45 D4 CD CC CC 3D 8D 45 D4 C7 45 D8 CD CC CC 3E 50 8D 45 E0 C7 45 DC CD CC CC 3D 50 8D 8F C8 03"};
inline constexpr Signature mobAlive{0x0268DD30,
	"56 8B F1 E8 DB E7 A1 FD 84 C0 75 0F 8B CE E8 40 9A A2 FD 85 C0 7E 04 B0 01 5E C3 32 C0 5E C3"};
inline constexpr Signature playerSleeping{0x026E0CE0,
	"8A 81 28 22 00 00 C3 CC CC CC CC CC CC CC CC CC 56 8B F1 8B 06 8B 80 68 01 00 00 FF D0 84"};
inline constexpr Signature actorSneaking{0x0221EF30, "8D 81 18 01 00 00 6A 01 50 E8 2E 73 E8 FD 83 C4 08 C3 CC CC"};
inline constexpr Signature localSetSneaking{0x00FA60B0,
	"55 8B EC 53 56 8B F1 E8 0D 92 0E FF 8B 5D 08 3A D8 74 38 53 8B CE E8 6E 38 0C FF 8B CE E8 86 71 09 FF 8B C8 E8 30 D2 06"};
inline constexpr Signature mobSprinting{0x0268E1E0, "6A 03 E8 C0 69 A5 FD C3 CC CC CC CC CC CC CC CC 8B 49 08 E9 2A 0B 98 FD"};
inline constexpr Signature localSetSprinting{0x00FA6140,
	"55 8B EC 53 56 8B F1 E8 10 96 0D FF 8B 5D 08 3A D8 74 38 53 8B CE E8 A0 38 0D FF 8B CE E8 F6 70 09 FF 8B C8 E8 A0 D1 06"};
inline constexpr Signature actorStateVector{0x02219800,
	"8D 81 EC 03 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 8B 41 08 FF 75 08 05 18 01"};
inline constexpr Signature mobAscendLadder{0x026834B0,
	"E8 33 5D A1 FD C7 40 1C CD CC 4C 3E C3 CC CC CC 8B 49 08 8B 01 FF A0 48 05 00 00 CC CC"};
inline constexpr Signature playerItemUseTime{0x026DDE20,
	"8B 81 50 15 00 00 C3 CC CC CC CC CC CC CC CC CC 55 8B EC 51 56 8B F1 8D 8E B8 14 00 00 E8 5D 39 9B FD 84 C0 75 45"};
inline constexpr Signature localJumpFromGround{0x00FA1960,
	"55 8B EC 6A FF 68 98 2A BE 04 64 A1 00 00 00 00 50 83 EC 10 A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 00 00 00 00 8B 01 8D 55 E8 0F 57 C0 52 66 0F 13 45 E8"};
inline constexpr Signature localJumpCall{0x00FA19E4, "E8 49 4B 15 FF 83 C4 04 8B 75 EC 85 F6 74 21 83 CF FF 8B C7 F0 0F C1 46 04"};
inline constexpr Signature playerJumpDispatch{0x026D53BD,
	"E8 DA C1 A0 FD 8B 06 83 C4 04 8B CE 8B 40 10 FF D0 8B 16 8B CE 84 C0 74 15 8B 82 54 03 00 00 FF D0 8B 08"};
inline constexpr Signature mobJumpMotion{0x0267F3C2,
	"8B 17 8B CF 8B F0 8B 92 08 02 00 00 FF D2 D8 4D E8 8B CF 8B 07 8B 80 EC 00 00 00 D9 5E 1C FF 35 B0 A2 C1 06"};
inline constexpr Signature jumpPowerForward{0x026899E0, "8B 49 08 8B 01 8B 80 44 04 00 00 FF E0 CC CC CC 55 8B EC 51 53 56 57 8B"};
inline constexpr Signature mobJumpPower{0x026899F0,
	"55 8B EC 51 53 56 57 8B F9 8D 4F 08 E8 1A F0 9D FD 84 C0 0F 84 95 00 00 00 8B CF E8 CF D1 98 FD 8B F0 8B CE 89 75 FC E8 1F 59 9C FD 8B 76 04"};
inline constexpr Signature craftingControllerStore{0x006B5B8C,
	"C7 06 BC 2D 3D 05 C7 86 98 08 00 00 00 00 00 00 C7 86 9C 08 00 00 00 00 00 00 0F"};
inline constexpr Signature chestControllerStore{0x0350E017,
	"C7 07 28 7E 71 05 83 F8 FF 0F 84 50 01 00 00 83 7D 20 02 74 40 6A 01 68 50 7F 71 05 68 88"};

// ChestStealer uses the active ChestScreenController's native auto-place action.
inline constexpr Signature chestOwnerRead{0x0350E06C,
	"8B 8F 00 06 00 00 0F 57 C0 C6 45 FC 02 66 0F 13 45 E8 E8 14 3A B8 FC 8D 4D 18 51 50"};
inline constexpr Signature screenModelPlayer{0x00B34A40,
	"8B 49 10 8B 01 FF 60 6C CC CC CC CC CC CC CC CC 56 8B F1 8B 4E 10 8B 01 FF 50 6C 85 C0 75 41"};
inline constexpr Signature chestManagerStore{0x0350E0C9,
	"8B 55 E0 8B 45 DC 83 CE FF 89 87 8C 08 00 00 8B 8F 90 08 00 00 89 4D D4 89 97 90 08 00 00 85 C9 74 1E 8B C6 F0 0F C1"};
inline constexpr Signature chestManagerVtableStore{0x039358CF,
	"C7 07 3C B6 74 05 C7 47 48 00 00 00 00 C7 47 4C 00 00 00 00 85 C9 74 07 F0 FF 41 08 8B 4D 0C 8B 45 08 89 47 48 89 4F 4C"};
inline constexpr Signature chestCanInteract{0x03506420,
	"55 8B EC 51 57 8B F9 8B 8F 00 06 00 00 E8 94 8B B9 FC 84 C0 74 38 8B 8F 00 06 00 00 56 8B B7 98 08 00 00 "
	"E8 D2 73 B9 FC D9 5D FC F3 0F 10 45 FC 51 8B CE F3 0F 11 04 24"};
inline constexpr Signature chestLeave{0x007DF560, "C6 81 B8 05 00 00 01 C3 CC CC CC CC CC CC CC CC 55 8B EC 83 EC 14 A1 24 1F 5C"};
inline constexpr Signature chestStackRead{0x00696920,
	"55 8B EC 6A FF 68 58 43 AE 04 64 A1 00 00 00 00 50 83 EC 1C 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 "
	"8B F9 8B 4D 08 83 79 10 00 74 48 8B 55 0C 83 FA FF"};
inline constexpr Signature chestStackDispatch{0x0069695A,
	"8B BF 8C 08 00 00 52 51 8D 4D D8 8B 07 8B 70 08 E8 98 D8 A3 FF 50 8B CF C7 45 FC 00 00 00 00 FF D6 8D 4D D8 8B F0"};
inline constexpr Signature chestManagerStack{0x0273F3C0,
	"55 8B EC 8B 45 08 FF 70 18 50 E8 51 8B 93 FD 5D C2 04 00 CC CC CC CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature chestSlotControllerDispatch{0x0273F1DE,
	"8B 48 20 85 C9 75 29 6A 01 68 9C 2E 60 05 68 18 26 60 05 68 1B 01 00 00 51 51 68 D8 FE 38 05 68 3C 2E 60 05 "
	"E8 7C 4C 94 FD 83 C4 20 84 C0 EB 9D 53 E8 0C E3 92 FD"};
inline constexpr Signature chestSlotModelDispatch{0x0272D7C2,
	"8B 4D E8 C7 45 FC 00 00 00 00 85 C9 74 0A 8B 01 56 FF 50 28 8B F8 EB 45 6A 01 68 00 19 60 05 68 28 19 60 05 6A 46"};
inline constexpr Signature levelContainerStack{0x02777380,
	"55 8B EC 56 8B 75 08 57 8B F9 85 F6 78 30 8B 57 70 B8 39 8E E3 38 2B 57 6C F7 EA C1 FA 05 8B C2 C1 E8 1F 03 C2 3B F0 7D 15 "
	"56 E8 09 6F 8F FD 8D 04 F6 C1 E0 04 03 47 6C"};
inline constexpr Signature chestCollectionName{0x02722CAC,
	"6A 0F 68 D4 06 60 05 8B C8 E8 01 F0 93 FD 8D 45 F3 C6 45 F3 09 50 8B CF E8 9F 49 97 FD"};
inline constexpr Signature chestAutoPlace{0x00696DB0,
	"55 8B EC 6A FF 68 2E 44 AE 04 64 A1 00 00 00 00 50 81 EC F8 00 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B D9 89 9D 2C FF FF FF"};
inline constexpr Signature chestAutoPlaceCallback{0x0068FBC0,
	"55 8B EC 8B 45 10 8B 49 04 FF 30 FF 75 0C 68 FF FF FF 7F E8 8C D4 A4 FF 33 C0 5D C2 0C 00 CC CC"};

// Local and authoritative movement both reach Actor::_move through a Player proxy.
inline constexpr Signature localCauseFallDamage{0x00F9F4F0,
	"55 8B EC 6A FF 68 30 28 BE 04 64 A1 00 00 00 00 50 83 EC 6C A1 24 1F 5C 06 33 C5 89 45 F0 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F9 89 7D B0 F3 0F 10 45 08"};
inline constexpr Signature mobCauseFallDamage{0x02684550,
	"55 8B EC 6A FF 68 E8 AE E3 04 64 A1 00 00 00 00 50 83 EC 24 A1 24 1F 5C 06 33 C5 89 45 F0 53 56 57 50 8D 45 F4 "
	"64 A3 00 00 00 00 8B F9 89 7D E0 FF 35 B0 A2 C1 06"};
inline constexpr Signature mobKnockback{0x0268E510,
	"55 8B EC 83 EC 14 A1 24 1F 5C 06 33 C5 89 45 FC 56 8B F1 57 56 E8 49 C1 A6 FD 83 C4 04 84 C0 0F 84 73 01 00 00 "
	"F3 0F 10 45 18 51 F3 0F 11 04 24 56"};
inline constexpr Signature mobKnockbackMotion{0x0268E5C6,
	"8B CE E8 1B AC A0 FD F3 0F 10 0D 68 15 39 05 F3 0F 10 1F F3 0F 59 5D 18 F3 0F 10 40 18 F3 0F 10 67 04"};
inline constexpr Signature serverKnockback{0x020EF830,
	"55 8B EC 6A FF 68 18 53 DB 04 64 A1 00 00 00 00 50 83 EC 30 56 57 A1 24 1F 5C 06 33 C5 50 8D 45 F4 64 A3 00 00 00 00 "
	"8B F9 F3 0F 10 45 20 83 EC 14 F3 0F"};
inline constexpr Signature serverKnockbackCall{0x020EF898,
	"E8 FC 0C F4 FD 8B CF E8 97 4E FC FD 57 8D 4D C4 8B F0 E8 33 32 F4 FD 6A 00 50 57 8B CE"};
inline constexpr Signature webEntityInside{0x02CA9E10,
	"55 8B EC 56 8B 75 10 8B CE 57 8B 06 FF 90 7C 02 00 00 3D 3F 01 00 00 75 22 6A 0B 8D 8E 80 09 00 00 E8 9C D0 45 FD "
	"84 C0 74 11 6A 09 8D 8E 80 09 00 00"};
inline constexpr Signature webSlowdown{0x02CA9E4B,
	"8B 06 51 8B CE C7 04 24 00 00 80 3E FF 90 20 01 00 00 5F 5E 5D C2 0C 00 CC CC CC CC CC CC CC CC"};
inline constexpr Signature localPlayerMove{0x00FA28D0,
	"55 8B EC 51 8B 4D 08 8D 45 FC 50 E8 E4 8F 0C FF 8B 00 85 C0 74 12 FF 75 0C 50 E8 0A 98 10 FF 83 C4 08 8B E5 5D C2 08 00"};
inline constexpr Signature localPlayerMoveCall{0x00F9E347,
	"FF 96 9C 00 00 00 8B 75 08 57 56 E8 68 25 0D FF 8B 06 83 C4 08 8B CE 8B 80 98 00 00 00 FF D0 84 C0 75 1A 8B 06"};
inline constexpr Signature playerMove{0x026E10E0,
	"55 8B EC 51 8B 4D 08 8D 45 FC 56 50 E8 D3 A7 98 FD 8B 30 85 F6 74 1D FF 75 0C 56 E8 A1 43 93 FD 8B 06 83 C4 08 "
	"8B CE FF 90 F4 03 00 00 5E 8B E5 5D C2 08 00"};
inline constexpr Signature playerMoveCommon{0x026D5920,
	"55 8B EC 56 FF 75 0C 8B 75 08 56 E8 71 FB 93 FD 8B 06 83 C4 08 8B CE 5E 5D FF A0 F4 03 00 00 CC CC CC CC CC CC CC CC CC CC"};
inline constexpr Signature playerProxyStateVector{0x00FA9C60,
	"8B 49 08 E9 80 F5 0E FF CC CC CC CC CC CC CC CC 55 8B EC 8B 49 08 5D E9 2B AF 13 FF CC CC CC CC 8B 41"};
inline constexpr Signature playerProxyAsPlayer{0x00FAB0E0,
	"8B C1 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC 56 8B 71 08 83 C6 08 8B CE E8 1D D9 0B FF 84 C0 0F"};
inline constexpr Signature proxyStepHeight{0x00FA97F0,
	"55 8B EC 51 8B 41 08 F3 0F 10 80 B0 01 00 00 0F 2F 05 68 3C 39 05 77 08 F3 0F 10 80 AC 01 00 00 F3 0F 11 45 FC D9 45 FC 8B E5 5D C3 "
	"CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC 8B 49 08 8B 01 FF A0 AC 06 00 00"};
inline constexpr Signature stepProbeExpansion{0x022053B5,
	"8B 07 8B CF 8B 80 C0 00 00 00 FF D0 8B 07 8B CF D8 0D E8 15 39 05 8B 80 24 01 00 00 D9 9D F4 FE FF FF"};
inline constexpr Signature stepHeightTest{0x02205ACA,
	"8B 07 8B CF 8B 80 C0 00 00 00 FF D0 D9 5D C8 F3 0F 10 45 C8 0F 2F 05 68 3C 39 05 0F 86 57 06 00 00 80 BD FB FE"};
inline constexpr Signature stepFirstTry{0x02205B59,
	"8B 80 C0 00 00 00 C7 85 5C FF FF FF 00 00 00 00 C7 85 60 FF FF FF 00 00 00 00 FF D0 8B 07 8B CF D9 5D C8 F3 0F"};
inline constexpr Signature stepSecondTry{0x02205C78,
	"8B C8 F3 0F 11 45 C8 8B 10 8B 92 C0 00 00 00 FF D2 F3 0F 10 45 C8 8D 85 D0 FE FF FF F3 0F 11 85 D0 FE FF FF 8B CE"};
inline constexpr Signature moveReceiver{0x0220502D,
	"8B 45 0C 8B 0D 20 86 13 07 8B 7D 08 89 45 C0 64 A1 2C 00 00 00 89 BD F0 FE FF FF 8B 34 88 A1 B8 48 C1 06 89 B5 EC FE FF FF"};
inline constexpr Signature moveCapture{0x022050A3,
	"FF 90 A0 01 00 00 8B 46 08 8B CF F3 0F 7E 06 89 85 08 FF FF FF 8B 07 66 0F D6 85 00 FF FF FF 8B 40 40 FF D0 84 C0 75 40"};
inline constexpr Signature actorCollisionFlag{0x0220514E,
	"8B 07 8B CF 6A 2F 8B 80 00 01 00 00 FF D0 84 C0 8B 07 0F 85 CD 00 00 00 8D 8D 00 FF"};
inline constexpr Signature actorCollisionBranch{0x0220515C,
	"84 C0 8B 07 0F 85 CD 00 00 00 8D 8D 00 FF FF FF 51 8B CF FF 90 90 01 00 00 8B 07 8B CF 8B 80 24 01 00"};
// The desktop fullscreen renderer inlines the inside-block draw in an aligned stack frame.
inline constexpr Signature fullScreenEffectCall{0x00A8738E,
	"F3 0F 10 46 08 F3 0F 11 04 24 FF B5 0C FF FF FF FF 75 D4 56 E8 A0 18 58 FF 8B 8F 28 01 00 00 8B"};
inline constexpr Signature fullScreenEffectRender{0x0120EA30,
	"53 8B DC 83 EC 08 83 E4 F8 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 6A FF 68 C9 6E C1 04 64 A1 00 00 00 00 50 53 "
	"81 EC F8 00 00 00 A1 24 1F 5C 06 33 C5 89 45 EC 56 57 50 8D 45 F4 64 A3 00 00 00 00 89 4D 98 8B 43 0C 8B 7B 10 "
	"8B CF 8B 73 08 89 75 8C 89 45 88 E8 AB 37 E3 FE"};
inline constexpr Signature insideBlockOverlayDraw{0x0120EF04,
	"0F 28 05 B0 C6 4A 05 8D 45 AC 50 8D 4D BC 0F 11 45 D8 E8 C7 60 EA FE 57 8D 45 BC 8B CF 50 FF 75 90 E8 43 CB EA FE"};
inline constexpr Signature insideBlockOverlayDone{0x0120F18A,
	"8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 8B 4D EC 33 CD E8 25 C9 E6 FE 8B E5 5D 8B E3 5B C2 10 00"};
inline constexpr std::uint32_t insideBlockOverlayActorOffset = 0x10; // [EBX + offset]
inline constexpr Signature actorFallDistanceClear{0x0220355D,
	"C7 87 58 01 00 00 00 00 00 00 FF 90 8C 03 00 00 8B 07 8B CF FF 90 88 03 00 00"};

// Stock command limits and their owning frames. The !Mods variant below has
// the corresponding writes baked into the image and is detected separately.
inline constexpr Signature modFillFrame{0x01FC74E3,
	"50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 75 8C 8B 45 08 8B 15 ?? ?? ?? ?? 89 85 54 FF FF FF 8B 45 0C 89 45 80"};
inline constexpr Signature modFillVolumeFrame{0x01FC75F4,
	"89 55 C8 0F 4D C8 89 75 B8 8B 45 88 2B D7 89 45 CC 42 2B 85 58 FF FF FF 40 89 4D C4 0F AF C2 2B CE 41 89 7D BC 0F AF C1 89 45 88"};
inline constexpr Signature modFillCheck{0x01FC761F,
	"3D 00 80 00 00 0F 8E 1B 01 00 00 50 8D 8D 14 FF FF FF E8 E8 14 15 FE 68 00 80 00 00 8D 8D 30 FF FF FF C6 45 FC 04"};
inline constexpr Signature modFillContinue{0x01FC7745,
	"33 FF 89 BD 58 FF FF FF 89 7D D0 8B 45 8C 8B 8D 54 FF FF FF 57 C6 45 FC 08 83 78 04 0A 8D 45 C4 50 8D 45 B8 50"};
inline constexpr Signature modTickingFrame{0x030020BD,
	"8B D1 89 55 C8 8B 3A 8B 45 0C 8B 4D 08 89 45 C4 8B 7F 04 8B 45 10 89 45 CC 8A 45 14 8B 37 89 4D D4 88 45 C0 C7 45 D0 00 00 00 00"};
inline constexpr Signature modTickingCheck{0x030020E8,
	"3B F7 74 33 0F 1F 40 00 8B 4E 0C E8 BA 92 09 FD 8B C8 E8 1E CC 0A FD 8B 4D D0 8B 36 03 C8 89 4D D0 3B F7 75 E3"};
inline constexpr Signature modTickingCaps{0x0300210D,
	"83 F9 0A 72 0A B8 01 00 00 00 E9 6D 01 00 00 8B 4D D4 8B 45 CC 83 78 24 64 7E 07 33 C0 E9 5A 01 00 00 C7 45 E8 00 00 00 00"};
inline constexpr Signature modPistonFrame{0x02A9B31E,
	"88 45 D8 8D 82 0C 01 00 00 89 55 DC 89 45 CC 56 8B 75 0C 57 8B 7D 08 3B CB 74 28 8B 06"};
inline constexpr Signature modPistonPlanFrame{0x02A9B861,
	"8B 5D 08 56 57 8B F1 89 5D E0 E8 56 3F 67 FD 8B 0B 8B F8 57 89 7D E4 8B 51 08 8B CB FF D2 8B 48 08"};
inline constexpr Signature modPistonCheck{0x02A9B6DC,
	"83 F8 0C 0F 96 C0 33 CD E8 DD 03 5E FD 8B E5 5D C2 10 00 CC CC CC CC"};
inline constexpr Signature modPistonPlanCheck{0x02A9B96E,
	"83 F8 0C 77 2A 6A 00 57 53 FF 75 E4 8B CE FF 75 E0 E8 B2 00 62 FD 84 C0 75 15 5F 5E B0 01 5B 8B 4D FC 33 CD"};
inline constexpr Signature modMovingRenderFrame{0x0117424D,
	"8B 77 04 8B CE 89 45 A0 8B 07 8B 7F 0C 89 45 98 89 75 B0 E8 23 F5 E8 FE 8B CE 89 45 A8"};
inline constexpr Signature modMovingOffsetArgs{0x011742F6,
	"F3 0F 10 43 0C 8B F0 8B 7D B0 8D 45 D0 51 F3 0F 11 04 24 8B CF FF 75 98 50"};
inline constexpr Signature modMovingOffsetCall{0x0117430F,
	"E8 9E D5 F6 FE 83 EC 0C 8B CE F3 0F 10 40 08 F3 0F 11 44 24 08 F3 0F 10 40 04 F3 0F 11 44 24 04"};
inline constexpr Signature modMovingOffsetResult{0x02A96F88,
	"8B E5 5D C2 0C 00 8B 4D FC 8B C6 5F C7 06 00 00 00 00 33 CD C7 46 04 00 00 00 00 C7 46 08 00 00 00 00"};
inline constexpr Signature modMovingRenderAux{0x011744A4,
	"8B CA 83 C0 0C 50 E8 14 93 EF FE 8B 45 AC 46 83 FE 0B 75 A8 8B 4D A8 8B 73 3C 8B 01 FF 50 04 6A 00 57 50 8D 45 DC 8B CE 50 FF 75 A8 FF 75 B0 "
	"E8 29 D3 F3 FE 8B F0 8B 45 A8 8B C8 8B 10 FF 52 04 6A 00 83 C0 0F"};
inline constexpr Signature modMovingRenderFinish{0x011744F3,
	"8D 0C C3 8B C4 51 C7 00 02 00 00 00 8B CE 89 50 04 8B 45 A0 83 C0 0C 50 E8 B3 92 EF FE 8B 55 A4 8B 35 CC D9 C1 06"};
inline constexpr Signature modLiquidTick{0x02B97D70,
	"55 8B EC 6A 00 FF 75 10 FF 75 0C FF 75 08 E8 22 AE 49 FD 5D C2 0C 00"};
inline constexpr Signature modLiquidSpreadFrame{0x02B97AE0,
	"55 8B EC 51 53 8B 5D 08 56 57 FF 75 18 8B 7D 0C 8B F1 FF 75 14 89 75 FC 57 53 E8 D1 BE 4C FD 84 C0 0F 84 65 01 00 00"};
inline constexpr Signature modLiquidSpreadDepth{0x02B97C13,
	"FF 75 10 8D 4D 14 68 ?? ?? ?? ?? 51 8B C8 E8 CD 2C 4C FD 8B 00 85 C0 74 49 6A 03 FF 75 18 8B CB 50 57 E8 5B BB 48 FD"};
inline constexpr Signature modLiquidSchedule{0x02B97C4E,
	"53 8B CE E8 38 A1 55 FD 8B 4D FC 8B F0 E8 EE 06 58 FD 6A 00 56 50 57 8B CB E8 23 C3 50 FD 5F 5E 5B 8B E5 5D C2 14 00"};
inline constexpr Signature modStructureFrame{0x02F09082,
	"8B 75 08 8D 59 38 57 8B CB 89 5D EC E8 F2 67 1F FD 8B 08 89 4D F0 8B 48 04 89 4D F4 8B CB 8B 40 08 89 45 F8 E8 74 9D 1D FD"};
inline constexpr Signature modStructureClamp{0x02F090AB,
	"8B 1D ?? ?? ?? ?? B9 00 01 00 00 2B 4E 04 8B 35 ?? ?? ?? ?? 2B 48 04 39 4D F4 A1 ?? ?? ?? ?? 0F 4C 4D F4 3B 5D F8 8B 15 ?? ?? ?? ?? 0F 4D 5D F8"};
inline constexpr Signature modStructureStore{0x02F09112,
	"E8 89 AC 0F FD 8B 45 F0 F3 0F 10 0D ?? ?? ?? ?? 48 8B 4D EC 66 0F 6E C0 8B 45 F4 0F 5B C0 48"};
inline constexpr Signature modStructureEditor1{0x0354D4C1,
	"8D 86 28 06 00 00 50 8D 8E 50 06 00 00 E8 EC 2B B5 FC EB 18 83 FF 02 75 13"};
inline constexpr Signature modStructureEditor2{0x03552D9D,
	"8D 86 28 06 00 00 50 8D 8E 50 06 00 00 E8 10 D3 B4 FC EB 18 83 FF 02 75 13"};
inline constexpr Signature modStructureEditor3{0x03557951,
	"8D 83 28 06 00 00 50 8D 8B 50 06 00 00 E8 5C 87 B4 FC 8B 4D FC 5F 5E 33 CD 5B"};
inline constexpr std::uint32_t modStructureEditorVtable = 0x052FCB64;
inline constexpr std::uint32_t modStructureEditorPositionOffset = 0x628;
inline constexpr std::uint32_t modStructureEditorSettingsOffset = 0x688;
inline constexpr std::uint32_t modStructureValidate = 0x02F09070;
inline constexpr std::uint32_t modMovingActorVtable = 0x0522B8E0;
inline constexpr std::uint32_t modMovingRendererVtable = 0x05086A90;
inline constexpr std::uint32_t modMovingRenderer = 0x011741B0;
inline constexpr std::uint32_t modMovingOffset = 0x02A96E20;
inline constexpr std::uint32_t modLiquidVtable = 0x0524F528;
inline constexpr Signature modNetherFrame{0x0396AB58,
	"89 4D F0 89 4D EC 8B 5D 08 83 EC 18 8B 7D 0C 89 4D E8 8B CC 8B 35 ?? ?? ?? ?? 6A 06 68 ?? ?? ?? ?? C7 41 10 00 00 00 00"};
inline constexpr Signature modNetherHeight{0x0396AB90,
	"68 80 00 00 00 56 53 8B 5D F0 8B CB E8 06 CC 78 FC B8 20 00 00 00 C7 45 FC 00 00 00 00 68 00 13 00 00 C7 03 A0 03 75 05"};
inline constexpr Signature modNetherLevelStore{0x02D313B0,
	"8B 45 08 89 46 24 33 C0 C7 06 ?? ?? ?? ?? C7 46 04 ?? ?? ?? ?? 66 89 46 28"};
inline constexpr std::uint32_t modFillVtable = 0x0514707C;
inline constexpr std::uint32_t modFillExecute = 0x01FC74C0;
inline constexpr std::uint32_t modTickingContinue = 0x0300212F;

// Recognize all of a pre-existing patch group before exposing it as read-only.
inline constexpr Signature modExternalPiston{0x02A9B6C6,
	"04 2B 08 B8 AB AA AA 2A F7 E9 8B 4D FC D1 FA 8B C2 C1 E8 1F 03 C2 83 F8 FF 0F 96 C0 33 CD E8 DD 03 5E FD 8B E5 5D C2 10 00"};
inline constexpr Signature modExternalPistonPlan{0x02A9B958,
	"B8 AB AA AA 2A 2B 8E 0C 01 00 00 F7 E9 D1 FA 8B C2 C1 E8 1F 03 C2 83 F8 FF 77 2A 6A 00 57 53 FF 75 E4 8B CE FF 75 E0 E8 B2 00 62 FD"};
inline constexpr Signature modExternalMovingOffset{0x011742F6,
	"F3 0F 10 43 0C 8B F0 8B 7D B0 8D 45 D0 51 F3 0F 11 04 24 8B CF FF 75 98 50 90 90 90 90 90 83 EC 0C 8B CE"};
inline constexpr Signature modExternalMovingUpdates{0x011744A4,
	"8B CA 83 C0 0C 50 E8 14 93 EF FE 8B 45 AC 46 83 FE 0B 90 90 8B 4D A8 8B 73 3C 8B 01 FF 50 04 6A 00 57 50 8D 45 DC 8B CE 50 FF 75 A8 FF 75 B0 "
	"90 90 90 90 90 8B F0 8B 45 A8 8B C8 8B 10 90 90 90 6A 00 83 C0 0F"};
inline constexpr Signature modExternalMovingFinish{0x011744F3,
	"8D 0C C3 8B C4 51 C7 00 02 00 00 00 8B CE 89 50 04 8B 45 A0 83 C0 0C 50 90 90 90 90 90 8B 55 A4 8B 35 CC D9 C1 06"};
inline constexpr Signature modExternalNether{0x0396AB8F,
	"57 68 00 01 00 00 56 53 8B 5D F0 8B CB E8 06 CC 78 FC B8 20 00 00 00 C7 45 FC 00 00 00 00"};
inline constexpr Signature modExternalFill{0x01FC761F,
	"3D FF FF FF 7F 0F 8E 1B 01 00 00 50 8D 8D 14 FF FF FF E8 E8 14 15 FE 68 FF FF FF 7F 8D 8D 30 FF FF FF C6 45 FC 04"};
inline constexpr Signature modExternalTicking{0x0300210D,
	"83 F9 0A 72 0A B8 01 00 00 00 90 90 90 90 90 8B 4D D4 8B 45 CC 83 78 24 64 7E 07 33 C0 90 90 90 90 90 C7 45 E8 00 00 00 00"};
inline constexpr std::uint32_t modExternalStructureBounds = 0x06135E14;

inline constexpr Signature modMaxPlayersCall{0x0200269C,
	"E8 FD 26 01 FE 8B 0D ?? ?? ?? ?? 89 45 C8 E8 81 C0 02 FE 83 3F 04 8B B0 FC 01 00 00"};
inline constexpr Signature modMaxPlayersCheck{0x01E278F0,
	"8B 15 ?? ?? ?? ?? 3B CA 7E 09 8B CA BE 01 00 00 00 EB 09 3B C8 7D 05 8B C8 83 CE FF 8B 87 FC 01 00 00 89 8F FC 01 00 00 3B C1 74 18"};
inline constexpr Signature modSpongeFrame{0x02C3765A,
	"8B 75 08 0F 57 C0 0F 11 45 DC C7 45 EC 00 00 00 00 6A 08 C7 45 DC 00 00 00 00"};
inline constexpr Signature modSpongeDepth1{0x02C3778F,
	"83 F8 06 0F 83 36 02 00 00 8B 55 EC 40 8B 4D E4 89 45 C4 8B 45 D0 89 45 C0 8B 45 D4"};
inline constexpr Signature modSpongeDepth2{0x02C37870,
	"83 F8 06 0F 83 55 01 00 00 8B 55 EC 40 8B 4D E4 89 45 C0 8B 45 D0 89 45 C4 8B 45 D4"};
inline constexpr Signature modSpongeDepth3{0x02C3793B,
	"83 F8 06 0F 83 8A 00 00 00 8B 55 EC 40 8B 4D E4 89 45 C0 8B 45 D0 89 45 C4 8B 45 D4"};
inline constexpr Signature modSpongeCount{0x02C379E6,
	"83 FF 40 77 08 85 D2 0F 85 FD FC FF FF 8D 4D DC E8 64 BE 41 FD 85 FF 0F 95 C0"};
inline constexpr std::uint32_t modPlayerOriginTable = 0x0513FF68;
inline constexpr std::uint32_t modServerOriginTable = 0x0513FE60;
inline constexpr std::uint32_t modVirtualOriginTable = 0x05140314;
inline constexpr std::uint32_t modPlayerOriginLevel = 0x01F36210;
inline constexpr std::uint32_t modServerOriginLevel = 0x01F36280;
inline constexpr std::uint32_t modVirtualOriginLevel = 0x01F362A0;
inline constexpr std::uint32_t modNetworkHandlerTable = 0x0512277C;
inline constexpr std::uint32_t modMaxPlayersTable = 0x0514A15C;
inline constexpr std::uint32_t modMaxPlayersExecute = 0x020025F0;
inline constexpr std::uint32_t modMaxPlayersSetter = 0x01E278D0;
inline constexpr std::uint32_t modMaxPlayersContinue = 0x01E2790C;
inline constexpr std::uint32_t modMaxPlayersLimit = 0x0515DC9C;

inline constexpr Signature isCreativePlayer{0x026E03F0,
	"8B 81 48 22 00 00 83 F8 01 74 1E 83 F8 04 74 19 83 F8 05 75 11 E8 C7 39 98 FD 8B C8 E8 14 03 94 FD 83 F8 01 74 03 32 C0 C3 B0 01 C3"};
inline constexpr Signature selectHotbar{0x003EA120,
	"55 8B EC 56 8B 75 08 8B CE 8B 06 FF 50 6C 85 C0 74 57 8B 06 8B CE FF 90 5C 03 00 00 8B C8 85 C9 74 47 8B 01 8B 80"};
inline constexpr Signature selectHotbarCall{0x003EA16D,
	"8B 06 8B CE FF 50 6C 8B C8 E8 AF 9F CA FF 6A 00 8D 4F FF 51 8B C8 E8 BD 71 D3 FF 5F 5E 5D C3 CC CC CC"};
inline constexpr Signature selectHotbarStore{0x026EE2E0,
	"55 8B EC 56 8B F1 8B 8E A4 00 00 00 E8 12 0B A1 FD 8B 55 08 3B D0 7D 10 85 D2 78 0C 8A 45 0C "
	"89 56 08 88 86 A0 00 00 00 5E 5D C2 08 00"};
inline constexpr Signature getInventoryItem{0x027CC490,
	"55 8B EC 56 8B 75 08 57 85 F6 78 2E 8B 79 7C B8 39 8E E3 38 8B 89 80 00 00 00 2B CF F7 E9 C1 FA 05 8B C2 C1 E8 1F 03 C2 3B F0 7D 0E 8D"};
inline constexpr Signature slot1Registration{0x00D28709,
	"C7 00 40 AA 45 05 89 40 24 83 EC 18 C7 45 FC 06 00 00 00 8B CC 6A 0C C7 41 10 00 00 00 00 C7 41 14 0F 00 00 00 "
	"68 34 99 45 05 C6 01 00 E8 80 95 33 FF 8B CE"};
inline constexpr Signature slot1Callback{0x00D1E3F0,
	"55 8B EC 6A 01 FF 75 0C E8 26 DE 30 FF 83 C4 08 5D C2 08 00"};

// The first timer call in each update drives simulation. The adjacent call
// advances the other clock and continues to use its original rate.
inline constexpr Signature gameFrameOwner{0x004BF150,
	"55 8B EC 6A FF 68 76 AA AB 04 64 A1 00 00 00 00 50 81 EC 14 04 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F9 89 BD 24 FE FF FF"};
inline constexpr Signature gameFrameCall{0x0153F1D5,
	"8B 4B 1C 83 C1 08 E8 08 A8 BC FE E9 FB FE FF FF 8B 4D E8 85 C9 0F 84 82 01 00 00 8B 01 FF 50 08"};
inline constexpr Signature primaryClientCall{0x004BFC50,
	"8D 4F 10 E8 3E 6A B8 FF 8B C8 8B 10 8B 82 D4 03 00 00 FF D0 8B C8 8B 10 8B 42 30 FF D0"};
inline constexpr Signature getPrimaryClient{0x004A6B40,
	"8B 89 C8 01 00 00 56 8B 41 04 80 78 0D 00 75 14 8B F0 8B 00 80 78 0D 00 74 F6 3B F1 74 06 "
	"80 7E 10 00 76 02 8B F1 3B F1 75 43 6A 01 68 04 68 3A 05 68 40 0A 3A 05 68 F7 26 00 00"};
inline constexpr Signature clientTimerCalls{0x004BFC76,
	"8B 8F 38 02 00 00 66 0F 6E C0 0F 5B C0 F3 0F 5E C8 F3 0F 11 8D 30 FE FF FF F3 0F 11 0C 24 E8 BD 5A B7 FF "
	"F3 0F 10 85 30 FE FF FF 51 8B 8F 3C 02 00 00 F3 0F 11 04 24 E8 A4 5A B7 FF"};
inline constexpr Signature serverFrameOwner{0x020DBDC0,
	"55 8B EC 6A FF 68 D7 32 DB 04 64 A1 00 00 00 00 50 81 EC 28 01 00 00 A1 24 1F 5C 06 33 C5 89 45 F0 "
	"56 57 50 8D 45 F4 64 A3 00 00 00 00 8B F1 89 B5 68 FF FF FF"};
inline constexpr Signature serverTimerCalls{0x020DBE83,
	"8B 4E 60 C7 04 24 00 00 00 00 E8 C4 98 F5 FD 51 8B 4E 64 C7 04 24 00 00 00 00 E8 B4 98 F5 FD "
	"8B 4E 54 E8 10 1F F7 FD 8D 86 98 00 00 00"};
inline constexpr Signature minecraftTimerStore{0x0300887B,
	"8B 45 34 8D 8F 88 00 00 00 89 47 70 8B 45 38 89 47 74 8B 45 28 89 47 78 8B 45 2C"};
inline constexpr Signature getMinecraftTimer{0x03009610,
	"8B 41 70 C3 CC CC CC CC CC CC CC CC CC CC CC CC 83 79 68 00 0F 95 C0 C3 CC CC CC CC CC CC CC CC 55"};
inline constexpr Signature advanceTimer{0x021BD840,
	"55 8B EC 83 EC 14 56 8B F1 8B 46 34 85 C0 78 29 75 15 C7 46 04 00 00 00 00 C7 46 08 00 00 00 00 5E 8B E5 5D C2 04 00 "
	"48 C7 46 04 01 00 00 00 89 46 34 5E 8B E5 5D C2 04 00 8B 4E 5C 85 C9 0F 84 8E 01 00 00 8B 01 53 57 8B 40 08 FF D0"};
inline constexpr Signature timerRestoreCaller{0x021BD964,
	"F3 0F 10 4D 08 0F 57 E4 0F 2F CC 5F 5B F2 0F 5A C0 F3 0F 59 05 10 04 3B 05 0F 28 D0 F3 0F 5C 56 18 F3 0F 11 46 18"};
inline constexpr Signature timerTickInput{0x021BD9C2,
	"F3 0F 10 4E 0C F3 0F 5F D4 B9 0A 00 00 00 F3 0F 5D 15 28 13 39 05 F3 0F 59 CA F3 0F 11 56 1C F3 0F 59 0E"};
inline constexpr Signature timerTickRemainder{0x021BD9E5,
	"F3 0F 58 4E 10 F3 0F 2C C1 3B C1 66 0F 6E C0 0F 4F C1 0F 5B C0 89 46 04 F3 0F 5C C8 F3 0F 11 4E 10 F3 0F 11 4E 08 5E 8B E5 5D"};
inline constexpr Signature overworldTime{0x02D3A180,
	"55 8B EC 8B 4D 08 B8 F1 19 76 05 F7 E9 F3 0F 10 05 60 1C 39 05 C1 FA 09 8B C2 C1 E8 1F 03 C2 69 C0 C0 5D 00 00 "
	"2B C8 66 0F 6E D1 0F 5B D2 F3 0F 58 55 0C F3 0F 59 15"};

inline constexpr std::uint32_t chatControllerVtable = 0x04FAA464;
inline constexpr std::uint32_t chatControllerModelOffset = 0x600;
inline constexpr std::uint32_t chatControllerTextOffset = 0x610;
inline constexpr std::uint32_t screenModelVtable = 0x0501E744;
inline constexpr std::uint32_t clientInstanceVtable = 0x04F7B484;
inline constexpr std::uint32_t guiDataVtable = 0x04F9C96C;
inline constexpr std::uint32_t screenModelClientOffset = 0x10;
inline constexpr std::uint32_t clientGuiOffset = 0x4BC;
inline constexpr std::uint32_t clientGuiSlot = 0xCE;
inline constexpr std::uint32_t clientGuiThunk = 0x00105F32;
inline constexpr std::uint32_t clientGameOffset = 0x64;
inline constexpr std::uint32_t minecraftGameInterfaceOffset = 0x18;
inline constexpr std::uint32_t minecraftGameVtable = 0x04F800CC;
inline constexpr std::uint32_t minecraftGameInterfaceVtable = 0x04F80190;
inline constexpr std::uint32_t localServerOffset = 0x1DC;
inline constexpr std::uint32_t serverInstanceVtable = 0x0515AE38;
inline constexpr std::uint32_t clientPlayerOffset = 0xB4;
inline constexpr std::uint32_t clientPlayerSlot = 0x1B;
inline constexpr std::uint32_t clientPlayerThunk = 0x00031B2E;
inline constexpr std::uint32_t localPlayerVtable = 0x05072840;
inline constexpr std::uint32_t actorPositionOffset = 0x3EC;
inline constexpr std::uint32_t actorPositionSlot = 0xE;
inline constexpr std::uint32_t actorPositionThunk = 0x00021ED1;
inline constexpr std::uint32_t actorRotationSlot = 0x13;
inline constexpr std::uint32_t actorYawOffset = 0xDC;

inline constexpr std::uint32_t uiContextVtable = 0x05096F40;
inline constexpr std::uint32_t uiSceneVtable = 0x0502D4D0;
inline constexpr std::uint32_t hudControllerVtable = 0x04FC6124;
inline constexpr std::uint32_t sceneStackVtable = 0x0502A028;
inline constexpr std::uint32_t uiContextClientOffset = 0x4;
inline constexpr std::uint32_t uiContextScreenOffset = 0x8;
inline constexpr std::uint32_t uiContextFontHandleOffset = 0x50;
inline constexpr std::uint32_t fontHandleDefaultFontOffset = 0x8;
inline constexpr std::uint32_t uiContextSceneOffset = 0x94;
inline constexpr std::uint32_t uiSceneViewOffset = 0x18;
inline constexpr std::uint32_t uiViewControllerOffset = 0x38;
inline constexpr std::uint32_t guiRawSizeOffset = 0xC;
inline constexpr std::uint32_t guiScaledSizeOffset = 0x1C;
inline constexpr std::uint32_t clientSceneStackOffset = 0x480;
inline constexpr std::uint32_t gameMainSceneStackOffset = 0x15C;  // Relative to the MinecraftGame interface.
inline constexpr std::uint32_t sceneStackBeginOffset = 0x4;
inline constexpr std::uint32_t sceneStackEndOffset = 0x8;
inline constexpr std::uint32_t sceneStackTopSlot = 0x9;
inline constexpr std::uint32_t clientUpdateSlot = 0x11;
inline constexpr std::uint32_t clientTopSceneSlot = 0xD4;
inline constexpr std::uint32_t clientSceneStackSlot = 0xDA;
inline constexpr std::uint32_t clientMainSceneStackSlot = 0xDB;
inline constexpr std::uint32_t measureTextSlot = 0x1;
inline constexpr std::uint32_t drawTextSlot = 0x4;
inline constexpr std::uint32_t flushTextSlot = 0x6;
inline constexpr std::uint32_t fillRectangleSlot = 0xD;
inline constexpr std::uint32_t isMouseGrabbedSlot = 0x90;
inline constexpr std::uint32_t grabMouseSlot = 0x111;
inline constexpr std::uint32_t releaseMouseSlot = 0x112;

inline constexpr std::uint32_t minecraftVtable = 0x0529DDDC;
inline constexpr std::uint32_t clientMinecraftOffset = 0x68;
inline constexpr std::uint32_t clientLevelSlot = 0xA2;
inline constexpr std::uint32_t clientRendererSlot = 0xAE;
inline constexpr std::uint32_t clientRendererOffset = 0x74;
inline constexpr std::uint32_t levelRendererVtable = 0x0508EFC8;
inline constexpr std::uint32_t playerRendererVtable = 0x05091434;
inline constexpr std::uint32_t playerRendererOffset = 0x230;
inline constexpr std::uint32_t rendererClientOffset = 0x14F0;
inline constexpr std::uint32_t rendererDimensionOffset = 0x978;
inline constexpr std::uint32_t dimensionLevelOffset = 0x24;
inline constexpr std::uint32_t overworldDimensionVtable = 0x05330838;
inline constexpr std::uint32_t overworldFogSlot = 0x27;
inline constexpr std::uint32_t fogColorReturn = 0x0127D7B4;
inline constexpr std::uint32_t worldFovReturn = 0x003665DD;
inline constexpr std::uint32_t clientCameraManagerSlot = 0xB1;
inline constexpr std::uint32_t clientCameraManagerOffset = 0xA8;
inline constexpr std::uint32_t managerCameraOffset = 0x218;
inline constexpr std::uint32_t cameraQuaternionOffset = 0x80;
inline constexpr std::uint32_t cameraFrontOffset = 0xE8;
inline constexpr std::uint32_t cameraSyncEnabledOffset = 0xE9;
inline constexpr std::uint32_t cameraPitchBiasOffset = 0xEC;
inline constexpr std::uint32_t cameraYawBiasOffset = 0xF0;
inline constexpr std::uint32_t inputCameraSyncReturn = 0x00453084;
inline constexpr std::uint32_t managerControllerMapOffset = 0xC;
inline constexpr std::uint32_t managerControllerEndOffset = 0x10;
inline constexpr std::uint32_t managerFallbackControllerOffset = 0x50;
inline constexpr std::uint32_t managerCameraKeyOffset = 0x1D0;
inline constexpr std::uint32_t cameraNodeControllerOffset = 0x28;
inline constexpr std::uint32_t cameraBehaviorsBeginOffset = 0x110;
inline constexpr std::uint32_t cameraBehaviorsEndOffset = 0x114;
inline constexpr std::uint32_t firstPersonLookVtable = 0x04F7143C;
inline constexpr std::uint32_t orbitLookVtable = 0x04F71638;
inline constexpr std::uint32_t cameraHeadingSetterSlot = 0x6;
inline constexpr std::uint32_t firstPersonPendingYawOffset = 0x10;
inline constexpr std::uint32_t orbitCurrentAnglesOffset = 0x18;
inline constexpr std::uint32_t orbitTargetAnglesOffset = 0x24;
inline constexpr std::uint32_t orbitAngularVelocityOffset = 0x34;
inline constexpr std::uint32_t baseLightBuilderVtable = 0x05093B1C;
inline constexpr std::uint32_t overworldLightBuilderVtable = 0x0530162C;
inline constexpr std::uint32_t endLightBuilderVtable = 0x05301654;
inline constexpr std::uint32_t netherLightBuilderVtable = 0x05301734;
inline constexpr std::uint32_t lightBuilderSlot = 0x4;
inline constexpr std::uint32_t lightBuilderDimensionOffset = 0x4;
inline constexpr std::uint32_t baseLightDataVtable = 0x04F7BBE8;
inline constexpr std::uint32_t lightGammaOffset = 0x14;
inline constexpr std::uint32_t lightSkylightOffset = 0x18;

inline constexpr std::uint32_t levelVtable = 0x05275DE0;
inline constexpr std::uint32_t clientLevelVtable = 0x0504F660;
inline constexpr std::uint32_t levelSolidHitOffset = 0xBA0;
inline constexpr std::uint32_t hitTypeOffset = 0x18;
inline constexpr std::uint32_t hitFaceOffset = 0x1C;
inline constexpr std::uint32_t hitBlockOffset = 0x20;
inline constexpr std::uint32_t hitPointOffset = 0x2C;
inline constexpr std::uint32_t actorPitchOffset = 0xD8;
inline constexpr std::uint32_t actorRegionOffset = 0x2D8;
inline constexpr std::uint32_t regionDimensionOffset = 0x18;
inline constexpr std::uint32_t dimensionIdOffset = 0x8C;
inline constexpr std::uint32_t regionVtable = 0x0526E054;
inline constexpr std::uint32_t getBlockSlot = 0x2;
inline constexpr std::uint32_t blockVtable = 0x052306B0;
inline constexpr std::uint32_t blockLegacySlot = 0x1;
inline constexpr std::uint32_t blockLegacyOffset = 0x8;
inline constexpr std::uint32_t commandBlockVtable = 0x0523D158;
inline constexpr std::uint32_t structureBlockVtable = 0x05260F74;
inline constexpr std::uint32_t localPlayerTickSlot = 0x28;
inline constexpr std::uint32_t localPlayerClientOffset = 0x25D8;
inline constexpr std::uint32_t hudModelOffset = 0x600;
inline constexpr std::uint32_t playerInventoryOffset = 0x1080;
inline constexpr std::uint32_t inventoryProxyVtable = 0x051D8658;
inline constexpr std::uint32_t itemStackVtable = 0x0520D928;
inline constexpr std::uint32_t stackItemOffset = 0x8;
inline constexpr std::uint32_t itemIdOffset = 0x5A;
inline constexpr std::uint32_t woodenAxeId = 0x10F;
inline constexpr std::uint32_t itemBlockHolderOffset = 0x124;
inline constexpr std::uint32_t blockItemVtable = 0x051FFD9C;
inline constexpr std::uint32_t blockItemPropertySlot = 0x4;
inline constexpr std::uint32_t blockLegacyNameOffset = 0x20;
inline constexpr std::uint32_t blockLegacyNamespaceOffset = 0x38;
inline constexpr std::uint32_t localPlayerPositionSlot = 0xD;
inline constexpr std::uint32_t selectionScreenOffset = 0x1C;
inline constexpr std::uint32_t selectionCameraOffset = 0x5D4;
inline constexpr std::uint32_t selectionMaterialOffset = 0x14B0;
inline constexpr std::uint32_t selectionColorOffset = 0x1C;
inline constexpr std::uint32_t selectionTessellatorOffset = 0x68;
inline constexpr std::uint32_t tessellatorTranslationOffset = 0xBC;
inline constexpr std::uint32_t tessellatorBlockedOffset = 0x139;
inline constexpr std::uint32_t tessellatorBuildingOffset = 0x16C;

inline constexpr std::uint32_t playScreenVtable = 0x0501B06C;
inline constexpr std::uint32_t playScreenClientOffset = 0x128;
inline constexpr std::uint32_t playScreenRenderSlot = 0x67;
inline constexpr std::uint32_t playScreenPickReturn = 0x00A85DD6;
inline constexpr std::uint32_t solidCursorReturn = 0x00A82183;
inline constexpr std::uint32_t liquidCursorReturn = 0x00A8225B;
inline constexpr std::uint32_t pickLevelFrameOffset = 0x18C;
inline constexpr std::uint32_t pickActorFrameOffset = 0x188;
inline constexpr std::uint32_t pickLimitFrameOffset = 0x1AC;
inline constexpr std::uint32_t hitResultSize = 0x5C;
inline constexpr std::uint32_t levelLiquidHitOffset = 0xBFC;
inline constexpr std::uint32_t hitLiquidFlagOffset = 0x3C;
inline constexpr std::uint32_t hitLiquidFaceOffset = 0x3D;
inline constexpr std::uint32_t hitLiquidBlockOffset = 0x40;
inline constexpr std::uint32_t blockUseVtable = 0x051F18B4;
inline constexpr std::uint32_t blockUseValidateSlot = 0x3;
inline constexpr std::uint32_t blockUseKindOffset = 0x34;
inline constexpr std::uint32_t blockUsePositionOffset = 0x38;
inline constexpr std::uint32_t blockUseLimitFrameOffset = 0xB8;
inline constexpr std::uint32_t serverMinecraftOffset = 0x54;
inline constexpr std::uint32_t serverLevelVtable = 0x0515BB3C;
inline constexpr std::uint32_t serverPlayerVtable = 0x0515C4DC;
inline constexpr std::uint32_t actorUniqueIdOffset = 0xC8;

inline constexpr std::uint32_t gameModeVtable = 0x051F1854;
inline constexpr std::uint32_t survivalModeVtable = 0x051F1BD8;
inline constexpr std::uint32_t playerGameModeOffset = 0x1770;
inline constexpr std::uint32_t gameModePlayerOffset = 0x8;
inline constexpr std::uint32_t gameModeBuildSlot = 0x6;
inline constexpr std::uint32_t gameModeAttackSlot = 0xE;
inline constexpr std::uint32_t localPlayerSwingSlot = 0xCC;
inline constexpr std::uint32_t crystalActorVtable = 0x0532983C;
inline constexpr std::uint32_t crystalItemVtable = 0x0532F12C;
inline constexpr std::uint32_t bowItemVtable = 0x05200714;
inline constexpr int bowUseDuration = 0x11940;
inline constexpr std::uint32_t gameModeStartMiningSlot = 0x1;
inline constexpr std::uint32_t gameModeContinueMiningSlot = 0x3;
inline constexpr std::uint32_t gameModeMiningProgressOffset = 0x1C;
inline constexpr std::uint32_t creativePlayerSlot = 0xD5;
inline constexpr std::uint32_t playerDropStackSlot = 0xD8;
inline constexpr std::uint32_t actorFeetYOffset = 0x3CC;
inline constexpr std::uint32_t actorMotionOffset = 0x404;
inline constexpr std::uint32_t actorSetMotionSlot = 0x26;
inline constexpr std::uint32_t actorMoveSlot = 0x14;
inline constexpr std::uint32_t actorFallDamageSlot = 0xAD;
inline constexpr std::uint32_t mobKnockbackSlot = 0x105;
inline constexpr std::uint32_t webBlockVtable = 0x0526BAC4;
inline constexpr std::uint32_t webEntityInsideSlot = 0x6A;
inline constexpr std::uint32_t directPlayerMovementProxyVtable = 0x05074E8C;
inline constexpr std::uint32_t clientPlayerMovementProxyVtable = 0x05075618;
inline constexpr std::uint32_t movementProxyActorOffset = 0x8;
inline constexpr std::uint32_t movementProxyStateSlot = 0x48;
inline constexpr std::uint32_t movementProxyAsPlayerSlot = 0x5B;
inline constexpr std::uint32_t movementProxyStepSlot = 0x30;
inline constexpr std::uint32_t actorStepHeightOffset = 0x1AC;
inline constexpr std::uint32_t actorStepOverrideOffset = 0x1B0;
inline constexpr std::uint32_t moveDeltaFrameOffset = 0x100;
inline constexpr std::uint32_t stepProbeReturn = 0x022053C1;
inline constexpr std::uint32_t stepTestReturn = 0x02205AD6;
inline constexpr std::uint32_t stepFirstReturn = 0x02205B75;
inline constexpr std::uint32_t stepSecondReturn = 0x02205C89;
inline constexpr std::uint32_t actorGroundSlot = 0xEF;
inline constexpr std::uint32_t actorOnGroundOffset = 0x15C;
inline constexpr std::uint32_t actorFallDistanceOffset = 0x158;
inline constexpr std::uint32_t actorWaterSlot = 0x41;
inline constexpr std::uint32_t actorLavaSlot = 0x45;
inline constexpr std::uint32_t actorAliveSlot = 0x5F;
inline constexpr std::uint32_t playerImmobileSlot = 0x56;
inline constexpr std::uint32_t playerSleepingSlot = 0x5A;
inline constexpr std::uint32_t actorSetSneakingSlot = 0x5C;
inline constexpr std::uint32_t mobSetSprintingSlot = 0x109;
inline constexpr std::uint32_t mobJumpPowerSlot = 0x111;
inline constexpr std::uint32_t playerItemUseSlot = 0x121;
inline constexpr std::uint32_t playerItemUseOffset = 0x1550;
inline constexpr std::uint32_t mobLadderSlot = 0x151;
inline constexpr std::uint32_t playerGroundJumpSlot = 0x156;
inline constexpr std::uint32_t directMobMovementProxyVtable = 0x051C3E30;
inline constexpr std::uint32_t proxyJumpPowerSlot = 0x82;
inline constexpr std::uint32_t craftingControllerVtable = 0x04FB2DBC;
inline constexpr std::uint32_t chestControllerVtable = 0x052F7E28;
inline constexpr std::uint32_t chestManagerVtable = 0x0532B63C;
inline constexpr std::uint32_t levelContainerModelVtable = 0x051E8DA0;
inline constexpr std::uint32_t chestStackSlot = 0x33;
inline constexpr std::uint32_t chestManagerStackSlot = 0x2;
inline constexpr std::uint32_t levelContainerStackSlot = 0xA;
inline constexpr std::uint32_t chestCanInteractSlot = 0x24;
inline constexpr std::uint32_t chestLeaveSlot = 0xD;
inline constexpr std::uint32_t chestLeaveRequestedOffset = 0x5B8;
inline constexpr std::uint32_t chestManagerOffset = 0x88C;
inline constexpr std::uint32_t chestAccessOwnerOffset = 0x898;
inline constexpr std::uint32_t regionHeightOffset = 0x1C;
inline constexpr std::uint32_t blockLegacyVtable = 0x05230BEC;
inline constexpr std::uint32_t airBlockVtable = 0x0522CF34;
inline constexpr std::uint32_t bedrockBlockVtable = 0x0522F354;
inline constexpr std::uint32_t blockMayReplaceSlot = 0x6E;
inline constexpr std::uint32_t blockMaterialOffset = 0xA0;
inline constexpr std::uint32_t blockHardnessOffset = 0xC0;
inline constexpr std::uint32_t materialLiquidOffset = 0x8;
inline constexpr std::uint32_t materialBlocksMotionOffset = 0x10;
inline constexpr std::uint32_t inventoryVtable = 0x051D4204;
inline constexpr std::uint32_t backingInventoryOffset = 0xA4;
inline constexpr std::uint32_t selectedSlotOffset = 0x8;
inline constexpr std::uint32_t inventoryItemSlot = 0x5;
inline constexpr std::uint32_t inventorySetSlot = 0xA;
inline constexpr std::uint32_t inventorySizeSlot = 0xE;
inline constexpr std::uint32_t inventorySyncSlot = 0x146;
inline constexpr std::uint32_t commandPermissionSlot = 0xBE;
inline constexpr std::uint32_t permissionHandlerOffset = 0x980;
inline constexpr std::uint32_t actorLevelOffset = 0x2E0;
inline constexpr std::uint32_t actorBoundsOffset = 0x3C8;
inline constexpr std::uint32_t actorBoundsSlot = 0x1D;
inline constexpr std::uint32_t actorInvisibleSlot = 0x35;
inline constexpr std::uint32_t actorNameSlot = 0x39;
inline constexpr std::uint32_t remotePlayerVtable = 0x05078AF4;
inline constexpr std::uint32_t itemFullNameOffset = 0x74;
inline constexpr std::uint32_t rendererViewMatrixOffset = 0x1334;
inline constexpr std::uint32_t rendererProjectionMatrixOffset = 0x1374;
inline constexpr std::uint32_t serverLevelStorageSlot = 0x1C;
inline constexpr std::uint32_t serverLevelStorageOffset = 0x21E8;
inline constexpr std::uint32_t dbStorageVtable = 0x05294970;
inline constexpr std::uint32_t dbStorageSnapshotSlot = 0x15;
inline constexpr std::uint32_t dbStoragePathOffset = 0x70;
inline constexpr std::uint32_t compoundTagVtable = 0x0510D1F8;
inline constexpr std::uint32_t stringByteInputVtable = 0x0510E3D8;
inline constexpr std::uint32_t stringByteOutputVtable = 0x0510E39C;
inline constexpr std::uint32_t tagWriteSlot = 0x2;
inline constexpr std::uint32_t tagLoadSlot = 0x3;
inline constexpr std::uint32_t stringByteRawSlot = 0x9;
inline constexpr std::uint32_t nativeEmptyStack = 0x067FC020;
inline constexpr std::uint32_t itemStackSize = 0x90;
inline constexpr std::uint32_t stackTagOffset = 0xC;
inline constexpr std::uint32_t stackDamageOffset = 0x14;
inline constexpr std::uint32_t stackCountOffset = 0x18;
inline constexpr std::uint32_t actorVtable = 0x05174D58;
inline constexpr std::uint32_t actorSaveSlot = 0x9B;
inline constexpr std::uint32_t actorTypeSlot = 0x9F;
inline constexpr std::uint32_t hitActorOffset = 0x38;
inline constexpr std::uint32_t actorArmorOffset = 0x4E8;
inline constexpr std::uint32_t actorHandsOffset = 0x4EC;
inline constexpr std::uint32_t armorGetSlot = 0x90;
inline constexpr std::uint32_t armorSetSlot = 0x8F;
inline constexpr std::uint32_t offhandSetSlot = 0x98;
inline constexpr std::uint32_t armorItemVtable = 0x051FDEA4;
inline constexpr std::uint32_t armorSlotOffset = 0x1A8;
inline constexpr std::uint32_t armorDefenseOffset = 0x1AC;
inline constexpr std::uint32_t totemRegistryOffset = 0x067FC684;
inline constexpr std::uint32_t chestBlockVtable = 0x0523B704;
inline constexpr std::uint32_t mobVtable = 0x051C308C;
inline constexpr std::uint32_t attackAnimationSlot = 0x120;
inline constexpr std::uint32_t paintingRendererVtable = 0x05080698;
inline constexpr std::uint32_t paintingVtable = 0x051D2D80;
inline constexpr std::uint32_t paintingRenderSlot = 0x2;
inline constexpr std::uint32_t flyingItemRendererVtable = 0x04F90054;
inline constexpr std::uint32_t flyingItemRenderSlot = 0xF;
inline constexpr std::uint32_t flyingItemRendererFrameOffset = 0x2B0;

inline constexpr std::uint32_t gameFrameVtable = 0x04F800FC;
inline constexpr std::uint32_t gameFrameReceiverOffset = 0x8;
inline constexpr std::uint32_t gameFrameSlot = 0xB;
inline constexpr std::uint32_t primaryClientReceiverOffset = 0x10;
inline constexpr std::uint32_t clientSimulationTimerOffset = 0x238;
inline constexpr std::uint32_t serverSimulationTimerOffset = 0x60;
inline constexpr std::uint32_t minecraftTimerOffset = 0x70;
inline constexpr std::uint32_t timerRateOffset = 0x0;
inline constexpr std::uint32_t timerCallerEsiOffset = 0x18;
inline constexpr std::uint32_t clientSimulationTimerReturn = 0x004BFC99;
inline constexpr std::uint32_t serverSimulationTimerReturn = 0x020DBE92;
inline constexpr std::uint32_t overworldTimeSlot = 0x35;

}  // namespace Horion::McChinaDev::Profile
