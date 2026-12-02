#include "schematic.hpp"

#include "i18n.hpp"
#include "inflate.hpp"
#include "nbt.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <stdexcept>

namespace {

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

bool equalsIgnoreCase(const std::string& text, const char* ascii) {
    size_t i = 0;
    for (; ascii[i] != 0; i++) {
        if (i >= text.size()) return false;
        unsigned char c = static_cast<unsigned char>(text[i]);
        unsigned char d = static_cast<unsigned char>(ascii[i]);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
        if (d >= 'A' && d <= 'Z') d = static_cast<unsigned char>(d - 'A' + 'a');
        if (c != d) return false;
    }
    return i == text.size();
}

BlockPalette paletteFromMaterials(const std::string& materials, bool& unknown) {
    unknown = false;
    if (equalsIgnoreCase(materials, "pocket") || equalsIgnoreCase(materials, "pe") ||
        equalsIgnoreCase(materials, "bedrock")) {
        return BlockPalette::Pocket;
    }
    if (equalsIgnoreCase(materials, "alpha") || equalsIgnoreCase(materials, "classic") ||
        equalsIgnoreCase(materials, "java") || equalsIgnoreCase(materials, "pc")) {
        return BlockPalette::Alpha;
    }
    unknown = true;
    return BlockPalette::Alpha;
}

uint16_t extraIdAt(const std::vector<uint8_t>& extra, size_t index, bool nibble) {
    if (!nibble) return extra[index];
    // Schematic spec: even index is the high nibble, odd index is the low nibble.
    uint8_t packed = extra[index >> 1];
    if ((index & 1u) == 0) return static_cast<uint16_t>((packed >> 4) & 0x0F);
    return static_cast<uint16_t>(packed & 0x0F);
}

}  // namespace

Schematic readSchematicBytes(const uint8_t* data, size_t size) {
    std::vector<uint8_t> raw = decompressContainer(data, size);
    NbtTag root = readNbt(raw.data(), raw.size());

    int64_t width = nbtInt(root, "Width", true);
    int64_t height = nbtInt(root, "Height", true);
    int64_t length = nbtInt(root, "Length", true);
    if (width <= 0 || height <= 0 || length <= 0 || width > 65535 || height > 65535 || length > 65535) {
        fail(tr("Schematic dimensions are invalid", "Некорректный размер схемы"));
    }
    size_t cells = static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(length);
    if (cells == 0 || cells / static_cast<size_t>(width) / static_cast<size_t>(height) != static_cast<size_t>(length)) {
        fail(tr("Schematic dimensions overflow", "Размер схемы слишком большой"));
    }

    const std::vector<uint8_t>* blocks = nbtBytes(root, "Blocks", true);
    if (blocks->size() != cells) fail(tr("Blocks length does not match Width*Height*Length", "Длина массива Blocks не совпадает с Width*Height*Length"));

    const std::vector<uint8_t>* dataArray = nbtBytes(root, "Data", false);
    if (dataArray && dataArray->size() != cells) fail(tr("Data length does not match Width*Height*Length", "Длина массива Data не совпадает с Width*Height*Length"));

    const std::vector<uint8_t>* addBlocks = nbtBytes(root, "AddBlocks", false);
    const std::vector<uint8_t>* add = nbtBytes(root, "Add", false);
    const std::vector<uint8_t>* extra = nullptr;
    bool nibble = false;
    if (addBlocks) {
        if (addBlocks->empty()) {
            // Exporters write an empty array when no id needs a high byte.
        } else if (addBlocks->size() == cells) {
            extra = addBlocks;
        } else if (addBlocks->size() == (cells + 1) / 2) {
            extra = addBlocks;
            nibble = true;
        } else {
            fail(tr("AddBlocks length does not match the schematic", "Длина AddBlocks не совпадает со схемой"));
        }
    } else if (add) {
        if (add->empty()) {
        } else if (add->size() == cells) {
            extra = add;
        } else if (add->size() == (cells + 1) / 2) {
            extra = add;
            nibble = true;
        } else {
            fail(tr("Add length does not match the schematic", "Длина Add не совпадает со схемой"));
        }
    }

    Schematic schematic;
    schematic.width = static_cast<int>(width);
    schematic.height = static_cast<int>(height);
    schematic.length = static_cast<int>(length);
    schematic.blocks.resize(cells);
    schematic.data.resize(cells);
    for (size_t i = 0; i < cells; i++) {
        uint16_t id = (*blocks)[i];
        if (extra) id = static_cast<uint16_t>(id | (extraIdAt(*extra, i, nibble) << 8));
        schematic.blocks[i] = id;
        schematic.data[i] = dataArray ? (*dataArray)[i] : 0;
    }

    const std::string* materials = nbtString(root, "Materials");
    if (!materials) {
        schematic.materialsMissing = true;
        schematic.palette = BlockPalette::Alpha;
    } else {
        schematic.materials = *materials;
        bool unknown = false;
        schematic.palette = paletteFromMaterials(*materials, unknown);
        schematic.materialsUnknown = unknown;
    }
    return schematic;
}

Schematic readSchematicFile(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) fail(tr("Cannot open the schematic file", "Не удалось открыть файл схемы"));
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0) {
        CloseHandle(file);
        fail(tr("Cannot read the file size", "Не удалось узнать размер файла"));
    }
    if (static_cast<uint64_t>(size.QuadPart) > 512ull * 1024ull * 1024ull) {
        CloseHandle(file);
        fail(tr("Schematic file is larger than 512 MB", "Файл схемы больше 512 МБ"));
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size.QuadPart));
    size_t got = 0;
    while (got < bytes.size()) {
        DWORD chunk = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(bytes.size() - got, 1u << 20));
        if (!ReadFile(file, bytes.data() + got, want, &chunk, nullptr)) {
            CloseHandle(file);
            fail(tr("Cannot read the schematic file", "Не удалось прочитать файл схемы"));
        }
        if (chunk == 0) break;
        got += chunk;
    }
    CloseHandle(file);
    if (got != bytes.size()) fail(tr("Schematic file was truncated while reading", "Файл схемы прочитан не до конца"));
    return readSchematicBytes(bytes.data(), bytes.size());
}

void applyPaletteRequest(Schematic& schematic, PaletteRequest request) {
    if (request == PaletteRequest::Alpha) schematic.palette = BlockPalette::Alpha;
    if (request == PaletteRequest::Pocket) schematic.palette = BlockPalette::Pocket;
}
