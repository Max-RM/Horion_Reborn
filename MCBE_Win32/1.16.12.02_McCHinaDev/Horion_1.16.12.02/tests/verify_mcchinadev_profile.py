"""Check the McChinaDev desktop x86 bindings on the supplied EXE without running it."""

import argparse
import hashlib
import mmap
from pathlib import Path
import re
import struct
from profile_signatures import signature_hits


def verify(data):
    source = (Path(__file__).resolve().parents[1] / "Horion/McChinaDev/GameProfile.h").read_text(encoding="utf-8")
    profile = {name: int(value, 16) for name, value in re.findall(r"\b(\w+) = (0x[0-9A-Fa-f]+);", source)}

    def check(ok, error):
        if not ok:
            raise ValueError(error)

    def u32(offset):
        return struct.unpack_from("<I", data, offset)[0]

    pe = u32(0x3C)
    option = pe + 24
    check(data[:2] == b"MZ" and data[pe:pe + 4] == b"PE\0\0" and
          struct.unpack_from("<H", data, pe + 4)[0] == 0x14C and
          struct.unpack_from("<H", data, option)[0] == 0x10B, "expected a PE32 x86 executable")
    for key, offset in (("timestamp", pe + 8), ("entryPoint", option + 16), ("preferredBase", option + 28),
                        ("imageSize", option + 56), ("headerSize", option + 60)):
        check(u32(offset) == profile[key], f"PE {key} differs from the McChinaDev profile")

    known_hashes = {
        "b69a4cfeda3ec7756f25b295db5e34e8d620fc294f931cb14b5e2ecd920c85cb": "stock",
        "b7968a917aceec8c70d4f5539fc5f444c269980db693cbece46fee97d6e45b6c": "EPPL performance patch only",
        "309fb635ff083c9e671bb1121d14f5778c29624e2b0516d821212e7703ad8ae5": "!Mods patches",
    }
    image_variant = known_hashes.get(hashlib.sha256(data).hexdigest())
    check(image_variant is not None, "SHA-256 differs from the verified McChinaDev EXE variants")
    print(f"McChinaDev image: {image_variant}")

    count = struct.unpack_from("<H", data, pe + 6)[0]
    section_table = option + struct.unpack_from("<H", data, pe + 20)[0]
    ranges = []
    for i in range(count):
        section = section_table + i * 40
        size, va, raw_size, raw = struct.unpack_from("<IIII", data, section + 8)
        ranges.append((va, raw, raw_size))
        if i == 0:
            check(data[section:section + 8] == b".text\0\0\0" and va == profile["textRva"] and
                  size == profile["textSize"] and raw_size == profile["textRawSize"] and
                  u32(section + 36) & 0x20000000, "unexpected executable .text layout")
            text_start, text_end = raw, raw + raw_size

    def read(rva, size):
        for start, raw, end in ranges:
            if start <= rva and rva + size <= start + end:
                offset = raw + rva - start
                return data[offset:offset + size]
        raise ValueError(f"RVA outside the file: {rva:#x}")

    def ptr(rva):
        return struct.unpack("<I", read(rva, 4))[0] - profile["preferredBase"]

    def branch(rva, opcode):
        op, distance = struct.unpack("<Bi", read(rva, 5))
        check(op == opcode, f"unexpected opcode at {rva:#x}")
        return rva + 5 + distance

    def native_call(rva):
        return branch(branch(rva, 0xE8), 0xE9)

    def virtual_method(table, slot):
        return branch(ptr(table + 4 * slot), 0xE9)

    manager_variants = {
        "piston limit": (("modPistonCheck", "modPistonPlanCheck"), ("modExternalPiston", "modExternalPistonPlan")),
        "piston optimization": (("modMovingOffsetCall", "modMovingRenderAux", "modMovingRenderFinish"),
                                ("modExternalMovingOffset", "modExternalMovingUpdates", "modExternalMovingFinish")),
        "Nether height": (("modNetherHeight",), ("modExternalNether",)),
        "/fill": (("modFillCheck",), ("modExternalFill",)),
        "/tickingarea": (("modTickingCaps",), ("modExternalTicking",)),
    }
    variant_signatures = {signature for versions in manager_variants.values() for names in versions for signature in names}
    entries = {}
    parsed = 0
    for name, address, literals in re.findall(r'Signature (\w+)\{(0x[0-9A-F]+),\s*((?:"[0-9A-F? ]+"\s*)+)\};', source):
        parsed += 1
        rva = int(address, 16)
        tokens = "".join(re.findall(r'"([^"]+)"', literals)).split()
        offset = text_start + rva - profile["textRva"]
        hits = list(signature_hits(data, tokens, text_start, text_end))
        if name in variant_signatures and not hits:
            continue
        check(hits == [offset], f"{name}: no unique signature at {rva:#x}")
        entries[name] = rva
        print(f"{name}: {rva:#010x} (unique)")
    check(parsed == len(re.findall(r"constexpr Signature \w+\{", source)), "could not read all native signatures")

    def check_primary_vtable(table, typ):
        locator = ptr(table - 4)
        name = b".?AV" + typ + b"@@\0"
        check(read(ptr(locator + 12) + 8, len(name)) == name and read(locator + 4, 4) == bytes(4),
              f"{typ.decode()}: unexpected primary vtable at {table:#x}")

    for table, typ in (("chatControllerVtable", b"ChatScreenController"),
                       ("screenModelVtable", b"ClientInstanceScreenModel"),
                       ("clientInstanceVtable", b"ClientInstance"), ("guiDataVtable", b"GuiData"),
                       ("minecraftGameVtable", b"MinecraftGame"), ("serverInstanceVtable", b"ServerInstance"),
                       ("localPlayerVtable", b"LocalPlayer")):
        check_primary_vtable(profile[table], typ)

    check(ptr(0x671912) == 0x04FAB4BC and ptr(0x04FAB4BC + 8) == 0x0066C620 and
          read(0x0066C628, 3) == b"\x8B\x4F\x04" and
          branch(branch(0x0066C62B, 0xE8), 0xE9) == entries["submitChat"] and
          read(0x00672AB9, 1) == b"\xC3" and
          branch(branch(0x006729B6, 0xE8), 0xE9) == 0x00ACC410 and
          branch(branch(0x00672A0A, 0xE8), 0xE9) == 0x00B454C0 and
          branch(branch(0x00672958, 0xE8), 0xE9) == 0x00AC8BC0 and
          branch(branch(0x006729A2, 0xE8), 0xE9) == 0x00B2E6E0,
          "the button.send callback no longer leads to the common submit and its chat and slash-command routes")
    check(read(0x00672725, 6) == b"\x8D\xBE" + struct.pack("<I", profile["chatControllerTextOffset"]) and
          read(0x00672A59, 10) == b"\xC7\x47\x10\x00\x00\x00\x00\xC6\x00\x00" and
          read(0x0067293A, 6) == b"\x8B\x8E" + struct.pack("<I", profile["chatControllerModelOffset"]),
          "unexpected chat text object, input clearing or screen model field")
    check(read(0x00ACC440, 3) == b"\x8B\x4E" + bytes([profile["screenModelClientOffset"]]) and
          ptr(profile["clientInstanceVtable"] + 4 * profile["clientGuiSlot"]) == profile["clientGuiThunk"] and
          branch(profile["clientGuiThunk"], 0xE9) == entries["getGuiData"] and
          read(entries["getGuiData"], 7) == b"\x8B\x81" + struct.pack("<I", profile["clientGuiOffset"]) + b"\xC3",
          "unexpected screen model client or ClientInstance GuiData layout")
    check(branch(branch(0x00ACC790, 0xE8), 0xE9) == entries["displayMessage"] and
          read(0x00ACC785, 1) == b"\x68" and read(ptr(0x00ACC786), 24) == bytes(20) + b"\x0F\x00\x00\x00" and
          read(0x00ACC7EC, 3) == b"\xC2\x04\x00" and read(0x005CA4BA, 3) == b"\xC2\x08\x00",
          "unexpected chat send or display arguments and stack cleanup")
    check(branch(branch(0x006718F3, 0xE8), 0xE9) == entries["assignString"] and
          branch(branch(0x00672A72, 0xE8), 0xE9) == entries["destroyString"],
          "unexpected native string assignment or destruction call")
    print("Verified button.send, common chat submit before routing, GuiData, and the string ABI.")

    primary = ptr(profile["minecraftGameVtable"] - 4)
    secondary = ptr(profile["minecraftGameInterfaceVtable"] - 4)
    interface = profile["minecraftGameInterfaceOffset"]
    check(ptr(primary + 12) == ptr(secondary + 12) and
          read(secondary + 4, 4) == struct.pack("<I", interface),
          "unexpected MinecraftGame interface subobject")
    check(read(entries["clientFactoryInterface"] + 6, 3) == b"\x83\xC2" + bytes([interface]) and
          branch(branch(0x004576A4, 0xE8), 0xE9) == 0x003F13B0 and
          ptr(entries["clientGameStore"] + 2) == profile["clientInstanceVtable"] and
          read(0x003F145A, 3) == b"\x89\x47" + bytes([profile["clientGameOffset"]]),
          "unexpected desktop client factory or MinecraftGame field")
    check(branch(branch(entries["integratedServerStore"], 0xE8), 0xE9) == 0x020D7790 and
          ptr(0x020D77F1) == profile["serverInstanceVtable"] and
          read(0x004990F7, 6) == b"\x8D\x86" + struct.pack("<I", profile["localServerOffset"]) and
          read(0x0049910C, 2) == b"\x89\x08", "unexpected integrated ServerInstance constructor or owner field")
    for table, slot, thunk, getter, offset, opcode in (
        ("clientInstanceVtable", "clientPlayerSlot", "clientPlayerThunk", "getLocalPlayer", "clientPlayerOffset", 0x8B),
        ("localPlayerVtable", "actorPositionSlot", "actorPositionThunk", "getActorPosition", "actorPositionOffset", 0x8D),
    ):
        value = profile[thunk]
        check(ptr(profile[table] + 4 * profile[slot]) == value and branch(value, 0xE9) == entries[getter] and
              read(entries[getter], 7) == bytes([opcode, 0x81]) + struct.pack("<I", profile[offset]) + b"\xC3",
              f"unexpected {getter} slot, thunk or object field")
    for axis in range(3):
        check(read(entries["actorPositionStore"] + 9 * axis, 6) ==
              b"\x89\x86" + struct.pack("<I", profile["actorPositionOffset"] + 4 * axis),
              "unexpected current actor position vector")
    print("Verified the integrated local-world chain and the current actor position vector.")

    context, scene, hud, stack = (profile[key] for key in
                                  ("uiContextVtable", "uiSceneVtable", "hudControllerVtable", "sceneStackVtable"))
    for table, typ in ((context, b"MinecraftUIRenderContext"), (scene, b"UIScene"),
                       (hud, b"HudScreenController"), (stack, b"SceneStack")):
        check_primary_vtable(table, typ)

    render = entries["renderScreenView"]
    context_constructor = 0x012F4F80
    check(virtual_method(scene, 0x1B) == 0x00C62740 and virtual_method(scene, 0x1D) == 0x00C62BA0 and
          native_call(0x00C62808) == context_constructor and native_call(0x00C62BF3) == context_constructor and
          native_call(0x00C6281B) == 0x00C5C3D0 and native_call(0x00C5C3D8) == render and
          native_call(0x00C62C09) == render and read(0x00C5DF9E, 3) == b"\xC2\x04\x00",
          "unexpected UIScene render paths or ScreenView render ABI")
    check(read(0x012F4FB3, 5) == b"\x89\x41" + bytes((profile["uiContextScreenOffset"],)) + b"\xC7\x01" and
          ptr(0x012F4FB8) == context and read(0x012F4FBC, 3) == b"\x89\x79" + bytes((profile["uiContextClientOffset"],)) and
          read(0x012F50DD, 9) == b"\x8B\x45\x10\x89\x81" + struct.pack("<I", profile["uiContextSceneOffset"]),
          "unexpected MinecraftUIRenderContext client, screen context or owning scene")
    scene_view = b"\x8B\x4F" + bytes((profile["uiSceneViewOffset"],))
    check(read(0x00C6280D, 3) == read(0x00C62BF8, 3) == scene_view and
          read(0x00C5DB87, 3) == b"\x8B\x48" + bytes((profile["uiViewControllerOffset"],)) and
          ptr(0x00757332) == hud, "unexpected UIScene view or HUD controller layout")

    for slot, method, epilogue, stack_bytes in (
        ("measureTextSlot", "measureUiText", 0x012F974D, 0x10),
        ("drawTextSlot", "drawUiText", 0x012F751A, 0x1C),
        ("flushTextSlot", "flushUiText", 0x012F9714, 0x4),
        ("fillRectangleSlot", "fillUiRectangle", 0x012F831A, 0xC),
    ):
        check(virtual_method(context, profile[slot]) == entries[method] and read(epilogue, 3) == bytes((0xC2, stack_bytes, 0)),
              f"unexpected UI slot or x86 stack cleanup for {method}")
    check(read(0x012F9749, 3) == b"\xFF\x50\x20" and
          read(0x012F74AE, 3) == b"\x8D\x4E" + bytes((profile["uiContextFontHandleOffset"],)) and
          native_call(0x012F74B1) == entries["getFont"] and
          read(0x005BC65E, 5) == b"\x8B\x46" + bytes((profile["fontHandleDefaultFontOffset"],)) + b"\x5E\xC3",
          "unexpected FontHandle or font measurement dispatch")
    check(native_call(0x012F7508) == 0x012F4CA0 and native_call(0x012F4CFA) == native_call(0x006728AC),
          "unexpected game-owned copy of queued text")
    check(native_call(0x00403AA8) == entries["guiViewportStore"] and
          read(0x005CD449, 4) == b"\x0F\x11\x41" + bytes((profile["guiRawSizeOffset"],)) and
          read(0x005CD452, 5) == b"\x66\x0F\xD6\x41" + bytes((profile["guiScaledSizeOffset"],)),
          "unexpected raw or scaled GuiData viewport storage")
    begin, end = (bytes((profile[key],)) for key in ("sceneStackBeginOffset", "sceneStackEndOffset"))
    check(virtual_method(stack, profile["sceneStackTopSlot"]) == entries["sceneStackTop"] and
          read(entries["sceneStackTop"], 18) == b"\x8B\x41" + begin + b"\x3B\x41" + end +
          b"\x75\x03\x33\xC0\xC3\x8B\x41" + end + b"\x8B\x40\xF8\xC3",
          "unexpected SceneStack top getter or shared entry stride")

    client = profile["clientInstanceVtable"]
    check(virtual_method(client, profile["clientUpdateSlot"]) == entries["updateClient"] and
          read(0x004060A4, 3) == b"\xC2\x04\x00",
          "unexpected ClientInstance update slot or frame argument")
    game = profile["minecraftGameInterfaceVtable"]
    check(virtual_method(client, profile["clientTopSceneSlot"]) == entries["clientTopScene"] and
          virtual_method(client, profile["clientSceneStackSlot"]) == entries["clientSceneStack"] and
          virtual_method(client, profile["clientMainSceneStackSlot"]) == entries["clientMainSceneStack"] and
          read(entries["clientSceneStack"], 7) == b"\x8B\x81" + struct.pack("<I", profile["clientSceneStackOffset"]) + b"\xC3" and
          virtual_method(game, 0x7E) == 0x004A6190 and
          read(entries["mainSceneStackLoad"], 8) == b"\x8B\x86" + struct.pack("<I", profile["gameMainSceneStackOffset"]) + b"\x5E\xC3" and
          native_call(0x0040868D) == 0x00C0D6F0 and read(0x00C0D6F0, 6) == b"\x8B\x41" + begin + b"\x3B\x41" + end and
          branch(branch(0x004086A3, 0xE9), 0xE9) == branch(branch(0x004086B1, 0xE9), 0xE9) == entries["sceneStackTop"],
          "unexpected client-first scene stack selection")
    for method, dispatch, game_slot, game_body in (
        ("isMouseGrabbed", 0x004073B6, 0x66, entries["mouseGrabState"]),
        ("grabMouse", 0x00408E47, 0x8C, 0x004A8C30),
        ("releaseMouse", 0x00410507, 0x8D, 0x004B5AF0),
    ):
        check(virtual_method(client, profile[method + "Slot"]) == entries[method] and virtual_method(game, game_slot) == game_body and
              read(dispatch + 2, 4) == struct.pack("<I", 4 * game_slot), f"unexpected desktop {method} dispatch")
    check(read(0x004A62F0, 7) == b"\x8A\x81\x68\x01\x00\x00\xC3" and
          read(0x004A8C7E, 7) == b"\xC6\x86\x68\x01\x00\x00\x01" and
          read(0x004B5B49, 7) == b"\xC6\x86\x68\x01\x00\x00\x00", "unexpected native mouse capture state")

    mouse_feed, primary_mouse = 0x03D98A60, 0x0613FAC8
    check(native_call(0x015409B6) == 0x03D989D0 and native_call(0x0154060C) == 0x03D98A00 and
          read(0x03D989DC, 1) == read(0x03D98A08, 1) == b"\xB9" and
          ptr(0x03D989DD) == ptr(0x03D98A09) == primary_mouse and
          native_call(0x03D989EA) == native_call(0x03D98A1C) == mouse_feed and
          read(0x03D98B71, 3) == b"\xC2\x1C\x00", "unexpected window-to-MouseDevice paths or mouse feed ABI")
    check(branch(ptr(entries["windowProcRegistration"] + 6), 0xE9) == entries["windowProc"] and
          read(0x0154129B, 3) == b"\xC2\x10\x00" and native_call(0x01541295) == 0x0153F9C0 and
          read(0x01540B75, 3) == b"\xC2\x14\x00" and
          read(0x01540291, 11) == b"\x8B\x4E\x40\xFF\x75\xE8\x8B\x01\xFF\x50\x04" and
          read(0x015402B7, 11) == b"\x8B\x4E\x40\xFF\x75\xE8\x8B\x01\xFF\x50\x08",
          "unexpected MainWindow key-down/up dispatch")
    check(native_call(0x01540B2F) == native_call(0x01540B38) == 0x01541620 and
          read(0x01541632, 7) == b"\x8A\x5D\x08\x56\x8B\x75\x0C" and
          read(0x0154166C, 1) == read(0x0154168B, 1) == b"\xC3" and
          read(0x01540B3D, 3) == b"\x83\xC4\x10", "unexpected app-command keyboard helper or its cdecl ABI")
    check(virtual_method(profile["localPlayerVtable"], profile["actorRotationSlot"]) == entries["setActorRotation"] and
          read(0x0222EDCA, 4) == b"\xF3\x0F\x10\x40" and read(0x0222EDCE, 1) == b"\x04" and
          read(0x0222EDD4, 8) == b"\xF3\x0F\x11\x86" + struct.pack("<I", profile["actorYawOffset"]),
          "unexpected yaw storage for Compass")
    print("Verified offline ClickGUI render, viewport, client update and desktop input paths.")

    for table, typ in (("minecraftVtable", b"Minecraft"), ("levelRendererVtable", b"LevelRenderer"),
                       ("playerRendererVtable", b"LevelRendererPlayer"), ("overworldDimensionVtable", b"OverworldDimension"),
                       ("baseLightDataVtable", b"BaseLightData"), ("baseLightBuilderVtable", b"BaseLightTextureImageBuilder"),
                       ("overworldLightBuilderVtable", b"OverworldLightTextureImageBuilder"),
                       ("endLightBuilderVtable", b"TheEndLightTextureImageBuilder"),
                       ("netherLightBuilderVtable", b"NetherLightTextureImageBuilder")):
        check_primary_vtable(profile[table], typ)
    level_getter = entries["getClientLevel"]
    check(virtual_method(client, profile["clientLevelSlot"]) == level_getter and
          read(level_getter, 3) == b"\x8B\x49" + bytes((profile["clientMinecraftOffset"],)) and
          branch(branch(level_getter + 3, 0xE9), 0xE9) == entries["getMinecraftLevel"] and
          read(entries["getMinecraftLevel"], 14) == bytes.fromhex("8B 41 6C 85 C0 74 04 8B 40 04 C3 33 C0 C3"),
          "unexpected client Minecraft or level handle")

    for table, method in (("baseLightBuilderVtable", "buildBaseLightData"), ("overworldLightBuilderVtable", "buildBaseLightData"),
                          ("endLightBuilderVtable", "buildBaseLightData"), ("netherLightBuilderVtable", "buildNetherLightData")):
        check(virtual_method(profile[table], profile["lightBuilderSlot"]) == entries[method], f"unexpected {table} slot for {method}")
    light_constructor = entries["baseLightDataConstructor"]
    gamma, skylight = (bytes((profile[key],)) for key in ("lightGammaOffset", "lightSkylightOffset"))
    check(ptr(light_constructor + 2) == profile["baseLightDataVtable"] and
          native_call(0x012BE8D1) == native_call(0x035B615E) == light_constructor,
          "unexpected temporary BaseLightData constructor")
    for store, epilogue in (("baseLightGammaStore", 0x012BEA9A), ("netherLightGammaStore", 0x035B62D9)):
        check(native_call(entries[store] + 2) == 0x00F108C0 and
              read(entries[store] + 17, 5) == b"\xF3\x0F\x11\x40" + gamma and
              read(epilogue, 3) == b"\xC2\x0C\x00", f"unexpected gamma field or builder ABI in {store}")
    check(read(0x012BE92E, 3) == b"\x8B\x48" + bytes((profile["lightBuilderDimensionOffset"],)) and
          native_call(0x012BE931) == 0x02D39950 and read(0x012BE940, 5) == b"\xF3\x0F\x11\x40" + skylight and
          read(0x012BE0BA, 10) == b"\xF3\x0F\x10\x41" + skylight + b"\xF3\x0F\x5C\x42" + skylight and
          read(0x012BE0D4, 9) == b"\xF3\x0F\x10\x41" + gamma + b"\x0F\x2E\x42" + gamma,
          "unexpected lightmap skylight storage or refresh comparison")
    print("FullBright and NightMode: verified temporary lightmap setters and native refresh conditions.")

    renderer_offset = struct.pack("<I", profile["playerRendererOffset"])
    client_offset = struct.pack("<I", profile["rendererClientOffset"])
    check(virtual_method(client, profile["clientRendererSlot"]) == entries["getClientRenderer"] and
          read(entries["getClientRenderer"], 4) == b"\x8B\x41" + bytes((profile["clientRendererOffset"],)) + b"\xC3" and
          read(entries["getPlayerRenderer"], 7) == b"\x8D\x81" + renderer_offset + b"\xC3" and
          read(0x01256A1E, 6) == b"\x8D\x96" + renderer_offset and native_call(0x01256A76) == 0x01284750 and
          ptr(0x012847AB) == profile["playerRendererVtable"] and read(0x01284F0C, 6) == b"\x89\x83" + client_offset,
          "unexpected embedded LevelRendererPlayer or its ClientInstance field")
    dimension_offset = bytes((profile["dimensionLevelOffset"],))
    fog_slot = profile["overworldFogSlot"]
    check(read(0x02D313B0, 6) == b"\x8B\x45\x08\x89\x46" + dimension_offset and
          read(entries["dimensionLevelLoad"] + 8, 3) == b"\x8B\x4F" + dimension_offset and
          native_call(0x01296FCD) == entries["setupCameraFog"] and read(0x0127E004, 3) == b"\xC2\x08\x00" and
          read(entries["cameraFogColorCall"], 6) == b"\x8B\x8E" + struct.pack("<I", profile["rendererDimensionOffset"]) and
          read(profile["fogColorReturn"] - 9, 9) == b"\x8B\x80" + struct.pack("<I", fog_slot * 4) + b"\x52\xFF\xD0" and
          virtual_method(profile["overworldDimensionVtable"], fog_slot) == entries["overworldFogColor"] and
          read(0x0396BA2C, 3) == b"\xC2\x0C\x00", "unexpected Overworld dimension owner, camera fog call or ABI")
    print("NightMode and RainbowSky: verified the local camera's Overworld fog dispatch.")

    world_return = profile["worldFovReturn"]
    check(native_call(0x003665C4) == native_call(0x00A847F1) == entries["getPlayerRenderer"] and
          native_call(world_return - 5) == native_call(0x00A84805) == entries["rendererGetFov"] and
          read(0x003665CE, 2) == b"\x6A\x01" and read(0x00A847FB, 2) == b"\x6A\x00" and
          read(0x0128D750, 4) == b"\x80\x7D\x0C\x00" and read(0x0128D930, 3) == b"\xC2\x08\x00" and
          read(world_return, 2) == b"\xD8\x0D" and read(0x00A84820, 2) == b"\xD8\x0D" and
          ptr(world_return + 2) == ptr(0x00A84822) and
          abs(struct.unpack("<f", read(ptr(world_return + 2), 4))[0] - 0.0174532925) < 1e-8,
          "unexpected separate world/hand FOV calls, x87 return or radians constant")
    print("Zoom: verified the separate world and hand call sites of the desktop x87 FOV getter.")

    for table, typ in (("levelVtable", b"Level"), ("clientLevelVtable", b"MultiPlayerLevel"),
                       ("regionVtable", b"BlockSource"), ("blockVtable", b"Block"),
                       ("commandBlockVtable", b"CommandBlock"), ("structureBlockVtable", b"StructureBlock"),
                       ("inventoryProxyVtable", b"PlayerInventory"), ("itemStackVtable", b"ItemStack"),
                       ("blockItemVtable", b"BlockItem")):
        check_primary_vtable(profile[table], typ)
    hit = entries["getSolidHit"]
    hit_type, hit_face, hit_block = (profile[key] for key in ("hitTypeOffset", "hitFaceOffset", "hitBlockOffset"))
    check(read(hit, 7) == b"\x8D\x81" + struct.pack("<I", profile["levelSolidHitOffset"]) + b"\xC3" and
          native_call(0x00A82190) == native_call(0x00A83217) == hit and native_call(0x00A82197) == 0x00A80530 and
          read(0x00A8321C, 7) == bytes((0xC7, 0x40, hit_type, 3, 0, 0, 0)) and
          read(0x00A80558, 13) == bytes((0x8B, 0x42, hit_type, 0x89, 0x41, hit_type,
                                        0x0F, 0xB6, 0x42, hit_face, 0x88, 0x41, hit_face)) and
          read(0x00A80565, 18) == b"".join(bytes((0x8B, 0x42, axis, 0x89, 0x41, axis))
                                            for axis in range(hit_block, hit_block + 12, 4)) and
          read(0x00A805CB, 3) == b"\xC2\x04\x00", "unexpected solid HitResult write, miss or block layout")
    player = profile["localPlayerVtable"]
    check(virtual_method(player, profile["localPlayerTickSlot"]) == entries["localPlayerTick"] and
          read(0x00FA30FA, 1) == b"\xC3" and
          read(entries["localPlayerClientStore"], 6) == b"\x89\x87" + struct.pack("<I", profile["localPlayerClientOffset"]) and
          read(0x02218DBF, 8) == b"\x8B\x86" + struct.pack("<I", profile["actorRegionOffset"]) + b"\x5E\xC3" and
          read(0x02CBF981, 5) == b"\x8B\x46" + bytes((profile["regionDimensionOffset"],)) + b"\x5E\xC3" and
          read(entries["getDimensionId"] + 6, 12) == b"\x8B\x89" + struct.pack("<I", profile["dimensionIdOffset"]) + b"\x89\x08\x5D\xC2\x04\x00",
          "unexpected desktop player tick, region or dimension fields")
    check(virtual_method(profile["regionVtable"], profile["getBlockSlot"]) == entries["getRegionBlock"] and
          read(0x02CBF1DC, 3) == read(0x02CBF1E9, 3) == b"\xC2\x04\x00" and
          virtual_method(profile["blockVtable"], profile["blockLegacySlot"]) == entries["useBlockLegacy"] and
          read(entries["useBlockLegacy"], 5) == bytes((0x8B, 0x41, profile["blockLegacyOffset"], 0x8B, 0x08)),
          "unexpected BlockSource lookup or BlockLegacy holder")
    check(native_call(0x00757321) == 0x0067E820 and
          read(entries["hudModelStore"] + 3, 6) == b"\x89\x86" + struct.pack("<I", profile["hudModelOffset"]) and
          native_call(0x00672958) == entries["executeWorldCommand"] and
          read(0x00AC8BED, 5) == b"\x8B\x4E" + bytes((profile["screenModelClientOffset"],)) + b"\x32\xDB" and
          read(0x00AC8F03, 2) == b"\xB3\x04" and read(0x00AC8F8C, 2) == b"\x8A\xC3" and
          read(0x00AC8FA9, 3) == b"\xC2\x04\x00", "unexpected HUD model or native slash command ABI")
    print("Construction: verified local tick and ownership, native block hit and HUD command submission.")

    selected = entries["playerSelectedItem"]
    check(read(selected, 6) == b"\x8B\x89" + struct.pack("<I", profile["playerInventoryOffset"]) and
          branch(branch(selected + 6, 0xE9), 0xE9) == entries["inventorySelectedItem"] and
          read(0x026EE031, 9) == b"\xFF\x72\x08\x8B\x01\xFF\x50\x14\xC3" and
          virtual_method(0x051D4204, 5) == 0x027CC490 and read(0x027CC4C7, 3) == b"\xC2\x04\x00" and
          read(0x028C3439, 3) == b"\x8B\x46" + bytes((profile["stackItemOffset"],)) and
          read(0x028C3490, 8) == b"\x32\xC0\x5E\xC3\xB0\x01\x5E\xC3",
          "unexpected selected inventory slot or ItemStack holder ABI")
    axe = entries["woodenAxeRegistration"]
    check(read(ptr(axe + 3), 11) == b"wooden_axe\0" and
          read(0x029031B8, 7) == b"\xC7\x45\xDC" + struct.pack("<I", profile["woodenAxeId"]) and
          read(entries["getItemId"], 5) == b"\x66\x8B\x41" + bytes((profile["itemIdOffset"],)) + b"\xC3" and
          virtual_method(profile["blockItemVtable"], profile["blockItemPropertySlot"]) == entries["itemBlockHolderLoad"] and
          read(entries["itemBlockHolderLoad"] + 5, 6) == b"\x8B\x82" + struct.pack("<I", profile["itemBlockHolderOffset"]) and
          read(0x02ABBEC7, 3) == b"\x8D\x7E" + bytes((profile["blockLegacyNameOffset"],)) and
          read(0x02ABBED5, 3) == b"\x8D\x46" + bytes((profile["blockLegacyNamespaceOffset"],)) and
          branch(0x02ABBEE4, 0xE8) == 0x02ABDBD0, "unexpected held block id or wooden axe registration")
    check(virtual_method(player, profile["localPlayerPositionSlot"]) == entries["setLocalPlayerPosition"] and
          native_call(0x00FA6089) == 0x0222EAA0 and read(0x00FA609A, 3) == read(0x0222EAEC, 3) == read(0x0222EE6A, 3) == b"\xC2\x04\x00" and
          read(0x0222EDDE, 6) == b"\x89\x86" + struct.pack("<I", profile["actorPitchOffset"]),
          "unexpected local player position, pitch or rotation setter ABI")
    print("Construction: verified selected block identifiers, wooden axe and local pose setters.")

    check(native_call(0x00A854EC) == hit and read(0x00A854F7, 3) == bytes((0x83, 0xC0, hit_block)) and
          native_call(0x00A85505) == entries["renderBlockSelection"] and read(0x012965C9, 3) == b"\xC2\x10\x00" and
          native_call(0x012965AC) == entries["selectionScreenContext"] and
          read(entries["selectionScreenContext"], 4) == b"\x8B\x41" + bytes((profile["selectionScreenOffset"],)) + b"\xC3",
          "unexpected native selection pass, hit argument or ScreenContext")
    for axis, address in enumerate((0x01288BE6, 0x01288BFB, 0x01288C0B)):
        check(read(address, 8) == b"\xF3\x0F\x10\x87" + struct.pack("<I", profile["selectionCameraOffset"] + 4 * axis),
              "unexpected selection camera origin")
    check(read(0x01288BF1, 3) == b"\x8B\x76" + bytes((profile["selectionTessellatorOffset"],)) and
          read(0x01288C41, 3) == b"\x8B\x48" + bytes((profile["selectionColorOffset"],)) and
          read(0x01288C49, 6) == b"\x8D\x87" + struct.pack("<I", profile["selectionMaterialOffset"]) and
          native_call(0x01288C1B) == native_call(0x01288C34) == entries["setTessellatorTranslation"] and
          native_call(0x01288C25) == entries["tessellateSelectionBox"] and read(0x01288C2A, 3) == b"\x83\xC4\x08" and
          native_call(0x01288C44) == entries["setRenderColor"] and read(0x015D43E1, 3) == b"\xC2\x04\x00" and
          native_call(0x01288C54) == entries["flushSelectionBox"] and read(0x01288C5C, 3) == b"\x83\xC4\x0C" and
          native_call(0x01298080) == entries["tessellatorBegin"] and
          read(0x012FFAA6, 7) == b"\x80\xBE" + struct.pack("<I", profile["tessellatorBlockedOffset"]) + b"\0" and
          read(0x012FFAAD, 6) == b"\x8A\x86" + struct.pack("<I", profile["tessellatorBuildingOffset"]) and
          read(0x01301158, 6) == b"\x89\x81" + struct.pack("<I", profile["tessellatorTranslationOffset"]),
          "unexpected selection screen, material or native tessellator ABI")
    print("Construction: verified native 3D selection pass and batch flush ABI.")
    state_check = entries["constructionChunkStateCheck"]
    check(native_call(entries["regionLoadedChunk"] + 0x99) == entries["constructionAvailableChunk"] and
          native_call(entries["constructionDimensionSourceCall"] + 5) == entries["constructionDimensionSource"] and
          read(entries["constructionDimensionSource"], 7) == b"\x8B\x81" + struct.pack("<I", profile["constructionDimensionSourceOffset"]) + b"\xC3" and
          read(0x02CD356F, 3) == b"\xC2\x08\x00" and
          branch(branch(state_check, 0xE8), 0xE9) == entries["constructionChunkStateAddress"] and
          read(entries["constructionChunkStateAddress"], 4) == bytes((0x8D, 0x41, profile["constructionChunkStateOffset"], 0xC3)) and
          read(state_check + 5, 4) == bytes((0x8A, 0x00, 0x3C, profile["constructionReadyChunkState"])),
          "AutoBuilder: unexpected desktop dimension ChunkSource, ready state, or native reference return")
    print("AutoBuilder: verified the desktop dimension-owned ChunkSource and LevelChunk reference ABI.")

    for table, typ in (("playScreenVtable", b"InGamePlayScreen"), ("blockUseVtable", b"ItemUseInventoryTransaction"),
                       ("serverLevelVtable", b"ServerLevel"), ("serverPlayerVtable", b"ServerPlayer")):
        check_primary_vtable(profile[table], typ)
    pick = entries["playScreenPick"]
    check(virtual_method(profile["playScreenVtable"], profile["playScreenRenderSlot"]) == entries["playScreenRenderPrep"] and
          read(0x00A85DCC, 5) == b"\xF3\x0F\x11\x04\x24" and native_call(profile["playScreenPickReturn"] - 5) == pick and
          read(0x00A83232, 3) == b"\xC2\x04\x00" and
          read(0x00A81DCA, 6) == b"\x8B\x8F" + struct.pack("<I", profile["playScreenClientOffset"]) and
          read(0x00A81DDC, 6) == b"\x89\xB5" + struct.pack("<i", -profile["pickLevelFrameOffset"]) and
          read(0x00A81EB7, 5) == b"\x8B\x40\x70\xFF\xD0" and virtual_method(client, 0x1C) == 0x004061E0 and
          read(entries["playScreenPickActorStore"], 6) == b"\x89\x85" + struct.pack("<i", -profile["pickActorFrameOffset"]),
          "unexpected normal pick caller, desktop camera actor or pick ABI")
    clip, liquid = entries["regionClip"], entries["getLiquidHit"]
    check(native_call(profile["solidCursorReturn"] - 5) == native_call(profile["liquidCursorReturn"] - 5) == native_call(0x00A82FEE) == clip and
          read(0x00A8213A, 5) == read(0x00A82220, 5) == b"\x68\xC8\x00\x00\x00" and
          read(0x02CBA80B, 3) == b"\xC2\x24\x00" and
          native_call(0x00A8226A) == liquid and native_call(0x00A82271) == 0x00A80530 and
          read(liquid, 7) == b"\x8D\x81" + struct.pack("<I", profile["levelLiquidHitOffset"]) + b"\xC3" and
          profile["levelLiquidHitOffset"] - profile["levelSolidHitOffset"] == profile["hitResultSize"] and
          read(0x00A8219C, 2) == bytes((0x6A, profile["hitResultSize"])), "unexpected native solid/liquid ray ABI or result buffers")
    for instruction, field_name, opcode in ((0x02CBA78B, "hitLiquidFlagOffset", b"\x88\x85"),
                                            (0x02CBA7A0, "hitLiquidFaceOffset", b"\x88\x85"),
                                            (0x02CBA7B6, "hitLiquidBlockOffset", b"\x89\x85")):
        check(read(instruction, 6) == opcode + struct.pack("<i", profile[field_name] - 0xFC), "unexpected liquid ray result field")
    check(read(0x02CBA7E3, 6) == b"\x8D\x85\x04\xFF\xFF\xFF" and
          read(entries["finalPickStage"], 6) == b"\x8B\x8D" + struct.pack("<i", -profile["pickLevelFrameOffset"]) and
          native_call(0x00A830A3) == hit and read(0x00A830A8, 6) == bytes((0x8B, 0x40, hit_type, 0x83, 0xF8, 3)) and
          read(0x00A8312C, 6) == b"\x8B\xB5" + struct.pack("<i", -profile["pickActorFrameOffset"]) and
          read(0x00A83158, 8) == b"\xF3\x0F\x10\x8D" + struct.pack("<i", -profile["pickLimitFrameOffset"]) and
          native_call(0x00A83153) == 0x02212610 and read(0x00A83160, 4) == b"\xF3\x0F\x59\xC9" and
          read(0x00A83172, 3) == b"\x0F\x2F\xC1" and read(0x00A8320B, 4) == b"\x66\x0F\x2F\xC1",
          "unexpected final cursor frame, stock range comparison or direction check")
    print("Build Reach: verified both native block rays and the final cursor stage after entity picking.")

    server_owner = entries["serverLevelOwner"]
    actor_id = entries["actorUniqueIdAccess"]
    check(read(server_owner, 3) == b"\x8B\x4E" + bytes((profile["serverMinecraftOffset"],)) and
          native_call(server_owner + 3) == entries["getMinecraftLevel"] and
          native_call(0x00406328) == actor_id and
          read(actor_id + 3, 6) == b"\x8B\x81" + struct.pack("<I", profile["actorUniqueIdOffset"]) and
          read(actor_id + 12, 6) == b"\x23\x81" + struct.pack("<I", profile["actorUniqueIdOffset"] + 4),
          "unexpected ServerInstance level path or native ActorUniqueID")
    validate = entries["blockUseValidation"]
    limit = struct.pack("<i", -profile["blockUseLimitFrameOffset"])
    check(virtual_method(profile["blockUseVtable"], profile["blockUseValidateSlot"]) == validate and read(0x0280AB09, 3) == b"\xC2\x08\x00" and
          read(0x0280A83E, 2) == b"\x8B\xF9" and read(0x0280A846, 3) == b"\x8B\x5D\x08" and
          read(0x0280A907, 4) == bytes((0x83, 0x7F, profile["blockUseKindOffset"], 1)) and
          read(0x0280A919, 3) == b"\x8D\x47" + bytes((profile["blockUsePositionOffset"],)) and
          native_call(0x0280A931) == 0x02212530 and read(0x02212573, 4) == b"\xF3\x0F\x51\xC2" and
          read(0x0280A93C, 8) == b"\xF3\x0F\x10\x85\x3C\xFF\xFF\xFF" and
          read(entries["blockUseCompare"], 7) == b"\x0F\x2F\x85" + limit and
          read(0x0280A911, 6) == b"\xD9\x9D" + limit, "unexpected block validator registers, fields or linear distance compare")
    stock = entries["blockUseStockRange"]
    check(native_call(0x0280A902) == stock and
          struct.unpack("<f", read(stock + 0x14, 4))[0] == 12.0 and struct.unpack("<f", read(stock + 0x1F, 4))[0] == 7.0 and
          struct.unpack("<f", read(ptr(0x0280A90D), 4))[0] == .5, "unexpected desktop native 12.5/7.5 stock block limits")
    check_primary_vtable(0x051F18D0, b"ItemUseOnActorInventoryTransaction")
    check(virtual_method(0x051F18D0, profile["blockUseValidateSlot"]) == 0x0280B280, "unexpected separate entity interaction validator")
    print("Build Reach: verified the integrated host ownership, block-only transaction ABI and stock thresholds.")

    for table, typ in (("gameModeVtable", b"GameMode"), ("survivalModeVtable", b"SurvivalMode"),
                       ("airBlockVtable", b"AirBlock"), ("bedrockBlockVtable", b"BedrockBlock"),
                       ("blockLegacyVtable", b"BlockLegacy"), ("inventoryVtable", b"Inventory")):
        check_primary_vtable(profile[table], typ)
    mode = entries["gameModeOwner"]
    check(read(mode + 9, 3) == b"\x89\x41" + bytes((profile["gameModePlayerOffset"],)) and
          ptr(mode + 14) == profile["gameModeVtable"] and
          read(entries["playerGameModeStore"], 6) == b"\x89\x97" + struct.pack("<I", profile["playerGameModeOffset"]),
          "unexpected Player/GameMode ownership")
    for slot, base_method, survival_method, survival_jump, base_ret, survival_ret, stack_bytes in (
        ("gameModeBuildSlot", "gameModeBuild", "survivalBuild", 0x027C8C2C, 0x027C5E2A, 0x027C8C28, 8),
        ("gameModeStartMiningSlot", "gameModeStartMining", "survivalStartMining", 0x027C8DA3, 0x027C7DD5, 0x027C8D9F, 12),
    ):
        check(virtual_method(profile["gameModeVtable"], profile[slot]) == entries[base_method] and
              virtual_method(profile["survivalModeVtable"], profile[slot]) == entries[survival_method] and
              branch(branch(survival_jump, 0xE9), 0xE9) == entries[base_method] and
              read(base_ret, 3) == read(survival_ret, 3) == bytes((0xC2, stack_bytes, 0)),
              f"unexpected native action, trial wrapper or stack cleanup for {base_method}")
    check(virtual_method(player, profile["creativePlayerSlot"]) == entries["isCreativePlayer"] and
          read(0x027C7A48, 8) == b"\x8B\x01\x8B\x80" + struct.pack("<I", 4 * profile["creativePlayerSlot"]) and
          read(0x027C79D4, 6) == b"\x8B\x75\x94\xC6\x06\x00" and read(0x027C7A6A, 3) == b"\xC6\x06\x01",
          "unexpected Creative action or native out-boolean")
    check(native_call(0x0222EAC3) == 0x02207640 and
          read(entries["actorFeetStore"], 9) == b"\x8B\x4A\x04\x89\x8E" + struct.pack("<I", profile["actorFeetYOffset"]) and
          virtual_method(player, profile["actorSetMotionSlot"]) == entries["actorSetMotion"] and
          read(0x0221F9C1, 3) == b"\xC2\x04\x00", "unexpected native AABB lower Y or motion setter")
    for i, address in enumerate((0x0221F9A8, 0x0221F9B1, 0x0221F9BA)):
        check(read(address, 6) == b"\x89\x81" + struct.pack("<I", profile["actorMotionOffset"] + 4 * i), "unexpected motion vector")
    check(read(0x02CBF1A4, 4) == b"\x0F\xBF\x47" + bytes((profile["regionHeightOffset"],)) and
          native_call(0x02CBF1B0) == 0x02D2DCC0 and native_call(0x02CBF1BB) == entries["regionLoadedChunk"] and
          read(0x02CBF480, 3) == read(0x02CBF5D5, 3) == b"\xC2\x04\x00", "unexpected loaded chunk path or BlockSource height")
    check(virtual_method(profile["blockLegacyVtable"], profile["blockMayReplaceSlot"]) == entries["baseBlockMayReplace"] and
          virtual_method(profile["airBlockVtable"], profile["blockMayReplaceSlot"]) == entries["baseBlockMayReplace"] and
          read(0x02ABE4D1, 3) == b"\xC2\x08\x00" and
          read(entries["blockMaterialLoad"], 6) == b"\x8B\x88" + struct.pack("<I", profile["blockMaterialOffset"]) and
          native_call(0x02ABE84A) == entries["materialBlocksMotion"] and
          read(entries["materialBlocksMotion"], 4) == bytes((0x8A, 0x41, profile["materialBlocksMotionOffset"], 0xC3)) and
          native_call(0x02CB9F09) == native_call(0x02CB9F1F) == entries["materialIsLiquid"] and
          read(entries["materialIsLiquid"], 4) == bytes((0x8A, 0x41, profile["materialLiquidOffset"], 0xC3)) and
          read(entries["blockHardnessRead"], 7) == b"\xD9\x81" + struct.pack("<I", profile["blockHardnessOffset"]) + b"\xC3",
          "unexpected native replaceability, material or hardness")
    print("World helpers: verified local GameMode, terrain queries, placement and Creative start-mining ABI.")

    callback = entries["slot1Callback"]
    check(read(ptr(0x00D2872F), 13) == b"button.slot1\0" and ptr(ptr(0x00D2870B) + 8) == callback and
          read(callback + 3, 5) == b"\x6A\x01\xFF\x75\x0C" and native_call(callback + 8) == entries["selectHotbar"] and
          read(0x00D1E3FD, 3) == b"\x83\xC4\x08" and read(0x003EA18B, 1) == b"\xC3" and
          native_call(0x003EA176) == 0x026DEBE0 and
          read(0x026DEBE0, 7) == b"\x8B\x81" + struct.pack("<I", profile["playerInventoryOffset"]) + b"\xC3" and
          read(0x003EA17B, 8) == b"\x6A\x00\x8D\x4F\xFF\x51\x8B\xC8" and
          native_call(0x003EA183) == entries["selectHotbarStore"] and
          read(0x026EE2E6, 6) == b"\x8B\x8E" + struct.pack("<I", profile["backingInventoryOffset"]) and
          read(0x026EE2FF, 3) == b"\x89\x56" + bytes((profile["selectedSlotOffset"],)) and
          virtual_method(profile["inventoryVtable"], profile["inventoryItemSlot"]) == entries["getInventoryItem"],
          "unexpected desktop button.slot1 dispatch, selectSlot ABI or Inventory getter")
    for table in ("gameModeVtable", "survivalModeVtable"):
        check(virtual_method(profile[table], profile["gameModeContinueMiningSlot"]) == entries["gameModeContinueMining"],
              f"unexpected continueDestroyBlock slot in {table}")
    progress = bytes((profile["gameModeMiningProgressOffset"],))
    check(read(0x027C622E, 2) == b"\x8B\xF9" and read(0x027C68C0, 3) == b"\xC2\x0C\x00" and
          read(entries["miningProgressAdd"], 10) == b"\xF3\x0F\x58\x47" + progress + b"\xF3\x0F\x11\x47" + progress and
          read(0x027C6661, 5) == b"\xF3\x0F\x10\x47" + progress and
          struct.unpack("<f", read(ptr(0x027C6669), 4))[0] == 1.0, "unexpected EDI, XMM0 or native mining progress threshold")
    print("World helpers: verified native hotbar selection and the local XMM0 mining delta.")

    update_locator = ptr(profile["gameFrameVtable"] - 4)
    frame_offset = profile["gameFrameReceiverOffset"]
    check(ptr(update_locator + 12) == ptr(primary + 12) and read(update_locator + 4, 4) == struct.pack("<I", frame_offset) and
          virtual_method(profile["gameFrameVtable"], profile["gameFrameSlot"]) == entries["gameFrameOwner"] and
          read(0x0153F1D8, 3) == b"\x83\xC1" + bytes((frame_offset,)) and native_call(0x0153F1DB) == entries["gameFrameOwner"] and
          read(0x004BF17D, 2) == b"\x8B\xF9" and read(0x020DBDED, 2) == b"\x8B\xF1" and
          read(entries["primaryClientCall"], 3) == b"\x8D\x4F" + bytes((profile["primaryClientReceiverOffset"],)) and
          frame_offset + profile["primaryClientReceiverOffset"] == profile["minecraftGameInterfaceOffset"] and
          native_call(0x004BFC53) == virtual_method(game, 0x35) == entries["getPrimaryClient"] and
          read(0x004A6C01, 5) == b"\x8B\x46\x14\x5E\xC3",
          "unexpected client/server frame owner or primary client receiver")
    advance = entries["advanceTimer"]
    client_return, server_return = profile["clientSimulationTimerReturn"], profile["serverSimulationTimerReturn"]
    check(read(0x004BFC76, 6) == b"\x8B\x8F" + struct.pack("<I", profile["clientSimulationTimerOffset"]) and
          read(0x020DBE83, 3) == b"\x8B\x4E" + bytes((profile["serverSimulationTimerOffset"],)) and
          native_call(client_return - 5) == native_call(server_return - 5) == advance and
          native_call(0x004BFCAD) == native_call(0x020DBE9D) == advance and
          read(0x004BFCA2, 6) == b"\x8B\x8F\x3C\x02\x00\x00" and read(0x020DBE93, 3) == b"\x8B\x4E\x64",
          "unexpected separate simulation and auxiliary timer callers")
    mc_timer = bytes((profile["minecraftTimerOffset"],))
    check(read(0x03008884, 3) == b"\x89\x47" + mc_timer and
          read(entries["getMinecraftTimer"], 4) == b"\x8B\x41" + mc_timer + b"\xC3" and
          native_call(0x00406040) == entries["getMinecraftTimer"] and native_call(0x00406047) == 0x021BDB10 and
          read(0x021BDB10, 4) == b"\xD9\x41\x08\xC3", "unexpected Minecraft simulation timer or client interpolation getter")
    check(read(0x004577A1, 6) == b"\x8B\xB9" + struct.pack("<I", frame_offset + profile["clientSimulationTimerOffset"]) and
          read(0x004577C1, 8) == b"\x57\x56\xFF\xB0\x10\x02\x00\x00" and
          virtual_method(client, 0x3) == 0x00408F70 and read(0x00408FB9, 9) == b"\x8B\x45\x10\x89\x85\x50\xFF\xFF\xFF" and
          read(0x00409822, 6) == b"\xFF\xB5\x50\xFF\xFF\xFF" and
          read(0x020DDCFD, 9) == b"\x8B\x47" + bytes((profile["serverSimulationTimerOffset"],)) + b"\x89\x85\x9C\xF1\xFF\xFF" and
          read(0x020DDD7B, 6) == b"\xFF\xB5\x9C\xF1\xFF\xFF" and
          native_call(0x00409852) == native_call(0x020DDDAD) == 0x03008730 and
          read(entries["minecraftTimerStore"], 3) == b"\x8B\x45\x34",
          "unexpected client/server simulation timer forwarding to Minecraft construction")
    check(read(advance, 9) == b"\x55\x8B\xEC\x83\xEC" + bytes((profile["timerCallerEsiOffset"] - 4,)) + b"\x56\x8B\xF1" and
          read(0x021BD96F, 2) == b"\x5F\x5B" and profile["timerRateOffset"] == 0 and read(0x021BD9E1, 4) == b"\xF3\x0F\x59\x0E" and
          read(entries["timerTickRemainder"], 9) == b"\xF3\x0F\x58\x4E\x10\xF3\x0F\x2C\xC1" and
          read(0x021BD9CB, 5) == b"\xB9\x0A\x00\x00\x00" and
          all(read(ret, 3) == b"\xC2\x04\x00" for ret in (0x021BD864, 0x021BD876, 0x021BDA0F)),
          "unexpected Timer frame, pause path, XMM1 remainder operation or catch-up cap")
    print("Timer: verified the two simulation callers, Timer XMM1 and unmodified auxiliary paths.")

    check(virtual_method(profile["overworldDimensionVtable"], profile["overworldTimeSlot"]) == entries["overworldTime"] and
          read(0x02D3A19F, 6) == b"\x69\xC0" + struct.pack("<I", 24000) and
          read(0x02D3A1AE, 5) == b"\xF3\x0F\x58\x55\x0C" and
          read(0x02D3A23A, 7) == b"\xD9\x45\x08\x5D\xC2\x08\x00", "unexpected Overworld daylight calculation or x87 return")
    print("TimeChanger: verified the Overworld time-of-day slot and x87 ABI.")

    manager = entries["getClientCameraManager"]
    manager_slot = profile["clientCameraManagerSlot"]
    check(virtual_method(client, manager_slot) == manager and
          read(manager, 7) == b"\x8B\x81" + struct.pack("<I", profile["clientCameraManagerOffset"]) + b"\xC3" and
          read(0x0045301E, 8) == b"\x8B\x92" + struct.pack("<I", manager_slot * 4) + b"\xFF\xD2" and
          native_call(0x0045302B) == entries["getActiveCamera"] and
          read(0x003651F9, 6) == b"\x8D\x86" + struct.pack("<I", profile["managerCameraOffset"]) and
          read(0x00453012, 5) == b"\x8B\x40" + bytes((profile["clientPlayerSlot"] * 4,)) + b"\xFF\xD0" and
          read(0x00453035, 3) == b"\x89\x55\xB4" and read(0x0045307A, 5) == b"\xFF\x75\xB4\x8B\xC8" and
          native_call(0x00453053) == 0x00FA74E0 and native_call(0x0045306E) == 0x003660B0 and
          native_call(profile["inputCameraSyncReturn"] - 5) == entries["localPlayerCameraSync"],
          "unexpected local camera manager, actor, or native input update order")
    flag = entries["cameraSyncEnabled"]
    check(read(0x00FA73D2, 5) == b"\x8B\x7D\x08\x8B\xF1" and native_call(0x00FA73D9) == flag and
          read(flag, 7) == b"\x8A\x81" + struct.pack("<I", profile["cameraSyncEnabledOffset"]) + b"\xC3" and
          native_call(0x00FA743C) == 0x027969B0 and entries["cameraHeadingTail"] == 0x00FA743C + 5 and
          native_call(0x00FA7447) == entries["cameraActorAngles"] and
          read(0x00FA7467, 3) == b"\xFF\x50" + bytes((profile["actorRotationSlot"] * 4,)) and
          read(0x00FA7478, 6) == b"\x89\x86\xCC\x06\x00\x00" and native_call(0x00FA7483) == 0x026954C0 and
          entries["cameraHeadingDone"] == 0x00FA7483 + 5 and read(0x00FA7497, 3) == b"\xC2\x04\x00",
          "unexpected ESI/EDI, pre-heading event, heading writes, or alternate epilogue")
    check(native_call(0x0035F7DE) == entries["cameraEuler"] and
          read(entries["cameraAngleBias"], 7) == b"\x80\xBF" + struct.pack("<I", profile["cameraFrontOffset"]) + b"\x00" and
          read(0x0035F827, 8) == b"\xF3\x0F\x58\x87" + struct.pack("<I", profile["cameraPitchBiasOffset"]) and
          read(0x0035F7FB, 8) == b"\xF3\x0F\x58\x87" + struct.pack("<I", profile["cameraYawBiasOffset"]) and
          abs(struct.unpack("<f", read(ptr(0x0035F7F3), 4))[0] - 57.29578) < 1e-4 and
          struct.unpack("<f", read(ptr(0x0035F80E), 4))[0] == -1.0 and
          struct.unpack("<f", read(ptr(0x0035F818), 4))[0] == 1.0,
          "unexpected native camera angle biases, degree scale, or front-facing sign")
    quaternion = profile["cameraQuaternionOffset"]
    check(read(0x0035EF75, 8) == b"\xF3\x0F\x10\xAE" + struct.pack("<I", quaternion) and
          read(0x003612C9, 7) == b"\x0F\x11\x81" + struct.pack("<I", quaternion) and
          native_call(0x00366A16) == native_call(0x00366BB8) == entries["cameraSetOrientation"] and
          all(read(ret, 3) == b"\xC2\x04\x00" for ret in (0x0035F05E, 0x0035F07B, 0x0035F12D, 0x0035F83C, 0x003612D1)),
          "unexpected camera Euler/rotation layout or x86 cleanup")
    print("Camera: verified the desktop camera owner, post-event heading gate and orientation ABI.")

    check(native_call(0x0036630D) == 0x00366470 and
          read(0x003664A2, 3) == b"\x8D\x4F" + bytes((profile["managerControllerMapOffset"],)) and
          read(0x003664AB, 6) == b"\x8D\x87" + struct.pack("<I", profile["managerCameraKeyOffset"]) and
          native_call(0x003664C3) == entries["findCameraController"] and
          read(0x003664EC, 3) == b"\x3B\x47" + bytes((profile["managerControllerEndOffset"],)) and
          read(0x003664F5, 3) == b"\x8D\x70" + bytes((profile["cameraNodeControllerOffset"],)) and
          read(entries["cameraFallbackController"], 3) == b"\x8D\x4F" + bytes((profile["managerFallbackControllerOffset"],)) and
          native_call(0x003664FA) == native_call(0x00366B83) == 0x00362780 and
          all(read(ret, 3) == b"\xC2\x08\x00" for ret in (0x00364D8A, 0x00364D96)),
          "unexpected camera manager lookup, controller selection, or x86 cleanup")
    check(read(0x0036239B, 6) == b"\x8B\x82" + struct.pack("<I", profile["cameraBehaviorsEndOffset"]) and
          read(0x003623A3, 6) == b"\x8B\xB2" + struct.pack("<I", profile["cameraBehaviorsBeginOffset"]) and
          read(0x003623C0, 12) == b"\x8B\x0E\x52\x8D\x55\x08\x52\x8B\x01\xFF\x50\x10",
          "unexpected camera controller behavior collection")
    for table, typ, setter, ret in (
        ("firstPersonLookVtable", b"FirstPersonLookBehavior", "firstPersonHeading", 0x00357D1D),
        ("orbitLookVtable", b"OrbitBehavior", "orbitHeading", 0x0035A6F1),
    ):
        check_primary_vtable(profile[table], typ)
        check(virtual_method(profile[table], profile["cameraHeadingSetterSlot"]) == entries[setter] and
              read(ret, 3) == b"\xC2\x08\x00", f"unexpected {typ.decode()} absolute heading setter ABI")
    first_yaw = bytes((profile["firstPersonPendingYawOffset"],))
    check(struct.unpack("<f", read(ptr(0x00357CCC), 4))[0] == 90.0 and
          abs(struct.unpack("<f", read(ptr(0x00357CD4), 4))[0] - 0.0174532925) < 1e-9 and
          ptr(0x00357CD4) == ptr(0x0035A6B4) and
          native_call(0x00357CE1) == native_call(0x0035A6BD) == 0x044322F0 and
          read(0x003580B9, 5) == b"\xF3\x0F\x10\x47" + first_yaw and
          native_call(0x003580FD) == 0x00361320 and
          read(0x00358102, 7) == b"\xC7\x47" + first_yaw + bytes(4),
          "unexpected first-person spherical conversion or pending yaw")
    current, target, velocity = (profile[name] for name in
                                 ("orbitCurrentAnglesOffset", "orbitTargetAnglesOffset", "orbitAngularVelocityOffset"))
    check(read(0x0035A6CA, 3) == b"\xD9\x5F" + bytes((target,)) and
          read(0x0035A6E7, 5) == b"\xF3\x0F\x11\x47" + bytes((target + 4,)) and
          read(0x0035B0B4, 5) == b"\xF3\x0F\x11\x5E" + bytes((current,)) and
          read(0x0035B13E, 5) == b"\xF3\x0F\x11\x5E" + bytes((current + 4,)) and
          read(0x0035ABD3, 7) == b"\xC7\x47" + bytes((velocity,)) + bytes(4) and
          read(0x0035ABDC, 7) == b"\xC7\x47" + bytes((velocity + 4,)) + bytes(4) and
          read(0x0035B136, 3) == b"\x8D\x46" + bytes((current - 4,)) and
          native_call(0x0035B143) == 0x021B00A0,
          "unexpected orbit heading targets, rotation smoothing, or Cartesian conversion")
    print("Freelook: verified the native first-person and orbit controller reattachment paths.")

    for table, typ, slots in (
        ("compoundTagVtable", b"CompoundTag", ((0, "compoundDestroy"), ("tagLoadSlot", "loadCompoundTag"), ("tagWriteSlot", "writeCompoundTag"))),
        ("stringByteInputVtable", b"StringByteInput", (("stringByteRawSlot", "stringByteRead"),)),
        ("stringByteOutputVtable", b"StringByteOutput", (("stringByteRawSlot", "stringByteWrite"),)),
        ("itemStackVtable", b"ItemStack", ((0, "stackDestroy"),)),
        ("inventoryVtable", b"Inventory", (("inventoryItemSlot", "getInventoryItem"), ("inventorySetSlot", "inventorySet"),
                                            ("inventorySizeSlot", "inventorySize"))),
        ("serverPlayerVtable", b"ServerPlayer", (("localPlayerTickSlot", "serverInventoryTickEntry"), ("creativePlayerSlot", "isCreativePlayer"),
                                                ("commandPermissionSlot", "getCommandPermission"), ("inventorySyncSlot", "inventorySync"),
                                                ("armorGetSlot", "getArmor"), ("armorSetSlot", "setArmor"), ("offhandSetSlot", "setOffhand"))),
        ("actorVtable", b"Actor", (("actorSaveSlot", "actorSave"), ("actorTypeSlot", "actorType"))),
    ):
        check_primary_vtable(profile[table], typ)
        for slot, method in slots:
            index = profile[slot] if isinstance(slot, str) else slot
            check(virtual_method(profile[table], index) == entries[method], f"{typ.decode()}: unexpected {method} slot")
    check(read(0x02219DAE, 6) == b"\x8B\x89" + struct.pack("<I", profile["actorLevelOffset"]) and
          read(0x020EFE4D, 1) == b"\xC3" and
          read(entries["getCommandPermission"], 6) == b"\x81\xC1" + struct.pack("<I", profile["permissionHandlerOffset"]) and
          branch(branch(0x026DD1B6, 0xE9), 0xE9) == entries["permissionPointer"] and
          branch(branch(0x026B6A02, 0xE9), 0xE9) == entries["permissionByte"] and
          read(entries["permissionByte"], 3) == b"\x8A\x01\xC3" and
          read(0x026B940A, 3) == b"\xC2\x0C\x00" and read(0x020F2B38, 3) == b"\xC2\x04\x00",
          "unexpected authoritative player tick, command permission receiver, inventory setter or sync ABI")
    print("Inventory: verified the authoritative tick, Creative/command permission methods and native slot writes.")

    check(ptr(ptr(0x01D328AA) + 10 * 4) == 0x01D32B24 and
          read(0x01D32894, 7) == b"\x0F\xB6\x45\x0C\x8B\x75\x08" and
          native_call(0x01D32B50) == 0x01D29130 and ptr(0x01D29166) == profile["compoundTagVtable"] and
          read(0x01D32B55, 4) == b"\x89\x06\x8B\xC6" and read(0x01D32B68, 1) == b"\xC3" and
          read(0x01D3EF00, 3) == b"\x8B\x4F\x0C" and read(0x01D3EF1C, 3) == b"\x01\x77\x04" and
          read(0x01D3EF23, 3) == b"\xC2\x08\x00" and read(0x01D3F9D3, 3) == b"\x8B\x49\x04" and
          all(read(ret, 3) == b"\xC2\x04\x00" for ret in (0x01D2CC87, 0x01D2E900, 0x028C4516, 0x028C3A86)),
          "unexpected CompoundTag factory, string input/output layout or stack tag ABI")
    check(profile["itemStackSize"] == 9 * 16 and read(0x027CC4BC, 6) == b"\x8D\x04\xF6\xC1\xE0\x04" and
          read(0x028B8134, 5) == b"\x68" + struct.pack("<I", profile["itemStackSize"]) and
          ptr(0x028B2F53) == profile["itemStackVtable"] == ptr(0x00270B2E) and
          ptr(0x026EE03B) == ptr(0x027CC4CC) == ptr(0x00270B2A) == profile["nativeEmptyStack"] and
          read(0x028C112F, 3) == b"\x8B\x77" + bytes((profile["stackTagOffset"],)) and
          read(0x028C432A, 3) == b"\x83\xC1" + bytes((profile["stackCountOffset"],)) and
          branch(0x028C432D, 0xE8) == entries["stackCountDecode"] and native_call(0x028C432D) == 0x033887E0 and
          read(0x028BD71B, 3) == b"\x8D\x4F" + bytes((profile["stackCountOffset"],)) and
          native_call(0x028BD71E) == entries["stackCountStore"] and native_call(0x028C360E) == entries["stackMaxCount"],
          "unexpected ItemStack stride, empty stack, native count field or merge limit")
    print("Item SNBT and StackableItem: verified the native codec, stack lifetime and encoded count access.")

    check_primary_vtable(profile["armorItemVtable"], b"ArmorItem")
    check(read(0x02214BD3, 6) == b"\x8B\x89" + struct.pack("<I", profile["actorArmorOffset"]) and
          read(0x02218650, 8) == b"\x8B\x89" + struct.pack("<I", profile["actorHandsOffset"]) + b"\x6A\x01" and
          read(0x0281978E, 6) == b"\x89\x86" + struct.pack("<I", profile["armorSlotOffset"]) and
          read(0x028197A3, 6) == b"\x89\x86" + struct.pack("<I", profile["armorDefenseOffset"]) and
          ptr(0x02819799) == profile["armorItemVtable"] and
          ptr(0x026DD73B) == ptr(0x02907C95) == profile["totemRegistryOffset"] and read(ptr(0x02907C63), 6) == b"totem\0" and
          read(0x020F2F69, 3) == b"\xC2\x08\x00" and read(0x020F3A1C, 3) == b"\xC2\x04\x00",
          "unexpected native armor or offhand mapping")
    check(native_call(0x00A82DDA) == native_call(0x00A82F0B) == entries["makeEntityHit"] and
          native_call(0x00A82DE6) == native_call(0x00A82F17) == entries["getSolidHit"] and
          read(0x0300FD5B, 3) == b"\x89\x41" + bytes((profile["hitActorOffset"],)) and
          read(0x0222AD44, 6) == b"\x8B\x80" + struct.pack("<I", 4 * profile["actorTypeSlot"]) and
          read(0x0222B3B8, 3) == b"\xC2\x04\x00", "unexpected post-pick entity hit, type or actor-save ABI")
    print("Nbt, AutoArmor and AutoTotem: verified the picked mob and native equipment bindings.")

    check_primary_vtable(profile["chestBlockVtable"], b"ChestBlock")
    check_primary_vtable(profile["mobVtable"], b"Mob")
    check(ptr(entries["chestBlockStore"] + 2) == profile["chestBlockVtable"] and
          virtual_method(profile["localPlayerVtable"], profile["commandPermissionSlot"]) == entries["getCommandPermission"] and
          virtual_method(profile["localPlayerVtable"], profile["creativePlayerSlot"]) == entries["isCreativePlayer"] and
          read(0x027C5E2A, 3) == b"\xC2\x08\x00", "unexpected ChestAura block, permission or native use binding")
    animation = profile["attackAnimationSlot"]
    check(virtual_method(profile["mobVtable"], animation) == virtual_method(profile["localPlayerVtable"], animation) ==
          entries["mobAttackAnimation"] and read(0x02688A39, 9) == b"\xD9\x45\xFC\xD8\x4D\x08\xD8\x45\xF8" and
          read(0x02688A45, 3) == b"\xC2\x04\x00", "unexpected local attack animation slot or x87 interpolation ABI")
    print("ChestAura and NoSwing: verified the native chest use path and local animation slot.")

    for member, method in (
        ("actorGroundSlot", "actorOnGround"), ("actorWaterSlot", "actorInWater"), ("actorLavaSlot", "actorInLava"),
        ("actorAliveSlot", "mobAlive"), ("playerSleepingSlot", "playerSleeping"), ("actorSetSneakingSlot", "localSetSneaking"),
        ("mobSetSprintingSlot", "localSetSprinting"), ("playerGroundJumpSlot", "localJumpFromGround"),
        ("mobJumpPowerSlot", "mobJumpPower"), ("mobLadderSlot", "mobAscendLadder"), ("playerItemUseSlot", "playerItemUseTime"),
    ):
        check(virtual_method(profile["localPlayerVtable"], profile[member]) == entries[method], f"unexpected Movement slot for {method}")
    server_player = profile["serverPlayerVtable"]
    for member, method in (("mobJumpPowerSlot", "mobJumpPower"), ("mobLadderSlot", "mobAscendLadder"), ("actorSetMotionSlot", "actorSetMotion")):
        check(virtual_method(server_player, profile[member]) == entries[method], f"unexpected integrated actor slot for {method}")
    check(read(entries["actorOnGround"], 7) == b"\x8A\x81" + struct.pack("<I", profile["actorOnGroundOffset"]) + b"\xC3" and
          read(entries["actorFallDistanceClear"], 10) == b"\xC7\x87" + struct.pack("<I", profile["actorFallDistanceOffset"]) + bytes(4) and
          native_call(0x00FA60B7) == entries["actorSneaking"] and native_call(0x00FA6147) == entries["mobSprinting"] and
          read(0x00FA60FE, 3) == b"\xC2\x04\x00" and read(0x00FA618E, 3) == b"\xC2\x04\x00", "unexpected movement state or local input setter ABI")
    check(native_call(entries["mobAscendLadder"]) == entries["actorStateVector"] and
          read(entries["actorStateVector"], 7) == b"\x8D\x81" + struct.pack("<I", profile["actorPositionOffset"]) + b"\xC3" and
          read(0x026834B5, 3) == b"\xC7\x40" + bytes((profile["actorMotionOffset"] + 4 - profile["actorPositionOffset"],)) and
          read(0x026834BC, 1) == b"\xC3", "unexpected ladder motion or StateVector layout")
    proxy = profile["directMobMovementProxyVtable"]
    check_primary_vtable(proxy, b"DirectMobMovementProxy")
    check(native_call(entries["localJumpCall"]) == 0x026D5390 and native_call(entries["playerJumpDispatch"]) == 0x0267F360 and
          read(0x00FA1A2E, 1) == b"\xC3" and read(0x0267F3C8, 8) ==
          b"\x8B\x92" + struct.pack("<I", 4 * profile["proxyJumpPowerSlot"]) + b"\xFF\xD2" and
          virtual_method(proxy, profile["proxyJumpPowerSlot"]) == entries["jumpPowerForward"] and
          read(0x026899E5, 8) == b"\x8B\x80" + struct.pack("<I", 4 * profile["mobJumpPowerSlot"]) + b"\xFF\xE0" and
          read(0x0267F3DD, 3) == b"\xD9\x5E\x1C" and read(0x02689AAA, 1) == b"\xC3",
          "unexpected native jump dispatch, proxy slot, x87 power or vertical motion store")
    for table, typ, store in (("craftingControllerVtable", b"CraftingScreenController", "craftingControllerStore"),
                              ("chestControllerVtable", b"ChestScreenController", "chestControllerStore")):
        check_primary_vtable(profile[table], typ)
        check(ptr(entries[store] + 2) == profile[table], f"unexpected {typ.decode()} constructor vtable")
    print("Movement: verified local motion, input setters, ground and liquid state, jump/ladder ABI and inventory screen identity.")

    fall = profile["actorFallDamageSlot"]
    knockback = profile["mobKnockbackSlot"]
    local_player = profile["localPlayerVtable"]
    check(virtual_method(local_player, fall) == entries["localCauseFallDamage"] and
          virtual_method(server_player, fall) == entries["mobCauseFallDamage"] and
          read(0x00F9F51F, 5) == b"\xF3\x0F\x10\x45\x08" and read(0x026845AA, 5) == b"\xF3\x0F\x10\x4D\x08" and
          read(0x00F9F7A1, 3) == read(0x02684727, 3) == b"\xC2\x04\x00", "unexpected native fall distance or stack cleanup")
    motion = profile["actorMotionOffset"] - profile["actorPositionOffset"]
    check(virtual_method(local_player, knockback) == entries["mobKnockback"] and
          virtual_method(server_player, knockback) == entries["serverKnockback"] and
          native_call(entries["serverKnockbackCall"]) == entries["mobKnockback"] and
          native_call(entries["mobKnockbackMotion"] + 2) == entries["actorStateVector"] and
          read(0x0268E5FE, 5) == b"\xF3\x0F\x11\x58" + bytes((motion,)) and
          read(0x0268E615, 5) == b"\xF3\x0F\x11\x60" + bytes((motion + 8,)) and
          read(0x0268E622, 5) == b"\xF3\x0F\x11\x58" + bytes((motion + 4,)) and
          read(0x0268E6B7, 3) == read(0x020EF8D9, 3) == b"\xC2\x1C\x00", "unexpected native knockback receiver, motion or arguments")
    web = profile["webBlockVtable"]
    check_primary_vtable(web, b"WebBlock")
    check(virtual_method(web, profile["webEntityInsideSlot"]) == entries["webEntityInside"] and
          read(0x02CA9E14, 3) == b"\x8B\x75\x10" and read(0x02CA9E60, 3) == b"\xC2\x0C\x00",
          "unexpected actor argument for cobweb contact")

    direct_player = profile["directPlayerMovementProxyVtable"]
    client_player = profile["clientPlayerMovementProxyVtable"]
    check_primary_vtable(direct_player, b"DirectPlayerMovementProxy")
    check_primary_vtable(client_player, b"ClientPlayerMovementProxy")
    check(ptr(0x026DB074) == direct_player and ptr(0x00FA8DA3) == client_player, "unexpected Player movement proxy constructor")
    for table in (direct_player, client_player):
        for index, method in (("movementProxyStateSlot", "playerProxyStateVector"), ("movementProxyAsPlayerSlot", "playerProxyAsPlayer"),
                              ("movementProxyStepSlot", "proxyStepHeight")):
            check(virtual_method(table, profile[index]) == entries[method], f"unexpected Player proxy slot for {method}")
    state = entries["playerProxyStateVector"]
    step = entries["proxyStepHeight"]
    check(read(state, 3) == b"\x8B\x49" + bytes((profile["movementProxyActorOffset"],)) and
          branch(branch(state + 3, 0xE9), 0xE9) == entries["actorStateVector"] and
          read(step + 4, 3) == b"\x8B\x41" + bytes((profile["movementProxyActorOffset"],)) and
          read(step + 7, 8) == b"\xF3\x0F\x10\x80" + struct.pack("<I", profile["actorStepOverrideOffset"]) and
          read(step + 24, 8) == b"\xF3\x0F\x10\x80" + struct.pack("<I", profile["actorStepHeightOffset"]) and
          read(0x00FA9815, 3) == b"\xD9\x45\xFC" and read(0x00FA981B, 1) == b"\xC3",
          "unexpected Player proxy owner, step height fields or x87 return")
    for witness, after, load_at, call in (("stepProbeExpansion", "stepProbeReturn", 4, b"\xFF\xD0"),
                                         ("stepHeightTest", "stepTestReturn", 4, b"\xFF\xD0"),
                                         ("stepFirstTry", "stepFirstReturn", 0, b"\xFF\xD0"),
                                         ("stepSecondTry", "stepSecondReturn", 9, b"\xFF\xD2")):
        read_slot = b"\x8B\x92" if witness == "stepSecondTry" else b"\x8B\x80"
        check(read(entries[witness] + load_at, 6) == read_slot + struct.pack("<I", profile["movementProxyStepSlot"] * 4) and
              read(profile[after] - 2, 2) == call, f"unexpected native step reader at {entries[witness]:#x}")
    move = profile["actorMoveSlot"]
    check(virtual_method(local_player, move) == entries["localPlayerMove"] and
          virtual_method(server_player, move) == entries["playerMove"] and
          native_call(0x00FA28EA) == 0x00F9E0E0 and native_call(0x00F9E352) == entries["playerMoveCommon"] and
          native_call(0x026D592B) == native_call(0x026E10FB) == 0x02205000 and
          read(0x022065B8, 1) == b"\xC3" and read(0x02205036, 3) == b"\x8B\x7D\x08",
          "unexpected client or integrated Player path into the cdecl move routine")
    delta = -profile["moveDeltaFrameOffset"]
    phase = entries["actorCollisionBranch"]
    check(read(0x022050B2, 6) == b"\x89\x85" + struct.pack("<i", delta + 8) and
          read(0x022050BA, 8) == b"\x66\x0F\xD6\x85" + struct.pack("<i", delta) and
          read(phase - 10, 2) == b"\x6A\x2F" and read(phase, 6) == b"\x84\xC0\x8B\x07\x0F\x85" and
          phase + 10 + struct.unpack("<i", read(phase + 6, 4))[0] == 0x02205233,
          "unexpected normalized displacement or native collision branch")
    print("Movement additions: verified NoFall, knockback motion, cobweb contact, step height and native collision ABI.")

    renderer = entries["fullScreenEffectRender"]
    overlay_draw = entries["insideBlockOverlayDraw"]
    overlay_done = entries["insideBlockOverlayDone"]
    check(native_call(entries["fullScreenEffectCall"] + 0x14) == renderer and
          read(renderer, 3) == b"\x53\x8B\xDC" and read(renderer + 6, 3) == b"\x83\xE4\xF8" and
          read(renderer + 0x47, 3) == b"\x8B\x7B" + bytes((profile["insideBlockOverlayActorOffset"],)) and
          native_call(renderer + 0x55) == entries["getActorRegion"] and
          read(overlay_draw - 8, 8) == b"\x84\xC0\x0F\x84" + struct.pack("<i", overlay_done - overlay_draw) and
          native_call(0x0120F0E6) == entries["setRenderColor"] and native_call(0x0120F156) == 0x016459E0 and
          read(0x0120F12D, 15) == bytes.fromhex("B9 A0 02 00 00 83 F8 05 75 05 B9 98 02 00 00") and
          read(overlay_done + 0x1A, 6) == b"\x8B\xE3\x5B\xC2\x10\x00",
          "unexpected fullscreen renderer actor frame, inlined block draw or no-draw exit")
    print("Spectator: verified the aligned actor argument frame and inlined inside-block draw path.")

    for option, (stock, baked) in manager_variants.items():
        is_stock = all(name in entries for name in stock)
        is_baked = all(name in entries for name in baked)
        check(is_stock != is_baked, f"ModManager: {option} is neither complete stock nor a complete !Mods patch")
        print(f"ModManager: {option}: {'stock' if is_stock else 'existing !Mods patch'}.")

    bounds = profile["modExternalStructureBounds"]
    structure_bounds = struct.unpack("<6i", read(bounds, 24))
    check(structure_bounds in ((1, 1, 1, 64, 256, 64), (-(1 << 31),) * 3 + ((1 << 31) - 1,) * 3),
          "ModManager: unexpected structure bounds")
    for editor in ("modStructureEditor1", "modStructureEditor2", "modStructureEditor3"):
        caller = entries[editor]
        position = profile["modStructureEditorPositionOffset"]
        settings = profile["modStructureEditorSettingsOffset"]
        check(read(caller + 2, 4) == struct.pack("<I", position) and read(caller + 9, 4) == struct.pack("<I", settings - 0x38) and
              native_call(caller + 13) == profile["modStructureValidate"], f"ModManager: unexpected settings owner in {editor}")
    check_primary_vtable(profile["modStructureEditorVtable"], b"StructureEditorScreenController")
    check(native_call(entries["modStructureStore"]) == 0x02F1AF60 and ptr(entries["modStructureClamp"] + 2) == bounds + 20 and
          virtual_method(profile["modFillVtable"], 1) == profile["modFillExecute"] and
          read(entries["modTickingCheck"], 4) == b"\x3B\xF7\x74\x33" and
          native_call(entries["modTickingCheck"] + 11) == 0x02D3A160 and
          native_call(profile["modTickingContinue"] + 25) == 0x02D3A160,
          "ModManager: unexpected structure setter, FillCommand vtable or ticking-area argument flow")
    if "modFillCheck" in entries:
        site = entries["modFillCheck"]
        check(site + 11 + struct.unpack("<i", read(site + 7, 4))[0] == entries["modFillContinue"], "ModManager: /fill continuation changed")
    if "modNetherHeight" in entries:
        check(native_call(entries["modNetherHeight"] + 12) == 0x02D31350, "ModManager: Nether dimension constructor changed")
    print(f"ModManager: verified the structure editor and {'stock' if structure_bounds[0] == 1 else 'externally patched'} bounds.")

    check_primary_vtable(profile["modMovingActorVtable"], b"MovingBlockActor")
    check_primary_vtable(profile["modMovingRendererVtable"], b"MovingBlockActorRenderer")
    render = profile["modMovingRenderer"]
    check(virtual_method(profile["modMovingRendererVtable"], 2) == render and
          read(render + 0x37, 3) == b"\x8B\x7D\x0C" and
          native_call(entries["modMovingRenderFrame"] + 0x13) == 0x02A97030 and
          read(0x02A97030, 7) == b"\x8B\x81\xF8\x00\x00\x00\xC3" and
          read(entries["modMovingOffsetResult"] + 3, 3) == b"\xC2\x0C\x00",
          "ModManager: unexpected moving-block render owner, offset arguments or stack cleanup")
    eppl_sites = ((0x0117390F, 0x0117430F, "E8 9E D5 F6 FE"), (0x01173AB6, 0x011744B6, "75 A8"),
                  (0x01173AD3, 0x011744D3, "E8 29 D3 F3 FE"), (0x01173AE1, 0x011744E1, "FF 52 04"),
                  (0x01173B0B, 0x0117450B, "E8 B3 92 EF FE"))
    stock_eppl = "modMovingOffsetCall" in entries
    for file_offset, rva, hex_bytes in eppl_sites:
        stock_bytes = bytes.fromhex(hex_bytes)
        check(text_start + rva - profile["textRva"] == file_offset and
              read(rva, len(stock_bytes)) == (stock_bytes if stock_eppl else b"\x90" * len(stock_bytes)),
              f"ModManager: EPPL performance patch bytes differ at file offset {file_offset:#x}")
    if stock_eppl:
        offset_call = entries["modMovingOffsetCall"]
        check(entries["modMovingOffsetArgs"] + 0x19 == offset_call and
              native_call(offset_call) == profile["modMovingOffset"], "ModManager: moving-block offset call changed")
    print("ModManager: verified the moving-block renderer and the five EPPL patch sites.")

    check_primary_vtable(profile["modLiquidVtable"], b"LiquidBlockDynamic")
    liquid_tick = entries["modLiquidTick"]
    spread = entries["modLiquidSpreadFrame"]
    depth = entries["modLiquidSpreadDepth"]
    schedule = entries["modLiquidSchedule"]
    check(virtual_method(profile["modLiquidVtable"], 1) == liquid_tick and native_call(liquid_tick + 0xE) == 0x02B97110 and
          all(native_call(call) == spread for call in (0x02B9783B, 0x02B97866, 0x02B97890, 0x02B978BA)) and
          native_call(spread + 0x1A) == 0x02B96870 and
          spread + 0x27 + struct.unpack("<i", read(spread + 0x23, 4))[0] == 0x02B97C6C and
          ptr(depth + 7) == ptr(0x02B95CCB) and native_call(depth + 0xE) == 0x012843A0 and
          native_call(depth + 0x22) == 0x02CC30F0 and native_call(schedule + 0x19) == 0x02CB8A90,
          "ModManager: unexpected liquid tick, eligibility, depth property or scheduled update")
    print("ModManager: verified the native horizontal liquid spread, source depth and scheduled update.")

    max_players = entries["modMaxPlayersCheck"]
    check(branch(ptr(profile["modMaxPlayersTable"] + 4), 0xE9) == profile["modMaxPlayersExecute"] and
          branch(branch(entries["modMaxPlayersCall"], 0xE8), 0xE9) == profile["modMaxPlayersSetter"] and
          ptr(max_players + 2) == profile["modMaxPlayersLimit"] and max_players + 28 == profile["modMaxPlayersContinue"] and
          read(max_players - 5, 5) == b"\x8B\x4D\x08\x33\xF6", "unexpected /setmaxplayers frame or limit")
    for table, getter, expected in (("modPlayerOriginTable", "modPlayerOriginLevel", b"\x8B\x41\x20\xC3"),
                                    ("modServerOriginTable", "modServerOriginLevel", b"\x8B\x41\x18\xC3"),
                                    ("modVirtualOriginTable", "modVirtualOriginLevel", b"\x8B\x49\x24\x8B\x01\xFF\x60\x14")):
        check(branch(ptr(profile[table] + 20), 0xE9) == profile[getter] and read(profile[getter], len(expected)) == expected,
              f"unexpected command origin owner: {table}")
    check(read(entries["modSpongeFrame"], 3) == b"\x8B\x75\x08" and
          all(read(entries[key] + 9, 2) == b"\x8B\x55" for key in ("modSpongeDepth1", "modSpongeDepth2", "modSpongeDepth3")) and
          read(entries["modSpongeCount"] + 5, 2) == b"\x85\xD2", "unexpected sponge traversal frame or branches")
    print("ModManager: verified the desktop /setmaxplayers and sponge traversal bindings.")

    for name, typ in (("actorVtable", b"Actor"), ("remotePlayerVtable", b"RemotePlayer"), ("dbStorageVtable", b"DBStorage")):
        check_primary_vtable(profile[name], typ)
    check(ranges[1][0] == profile["textRva"] + profile["textSize"] and ranges[2][0] == profile["visualVtableEnd"],
          "unexpected data section for visual actor virtual methods")
    for table in (profile["actorVtable"], profile["remotePlayerVtable"]):
        for slot, method in (("actorBoundsSlot", "visualActorBounds"), ("actorInvisibleSlot", "visualActorInvisible"),
                             ("actorNameSlot", "visualActorName"), ("armorGetSlot", "getArmor")):
            check(virtual_method(table, profile[slot]) == entries[method], f"unexpected Visual slot for {method}")
    check(virtual_method(profile["localPlayerVtable"], profile["armorGetSlot"]) == entries["getArmor"] and
          native_call(entries["visualActorSpanCall"]) == entries["getActorRegion"] and
          native_call(0x00A825E6) == entries["visualActorSpan"] and read(0x02CBD70A, 3) == b"\xC2\x10\x00" and
          read(0x00A825EB, 9) == b"\x8B\x7D\xAC\x0F\x57\xC9\x8B\x45\xA8" and
          read(entries["visualActorBounds"] + 2, 6) == b"\x8D\x81" + struct.pack("<I", profile["actorBoundsOffset"]) and
          native_call(entries["visualActorName"] + 8) == 0x0270BC10 and read(0x0270BC36, 7) == b"\x83\xC0\x0C\x5D\xC2\x04\x00" and
          native_call(0x028C41EB) == 0x02898B30 and read(entries["visualItemName"], 3) == b"\x8D\x41" + bytes((profile["itemFullNameOffset"],)),
          "unexpected actor span, Actor bounds/name or native equipment label ABI")
    origin = struct.pack("<I", profile["selectionCameraOffset"])
    check(native_call(entries["visualSetupCall"] + 9) == 0x01296A80 and native_call(entries["visualPerspectiveCall"] + 4) == 0x0035F8D0 and
          read(0x0035F94A, 7) == b"\xC7\x45\xD8\x00\x00\x80\xBF" and read(0x01296E8A, 3) == b"\xC2\x08\x00" and
          read(entries["visualCameraStore"], 8) == b"\xF3\x0F\x7E\x83" + origin and
          read(entries["selectionRenderState"] + 1, 8) == b"\xF3\x0F\x10\x87" + origin and
          read(0x01296E32, 7) == b"\x0F\x11\x83" + struct.pack("<I", profile["rendererViewMatrixOffset"]) and
          read(0x01296E5E, 7) == b"\x0F\x11\x83" + struct.pack("<I", profile["rendererProjectionMatrixOffset"]),
          "unexpected relative-world camera origin, matrix stores or perspective convention")
    check(virtual_method(profile["serverLevelVtable"], profile["serverLevelStorageSlot"]) == entries["visualServerStorage"] and
          virtual_method(profile["dbStorageVtable"], profile["dbStorageSnapshotSlot"]) == entries["visualDbSnapshot"] and
          read(entries["visualServerStorage"] + 18, 6) == b"\x8B\x8E" + struct.pack("<I", profile["serverLevelStorageOffset"]) and
          read(entries["visualDbPath"], 3) == b"\x83\xC7" + bytes((profile["dbStoragePathOffset"],)) and
          read(entries["visualDbPath"] + 13, 4) == b"\x83\x7F\x14\x10",
          "unexpected integrated-world DBStorage and save directory field")
    print("Visual: verified actor bounds/name/equipment, native camera matrices and integrated save identity for Waypoints.")

    attack_slot = profile["gameModeAttackSlot"]
    check(virtual_method(profile["gameModeVtable"], attack_slot) == entries["gameModeAttack"] and
          virtual_method(profile["survivalModeVtable"], attack_slot) == entries["survivalAttack"] and
          branch(branch(0x027C8BFC, 0xE9), 0xE9) == entries["gameModeAttack"] and
          read(0x027C5AC3, 3) == b"\xC2\x04\x00" and
          virtual_method(profile["remotePlayerVtable"], profile["actorNameSlot"]) == entries["visualActorName"],
          "unexpected local attack ABI or remote player name slot")
    for table in (profile["localPlayerVtable"], profile["serverPlayerVtable"]):
        check(virtual_method(table, profile["playerDropStackSlot"]) == entries["playerDropStack"] and
              virtual_method(table, profile["creativePlayerSlot"]) == entries["isCreativePlayer"] and
              virtual_method(table, profile["commandPermissionSlot"]) == entries["getCommandPermission"],
              "unexpected drop, Creative or command permission slot")
    use_offset = struct.pack("<I", profile["playerItemUseOffset"])
    check(native_call(0x026DB81D) == 0x0278F380 and read(0x026DB82D, 2) == b"\xB0\x01" and
          read(0x026DB840, 3) == b"\xC2\x08\x00" and read(0x026DB856, 3) == b"\xC2\x08\x00" and
          native_call(entries["playerStartFoodCall"] + 16) == entries["playerStartItemUse"] and
          read(entries["playerItemUseStore"], 9) == b"\x8B\x45\x0C\x89\x86" + use_offset and
          read(entries["playerItemUseTime"], 7) == b"\x8B\x81" + use_offset + b"\xC3" and
          read(0x026E9A36, 3) == b"\xC2\x08\x00", "unexpected authoritative native drop/food use ABI")
    print("Player helpers: verified the common attack, local/server permissions, native drop and food-use timer.")

    for table, type_name, witness, at in (("crystalActorVtable", b"EnderCrystal", "crystalActorConstructor", 2),
                                         ("crystalItemVtable", b"EndCrystalItem", "crystalItemConstructor", 11),
                                         ("bowItemVtable", b"BowItem", "bowItemConstructor", 2)):
        check_primary_vtable(profile[table], type_name)
        check(ptr(entries[witness] + at) == profile[table], f"unexpected {type_name.decode()} constructor vtable")
    local_player = profile["localPlayerVtable"]
    check(virtual_method(local_player, profile["localPlayerSwingSlot"]) == entries["localPlayerSwing"] and
          read(0x00FA6DE3, 1) == b"\xC3" and native_call(0x00FA6D4B) == 0x02695700 and
          virtual_method(local_player, profile["actorNameSlot"]) == entries["visualActorName"] and
          virtual_method(profile["mobVtable"], profile["actorAliveSlot"]) == entries["mobAlive"] and
          virtual_method(profile["crystalActorVtable"], profile["actorTypeSlot"]) == entries["actorType"],
          "unexpected Combat swing, team name or target slots")
    hit_point = profile["hitPointOffset"]
    pick = entries["combatEntityPick"]
    constructor = entries["makeEntityHit"]
    check(native_call(pick + 0x19) == native_call(0x00A82F0B) == constructor and
          native_call(pick + 0x25) == entries["getSolidHit"] and native_call(pick + 0x2C) == 0x00A7E8B0 and
          read(0x00A8311C, 5) == b"\xF3\x0F\x7E\x40" + bytes((hit_point,)) and
          read(constructor + 0x4D, 5) == b"\x66\x0F\xD6\x41" + bytes((hit_point,)) and
          read(constructor + 0x5B, 3) == b"\x89\x41" + bytes((profile["hitActorOffset"],)) and
          read(constructor + 0x90, 8) == b"\xC6\x41" + bytes((profile["hitResultSize"] - 4,)) + b"\x00\x5D\xC2\x10\x00" and
          native_call(profile["solidCursorReturn"] - 5) == entries["regionClip"] and read(0x02CBA80B, 3) == b"\xC2\x24\x00",
          "unexpected Combat hit constructor arguments, native cursor contact or solid ray ABI")
    use_duration = entries["bowUseDurationStore"]
    check(native_call(0x0282BE7F) == 0x028D2C00 and
          read(use_duration, 5) == b"\x68" + struct.pack("<I", profile["bowUseDuration"]) and
          native_call(use_duration + 0x12) == 0x0289C6F0 and
          virtual_method(local_player, profile["playerItemUseSlot"]) == entries["playerItemUseTime"] and
          virtual_method(local_player, profile["actorRotationSlot"]) == entries["setActorRotation"] and
          read(0x0222EE6A, 3) == b"\xC2\x04\x00" and
          branch(branch(0x027C8C2C, 0xE9), 0xE9) == entries["gameModeBuild"],
          "unexpected bow draw duration, heading setter or native block-use dispatch")
    print("Combat: verified the native cursor, swing, team names, bow draw and crystal bindings.")

    chest = profile["chestControllerVtable"]
    manager = profile["chestManagerVtable"]
    container = profile["levelContainerModelVtable"]
    check_primary_vtable(manager, b"ChestContainerManagerController")
    check_primary_vtable(container, b"LevelContainerModel")
    check(ptr(entries["chestManagerVtableStore"] + 2) == manager and
          virtual_method(chest, profile["chestStackSlot"]) == entries["chestStackRead"] and
          virtual_method(chest, profile["chestCanInteractSlot"]) == entries["chestCanInteract"] and
          virtual_method(chest, profile["chestLeaveSlot"]) == entries["chestLeave"] and
          virtual_method(manager, profile["chestManagerStackSlot"]) == entries["chestManagerStack"] and
          virtual_method(container, profile["levelContainerStackSlot"]) == entries["levelContainerStack"],
          "unexpected chest controller, manager or slot model")
    check(read(entries["chestOwnerRead"], 6) == b"\x8B\x8F" + struct.pack("<I", profile["hudModelOffset"]) and
          native_call(0x0350E07E) == entries["screenModelPlayer"] and
          read(entries["screenModelPlayer"], 8) == b"\x8B\x49" + bytes((profile["screenModelClientOffset"],)) + b"\x8B\x01\xFF\x60\x6C" and
          read(0x0350E0D2, 6) == b"\x89\x87" + struct.pack("<I", profile["chestManagerOffset"]) and
          read(0x0350643D, 6) == b"\x8B\xB7" + struct.pack("<I", profile["chestAccessOwnerOffset"]) and
          read(entries["chestLeave"], 8) == b"\xC6\x81" + struct.pack("<I", profile["chestLeaveRequestedOffset"]) + b"\x01\xC3",
          "unexpected chest client ownership, native manager or close flag")
    check(native_call(0x0273F20F) == 0x0272D780 and
          read(0x0272D7D3, 3) == b"\xFF\x50" + bytes((4 * profile["levelContainerStackSlot"],)) and
          read(0x0277738A, 4) == b"\x85\xF6\x78\x30" and read(0x027773A5, 4) == b"\x3B\xF0\x7D\x15" and
          read(0x027773BF, 1) == b"\xB8" and ptr(0x027773C0) == profile["nativeEmptyStack"] and
          read(0x027773BB, 3) == b"\xC2\x04\x00" and read(0x00696997, 3) == b"\xC2\x08\x00" and
          read(ptr(entries["chestCollectionName"] + 3), 16) == b"container_items\0" and
          read(0x0068FBCE, 5) == b"\x68\xFF\xFF\xFF\x7F" and native_call(0x0068FBD3) == entries["chestAutoPlace"] and
          read(0x00697314, 3) == b"\xC2\x0C\x00",
          "unexpected bounds-checked chest lookup or native quick-move arguments")
    print("ChestStealer: verified the client-owned chest screen, bounds-checked slot lookup and native quick move.")

    check(native_call(entries["worldChatSubmit"] + 4) == entries["worldChat"] and
          read(0x00ACC440, 3) == b"\x8B\x4E" + bytes((profile["screenModelClientOffset"],)) and
          read(0x00ACC7EC, 3) == b"\xC2\x04\x00" and read(0x006729BB, 2) == b"\x3C\x01",
          "unexpected native HUD chat call, owner or result ABI")
    for player in (profile["localPlayerVtable"], profile["serverPlayerVtable"]):
        check(virtual_method(player, profile["playerImmobileSlot"]) == entries["playerImmobile"],
              "unexpected native immobility query")
    check(native_call(entries["playerImmobile"] + 3) == 0x0268DFB0 and
          read(0x026E0840, 8) == b"\x8B\x80" + struct.pack("<I", 4 * profile["playerSleepingSlot"]) + b"\xFF\xD0" and
          read(0x026E0851, 1) == b"\xC3", "unexpected Player immobility or sleeping dispatch")
    for name, typ in (("paintingRendererVtable", b"PaintingRenderer"), ("paintingVtable", b"Painting"),
                      ("flyingItemRendererVtable", b"FlyingItemRenderer")):
        check_primary_vtable(profile[name], typ)
    check(virtual_method(profile["paintingRendererVtable"], profile["paintingRenderSlot"]) == entries["paintingRender"] and
          native_call(0x010BF6F8) == entries["renderDataActor"] and read(entries["renderDataActor"], 3) == b"\x8B\x01\xC3" and
          read(0x010BFA1C, 3) == b"\xC2\x08\x00", "unexpected native painting render or ActorRenderData ABI")
    elapsed = entries["flyingItemElapsed"]
    duration = struct.unpack("<f", read(ptr(elapsed + 3), 4))[0]
    render_offset = -profile["flyingItemRendererFrameOffset"]
    check(virtual_method(profile["flyingItemRendererVtable"], profile["flyingItemRenderSlot"]) == entries["flyingItemRender"] and
          read(0x005034B0, 6) == b"\x89\x9D" + struct.pack("<i", render_offset) and
          read(0x00503500, 7) == b"\x66\x0F\x5A\xC0\x0F\x2F\x05" and abs(duration - 0.15) < 0.000001 and
          read(0x0050350B, 10) == b"\xF3\x0F\x11\x85\x54\xFD\xFF\xFF\x0F\x86" and
          0x00503519 + struct.unpack("<i", read(0x00503515, 4))[0] == entries["flyingItemInterp"] and
          read(0x00503648, 8) == b"\xF3\x0F\x10\x8D\x54\xFD\xFF\xFF" and
          read(0x0050384B, 3) == b"\xC2\x14\x00", "unexpected flying-item elapsed time, interpolation or renderer ABI")
    print("Misc: verified the native HUD chat, immobility, painting and flying-item paths.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, help="path to the verified desktop McChinaDev EXE")
    args = parser.parse_args()
    try:
        with args.exe.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            verify(data)
    except (KeyError, ValueError, OSError, struct.error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
