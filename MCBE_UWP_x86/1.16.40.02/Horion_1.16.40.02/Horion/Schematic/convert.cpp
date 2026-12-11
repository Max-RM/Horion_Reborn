#include "convert.hpp"
#include <stdexcept>

#include "blocks.hpp"
#include "i18n.hpp"

#include <cstring>

namespace {

bool sameName(const char* name, const char* expected) {
    return name && std::strcmp(name, expected) == 0;
}

bool endsWith(const char* name, const char* suffix) {
    if (!name || !suffix) return false;
    size_t n = std::strlen(name);
    size_t s = std::strlen(suffix);
    if (n < s) return false;
    return std::strcmp(name + (n - s), suffix) == 0;
}

bool fallingName(const char* name) {
    if (!name) return false;
    return sameName(name, "sand") || sameName(name, "gravel") || sameName(name, "anvil") ||
           sameName(name, "dragon_egg") || sameName(name, "concretePowder") || sameName(name, "concrete_powder") ||
           sameName(name, "scaffolding") || sameName(name, "pointed_dripstone") || sameName(name, "suspicious_sand") ||
           sameName(name, "suspicious_gravel");
}

bool pistonName(const char* name) {
    return sameName(name, "piston") || sameName(name, "sticky_piston") || sameName(name, "pistonArmCollision") ||
           sameName(name, "sticky_piston_arm_collision");
}

bool redstonePowerName(const char* name) {
    return sameName(name, "redstone_torch") || sameName(name, "unlit_redstone_torch") ||
           sameName(name, "redstone_block");
}

// Blocks that pop if the block under them is not there yet, plus redstone dust.
bool supportName(const char* name) {
    if (!name || redstonePowerName(name)) return false;
    if (sameName(name, "redstone_wire") || sameName(name, "torch") || sameName(name, "rail") ||
        sameName(name, "golden_rail") || sameName(name, "detector_rail") || sameName(name, "activator_rail") ||
        sameName(name, "ladder") || sameName(name, "vine") || sameName(name, "snow_layer") ||
        sameName(name, "carpet") || sameName(name, "sapling") || sameName(name, "lever") ||
        sameName(name, "flower_pot") || sameName(name, "waterlily") || sameName(name, "tripWire") ||
        sameName(name, "tripwire") || sameName(name, "tripwire_hook") || sameName(name, "deadbush") ||
        sameName(name, "tallgrass") || sameName(name, "yellow_flower") || sameName(name, "red_flower") ||
        sameName(name, "brown_mushroom") || sameName(name, "red_mushroom") || sameName(name, "reeds") ||
        sameName(name, "wheat") || sameName(name, "wooden_button") || sameName(name, "stone_button") ||
        sameName(name, "wooden_pressure_plate") || sameName(name, "stone_pressure_plate") ||
        sameName(name, "light_weighted_pressure_plate") || sameName(name, "heavy_weighted_pressure_plate")) {
        return true;
    }
    return endsWith(name, "_torch") || endsWith(name, "_rail") || endsWith(name, "_carpet") ||
           endsWith(name, "_button") || endsWith(name, "_pressure_plate") || endsWith(name, "_sign");
}

// Bedrock sea pickle: 0–3 are in water, 4–7 are the same counts without water, 8+ behaves as 0.
// Schematics often store the wet values even where the build is dry, and the command then floods.
// The default dries them: 0→4, 1→5, 2→6, 3→7. Water off does the same, so a pickle cannot spread water.
int seaPickleData(int data, bool includeWater, bool dryWaterlogged) {
    if (data < 0) data = 0;
    if (data > 255) data = 255;
    if (data >= 8) data = 0;
    if (data <= 3 && (dryWaterlogged || !includeWater)) data += 4;
    return data;
}

// Schematic 0 is down and 1 is up. A Bedrock command with those numbers faces
// the other way on Y, so the two values are swapped. Facing 2–5 stays.
int observerData(int data) {
    int facing = data & 7;
    if (facing == 0) facing = 1;
    else if (facing == 1) facing = 0;
    return (data & ~7) | facing;
}

void appendInt(std::string& out, int64_t value) {
    if (value == 0) {
        out.push_back('0');
        return;
    }
    if (value < 0) {
        out.push_back('-');
        value = -value;
    }
    char tmp[32];
    int n = 0;
    uint64_t u = static_cast<uint64_t>(value);
    while (u > 0) {
        tmp[n++] = static_cast<char>('0' + (u % 10));
        u /= 10;
    }
    while (n > 0) out.push_back(tmp[--n]);
}

void appendCoord(std::string& out, int local, bool relative, int64_t origin) {
    int64_t value = origin + static_cast<int64_t>(local);
    if (relative) {
        out.push_back('~');
        if (value != 0) appendInt(out, value);
        return;
    }
    appendInt(out, value);
}

void appendPos(std::string& out, int x, int y, int z, const ConvertOptions& opt) {
    appendCoord(out, x, opt.relative, opt.originX);
    out.push_back(' ');
    appendCoord(out, y, opt.relative, opt.originY);
    out.push_back(' ');
    appendCoord(out, z, opt.relative, opt.originZ);
}

struct Box {
    int x0, y0, z0, x1, y1, z1;
};

int64_t boxVolume(const Box& box) {
    return static_cast<int64_t>(box.x1 - box.x0 + 1) * static_cast<int64_t>(box.y1 - box.y0 + 1) *
           static_cast<int64_t>(box.z1 - box.z0 + 1);
}

const int kPerm[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};

class Grid {
public:
    Grid(const Schematic& schematic, const ConvertOptions& options) : sch(schematic), opt(options) {
        const size_t n = sch.cellCount();
        nameOf.assign(n, 0);
        dataOf.assign(n, 0);
        visited.assign(n, 0);
        holeAir.assign(n, 0);
        phase.assign(n, kPassNormal);
        names.push_back(nullptr);
        for (int y = 0; y < sch.height; y++) {
            for (int z = 0; z < sch.length; z++) {
                for (int x = 0; x < sch.width; x++) {
                    size_t i = sch.index(x, y, z);
                    consider(i, sch.blocks[i], sch.data[i]);
                }
            }
        }
    }

