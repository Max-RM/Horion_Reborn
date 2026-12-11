#include "blocks.hpp"

#include <cstdint>

#include "block_tables.inc"
#include "pocket_ext.inc"

namespace {

// kPocketExt is generated in ascending id order, so a binary search is safe
// and keeps large Pocket schematics (many flattened ids above 255) fast.
const char* pocketExtName(int blockId) {
    int lo = 0;
    int hi = kPocketExtCount - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        uint16_t id = kPocketExt[mid].id;
        if (id == static_cast<uint16_t>(blockId)) return kPocketExt[mid].name;
        if (id < blockId) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

}  // namespace

const char* pocketBlockName(int blockId) {
    if (blockId < 0 || blockId > 0xFFFF) return nullptr;
    if (blockId <= 255) return kPocketNames[blockId];
    return pocketExtName(blockId);
}

bool mapAlphaBlock(int blockId, int data, const char** name, int* outData) {
    if (!name || !outData || blockId < 0 || blockId > 255) return false;
    if (data >= 0 && data <= 15) {
        const AlphaSlot& slot = kAlphaExact[blockId * 16 + data];
        if (slot.name != 0xFFFF && slot.name < kNameCount) {
            *name = kNames[slot.name];
            *outData = slot.data;
            return *name != nullptr;
        }
    }
    if (kAlphaFallback[blockId] != 0xFFFF && kAlphaFallback[blockId] < kNameCount) {
        *name = kNames[kAlphaFallback[blockId]];
        *outData = data < 0 ? 0 : data;
        return *name != nullptr;
    }
    if (data > 15) {
        const AlphaSlot& slot = kAlphaExact[blockId * 16 + (data & 15)];
        if (slot.name != 0xFFFF && slot.name < kNameCount) {
            *name = kNames[slot.name];
            *outData = slot.data;
            return *name != nullptr;
        }
    }
    return false;
}

bool isAirBlockId(int blockId) { return blockId == 0; }

bool isWaterBlockId(int blockId) {
    // 8 flowing water, 9 water. 415 (low byte 0x9F) is a bubble column: it only exists inside water.
    return blockId == 8 || blockId == 9 || blockId == 415;
}

bool isLavaBlockId(int blockId) { return blockId == 10 || blockId == 11; }

bool isStructureVoidBlockId(int blockId) { return blockId == 217; }
