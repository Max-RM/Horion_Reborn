#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Classic MCEdit / WorldEdit .schematic (gzip NBT, or zlib, or raw NBT).
// Width is X, Height is Y, Length is Z.
// Index: x + z * Width + y * Width * Length.
inline constexpr std::uint64_t maxSchematicFileSize = 64ull * 1024 * 1024;

enum class BlockPalette {
    Alpha,   // Java Edition numeric ids
    Pocket   // Bedrock / Pocket Edition numeric ids
};

enum class PaletteRequest {
    Auto,
    Alpha,
    Pocket
};

struct Schematic {
    int width = 0;
    int height = 0;
    int length = 0;
    std::string materials;
    bool materialsMissing = false;
    bool materialsUnknown = false;
    BlockPalette palette = BlockPalette::Alpha;
    std::vector<uint16_t> blocks;
    std::vector<uint8_t> data;

    size_t cellCount() const { return blocks.size(); }

    size_t index(int x, int y, int z) const {
        return static_cast<size_t>(x) + static_cast<size_t>(z) * static_cast<size_t>(width) +
               static_cast<size_t>(y) * static_cast<size_t>(width) * static_cast<size_t>(length);
    }
};

Schematic readSchematicBytes(const uint8_t* data, size_t size);
Schematic readSchematicFile(const std::wstring& path);

// Reinterpret block ids with an explicit palette. Auto keeps the file's choice.
void applyPaletteRequest(Schematic& schematic, PaletteRequest request);