    ConvertResult run() {
        ConvertResult result;
        result.skippedAir = skippedAir;
        result.skippedWater = skippedWater;
        result.skippedLava = skippedLava;
        result.skippedVoid = skippedVoid;
        result.skippedUnmapped = skippedUnmapped;
        result.unmappedIds = unmappedIds;
        for (uint16_t name : nameOf) {
            if (name != 0) result.placed++;
        }
        for (pass = kPassNormal; pass <= kPassFluid; ++pass) {
            if (opt.optimize) emitOptimized(result);
            else emitPlain(result);
        }
        return result;
    }

private:
    const Schematic& sch;
    const ConvertOptions& opt;
    std::vector<uint16_t> nameOf;
    std::vector<uint8_t> dataOf;
    std::vector<uint8_t> visited;
    std::vector<uint8_t> holeAir;
    std::vector<uint8_t> phase;
    uint8_t pass = kPassNormal;

    static constexpr uint8_t kPassNormal = 0;
    static constexpr uint8_t kPassSupport = 1;
    static constexpr uint8_t kPassRedstone = 2;
    static constexpr uint8_t kPassPiston = 3;
    static constexpr uint8_t kPassFalling = 4;
    static constexpr uint8_t kPassFluid = 5;

    uint8_t phaseOf(int id, const char* name, int data) const {
        if ((isWaterBlockId(id) && opt.includeWater) || (isLavaBlockId(id) && opt.includeLava)) return kPassFluid;
        if (sameName(name, "sea_pickle") && data <= 3) return kPassFluid;
        if (fallingName(name)) return kPassFalling;
        if (pistonName(name)) return kPassPiston;
        if (redstonePowerName(name)) return kPassRedstone;
        if (supportName(name)) return kPassSupport;
        return kPassNormal;
    }

    bool blocksThisPass(size_t index) const {
        if (holeAir[index]) return pass == kPassNormal;
        if (nameOf[index] == 0) return false;
        return phase[index] == pass;
    }
    std::vector<const char*> names;
    int skippedAir = 0;
    int skippedWater = 0;
    int skippedLava = 0;
    int skippedVoid = 0;
    int skippedUnmapped = 0;
    std::vector<int> unmappedIds;

    void rememberUnmapped(int id) {
        skippedUnmapped++;
        for (int known : unmappedIds) {
            if (known == id) return;
        }
        unmappedIds.push_back(id);
    }

    uint16_t intern(const char* name) {
        for (size_t i = 1; i < names.size(); i++) {
            if (names[i] == name) return static_cast<uint16_t>(i);
        }
        names.push_back(name);
        return static_cast<uint16_t>(names.size() - 1);
    }

    void consider(size_t index, int id, int data) {
        if (isAirBlockId(id) && !opt.includeAir) {
            skippedAir++;
            holeAir[index] = 1;
            return;
        }
        if (isWaterBlockId(id) && !opt.includeWater) {
            skippedWater++;
            return;
        }
        if (isLavaBlockId(id) && !opt.includeLava) {
            skippedLava++;
            return;
        }
        if (isStructureVoidBlockId(id) && !opt.includeStructureVoid) {
            skippedVoid++;
            return;
        }
        const char* name = nullptr;
        int outData = data;
        if (sch.palette == BlockPalette::Pocket) {
            name = pocketBlockName(id);
        } else if (!mapAlphaBlock(id, data, &name, &outData)) {
            name = nullptr;
        }
        if (!name) {
            rememberUnmapped(id);
            return;
        }
        if (sameName(name, "bubble_column")) {
            if (!opt.includeWater) {
                skippedWater++;
                return;
            }
            // A bubble column command does not place the water it needs, so the cell becomes water.
            name = pocketBlockName(9);
            outData = 0;
        }
        if (sameName(name, "sea_pickle")) outData = seaPickleData(outData, opt.includeWater, opt.dryWaterlogged);
        if (sameName(name, "observer")) outData = observerData(outData);
        if (outData < 0 || outData > 255) {
            rememberUnmapped(id);
            return;
        }
        nameOf[index] = intern(name);
        dataOf[index] = static_cast<uint8_t>(outData);
        phase[index] = phaseOf(id, name, outData);
    }

    bool same(int x, int y, int z, uint16_t name, uint8_t data) const {
        if (x < 0 || y < 0 || z < 0 || x >= sch.width || y >= sch.height || z >= sch.length) return false;
        size_t i = sch.index(x, y, z);
        return !visited[i] && nameOf[i] == name && dataOf[i] == data;
    }

    Box grow(int x, int y, int z, int perm) const {
        uint16_t name = nameOf[sch.index(x, y, z)];
        uint8_t data = dataOf[sch.index(x, y, z)];
        int x1 = x, y1 = y, z1 = z;
        for (int step = 0; step < 3; step++) {
            int axis = kPerm[perm][step];
            for (;;) {
                int nx = x1, ny = y1, nz = z1;
                if (axis == 0) nx++;
                else if (axis == 1) ny++;
                else nz++;
                if (nx >= sch.width || ny >= sch.height || nz >= sch.length) break;
                bool ok = true;
                if (axis == 0) {
                    for (int yy = y; yy <= y1 && ok; yy++) {
                        for (int zz = z; zz <= z1; zz++) {
                            if (!same(nx, yy, zz, name, data)) {
                                ok = false;
                                break;
                            }
                        }
                    }
                } else if (axis == 1) {
                    for (int xx = x; xx <= x1 && ok; xx++) {
                        for (int zz = z; zz <= z1; zz++) {
                            if (!same(xx, ny, zz, name, data)) {
                                ok = false;
                                break;
                            }
                        }
                    }
                } else {
                    for (int xx = x; xx <= x1 && ok; xx++) {
                        for (int yy = y; yy <= y1; yy++) {
                            if (!same(xx, yy, nz, name, data)) {
                                ok = false;
                                break;
                            }
                        }
                    }
                }
                if (!ok) break;
                x1 = nx;
                y1 = ny;
                z1 = nz;
            }
        }
        return Box{x, y, z, x1, y1, z1};
    }

    void mark(const Box& box) {
        for (int y = box.y0; y <= box.y1; y++) {
            for (int z = box.z0; z <= box.z1; z++) {
                for (int x = box.x0; x <= box.x1; x++) visited[sch.index(x, y, z)] = 1;
            }
        }
    }

    void emitBox(ConvertResult& result, const Box& box, const char* name, int data) {
        if (result.commands >= opt.maxCommands) throw std::runtime_error("The schematic exceeds the x86 command buffer. Try Schematic optimize.");
        std::string line;
        if (opt.leadingSlash) line.push_back('/');
        bool single = box.x0 == box.x1 && box.y0 == box.y1 && box.z0 == box.z1;
        if (single) {
            line += "setblock ";
            appendPos(line, box.x0, box.y0, box.z0, opt);
        } else {
            line += "fill ";
            appendPos(line, box.x0, box.y0, box.z0, opt);
            line.push_back(' ');
            appendPos(line, box.x1, box.y1, box.z1, opt);
        }
        line.push_back(' ');
        line += name;
        // sea_pickle data 0 is waterlogged. Never drop the number for this block.
        if (data != 0 || sameName(name, "sea_pickle")) {
            line.push_back(' ');
            appendInt(line, data);
        }
        line.push_back('\n');
        result.text += line;
        result.commands++;
    }

    void emitPlain(ConvertResult& result) {
        for (int y = 0; y < sch.height; y++) {
            for (int z = 0; z < sch.length; z++) {
                for (int x = 0; x < sch.width; x++) {
                    size_t i = sch.index(x, y, z);
                    if (!blocksThisPass(i) || nameOf[i] == 0) continue;
                    emitBox(result, Box{x, y, z, x, y, z}, names[nameOf[i]], dataOf[i]);
                }
            }
        }
    }

    bool overpaintForbidden(const Box& box, uint16_t name, uint8_t data) const {
        for (int y = box.y0; y <= box.y1; y++) {
            for (int z = box.z0; z <= box.z1; z++) {
                for (int x = box.x0; x <= box.x1; x++) {
                    size_t i = sch.index(x, y, z);
                    if (!blocksThisPass(i) && !(holeAir[i] && pass == kPassNormal)) return true;
                    if (visited[i] && (nameOf[i] != name || dataOf[i] != data)) return true;
                }
            }
        }
        return false;
    }

    void markFinal(const Box& box, uint16_t name, uint8_t data) {
        for (int y = box.y0; y <= box.y1; y++) {
            for (int z = box.z0; z <= box.z1; z++) {
                for (int x = box.x0; x <= box.x1; x++) {
                    size_t i = sch.index(x, y, z);
                    if (nameOf[i] == name && dataOf[i] == data) {
                        visited[i] = 1;
                    } else if (holeAir[i] && pass == kPassNormal) {
                        nameOf[i] = intern(pocketBlockName(0));
                        dataOf[i] = 0;
                        holeAir[i] = 0;
                    }
                }
            }
        }
    }

    // One fill may cover a later inclusion. It may not cover a hole (a cell we
    // must not write) or a cell already finished as a different block.
    bool findOverpaint(Box& box, uint16_t& name, uint8_t& data) const {
        std::vector<int> slot(names.size() * 256, -1);
        struct Span {
            uint16_t name;
            uint8_t data;
            int x0, y0, z0, x1, y1, z1;
        };
        std::vector<Span> spans;
        bool any = false;
        for (int y = 0; y < sch.height; y++) {
            for (int z = 0; z < sch.length; z++) {
                for (int x = 0; x < sch.width; x++) {
                    size_t i = sch.index(x, y, z);
                    if (visited[i] || nameOf[i] == 0 || phase[i] != pass) continue;
                    any = true;
                    size_t key = static_cast<size_t>(nameOf[i]) * 256u + dataOf[i];
                    int id = slot[key];
                    if (id < 0) {
                        slot[key] = static_cast<int>(spans.size());
                        spans.push_back(Span{nameOf[i], dataOf[i], x, y, z, x, y, z});
                    } else {
                        Span& span = spans[static_cast<size_t>(id)];
                        if (x < span.x0) span.x0 = x;
                        if (y < span.y0) span.y0 = y;
                        if (z < span.z0) span.z0 = z;
                        if (x > span.x1) span.x1 = x;
                        if (y > span.y1) span.y1 = y;
                        if (z > span.z1) span.z1 = z;
                    }
                }
            }
        }
        if (!any) return false;
        bool found = false;
        int64_t bestVolume = 0;
        for (const Span& span : spans) {
            Box candidate{span.x0, span.y0, span.z0, span.x1, span.y1, span.z1};
            if (overpaintForbidden(candidate, span.name, span.data)) continue;
            int64_t volume = boxVolume(candidate);
            int64_t own = 0;
            for (int y = candidate.y0; y <= candidate.y1; y++) {
                for (int z = candidate.z0; z <= candidate.z1; z++) {
                    for (int x = candidate.x0; x <= candidate.x1; x++) {
                        size_t i = sch.index(x, y, z);
                        if (nameOf[i] == span.name && dataOf[i] == span.data) own++;
                    }
                }
            }
            // A few corner blocks must not paint the whole schematic and then
            // force an air command for every gap. A real shell still qualifies:
            // its own cells are a noticeable share of the box.
            if (own * 20 < volume * 3) continue;
            if (!found || volume > bestVolume) {
                found = true;
                bestVolume = volume;
                box = candidate;
                name = span.name;
                data = span.data;
            }
        }
        return found;
    }

    void emitGreedy(ConvertResult& result) {
        for (int y = 0; y < sch.height; y++) {
            for (int z = 0; z < sch.length; z++) {
                for (int x = 0; x < sch.width; x++) {
                    size_t i = sch.index(x, y, z);
                    if (visited[i] || nameOf[i] == 0 || phase[i] != pass) continue;
                    Box best = grow(x, y, z, 0);
                    int64_t bestVol = boxVolume(best);
                    for (int perm = 1; perm < 6; perm++) {
                        Box candidate = grow(x, y, z, perm);
                        int64_t vol = boxVolume(candidate);
                        if (vol > bestVol) {
                            best = candidate;
                            bestVol = vol;
                        }
                    }
                    mark(best);
                    emitBox(result, best, names[nameOf[i]], dataOf[i]);
                }
            }
        }
    }

    void emitOptimized(ConvertResult& result) {
        Box box{};
        uint16_t name = 0;
        uint8_t data = 0;
        while (findOverpaint(box, name, data)) {
            emitBox(result, box, names[name], data);
            markFinal(box, name, data);
        }
        emitGreedy(result);
    }
};

std::string joinIds(const std::vector<int>& ids) {
    std::string out;
    for (size_t i = 0; i < ids.size(); i++) {
        if (i) out += ", ";
        appendInt(out, ids[i]);
    }
    return out;
}

}  // namespace

ConvertResult convertSchematic(const Schematic& schematic, const ConvertOptions& options) {
    return Grid(schematic, options).run();
}

std::string formatStatusRu(const Schematic& schematic, const ConvertResult& result, const ConvertOptions& options) {
    std::string text;
    appendInt(text, schematic.width);
    text += " x ";
    appendInt(text, schematic.height);
    text += " x ";
    appendInt(text, schematic.length);
    text += schematic.palette == BlockPalette::Pocket ? " · Pocket" : " · Alpha";
    if (!schematic.materials.empty()) {
        text += " (";
        text += schematic.materials;
        text += ")";
    }
    text += uiRussian() ? " · блоков " : " · blocks ";
    appendInt(text, result.placed);
    text += uiRussian() ? " · команд и строк " : " · commands and lines ";
    appendInt(text, result.commands);
    text += options.optimize ? " · fill" : " · setblock";
    text += options.relative ? tr(" · relative", " · относительные") : tr(" · absolute", " · абсолютные");
    if (result.skippedUnmapped > 0) {
        text += tr(" · unknown IDs: ", " · неизвестные ID: ");
        text += joinIds(result.unmappedIds);
        text += " (";
        appendInt(text, result.skippedUnmapped);
        text += ")";
    }
    if (schematic.materialsMissing) text += tr(" · no Materials tag, using Alpha", " · в файле нет Materials, взята Alpha");
    else if (schematic.materialsUnknown) text += tr(" · unknown Materials, using Alpha", " · неизвестный Materials, взята Alpha");
    return text;
}
