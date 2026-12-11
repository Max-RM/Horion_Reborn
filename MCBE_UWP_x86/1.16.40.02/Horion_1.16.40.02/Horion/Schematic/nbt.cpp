#include "nbt.hpp"

#include "i18n.hpp"

#include <cstring>
#include <stdexcept>

namespace {

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    std::size_t tags = 0;

    void need(size_t n) const {
        if (static_cast<size_t>(end - p) < n) fail("NBT data ended early");
    }

    uint8_t u8() {
        need(1);
        return *p++;
    }

    uint16_t u16() {
        need(2);
        uint16_t v = static_cast<uint16_t>((p[0] << 8) | p[1]);
        p += 2;
        return v;
    }

    int16_t i16() { return static_cast<int16_t>(u16()); }

    int32_t i32() {
        need(4);
        const uint32_t v = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
                           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
        p += 4;
        return static_cast<int32_t>(v);
    }

    int64_t i64() {
        need(8);
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
        p += 8;
        return static_cast<int64_t>(v);
    }

    float f32() {
        int32_t bits = i32();
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }

    double f64() {
        int64_t bits = i64();
        double d;
        std::memcpy(&d, &bits, 8);
        return d;
    }

    std::string str() {
        uint16_t n = u16();
        need(n);
        std::string s(reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(p) + n);
        p += n;
        return s;
    }

    NbtTag readNamed() {
        NbtType type = static_cast<NbtType>(u8());
        NbtTag tag;
        if (type == NbtType::End) {
            tag.type = NbtType::End;
            return tag;
        }
        std::string name = str();
        tag = readPayload(type);
        tag.name = std::move(name);
        tag.type = type;
        return tag;
    }

    NbtTag readPayload(NbtType type, unsigned depth = 0) {
        if (depth >= 64 || ++tags > 262144) fail("NBT nesting or tag count exceeds the x86 import budget");
        NbtTag tag;
        tag.type = type;
        switch (type) {
        case NbtType::Byte:
            tag.number = static_cast<int8_t>(u8());
            break;
        case NbtType::Short:
            tag.number = i16();
            break;
        case NbtType::Int:
            tag.number = i32();
            break;
        case NbtType::Long:
            tag.number = i64();
            break;
        case NbtType::Float:
            tag.real = f32();
            break;
        case NbtType::Double:
            tag.real = f64();
            break;
        case NbtType::ByteArray: {
            int32_t n = i32();
            if (n < 0) fail("Negative NBT byte-array length");
            need(static_cast<size_t>(n));
            tag.bytes.assign(p, p + n);
            p += n;
            break;
        }
        case NbtType::String:
            tag.text = str();
            break;
        case NbtType::List: {
            tag.listType = static_cast<NbtType>(u8());
            int32_t n = i32();
            if (n < 0) fail("Negative NBT list length");
            if (n > 0 && tag.listType == NbtType::End) fail("NBT list has type END but a non-zero length");
            if (n > 262144) fail("NBT list is too large");
            need(static_cast<size_t>(n));
            tag.children.reserve(static_cast<size_t>(n));
            for (int32_t i = 0; i < n; i++) tag.children.push_back(readPayload(tag.listType, depth + 1));
            break;
        }
        case NbtType::Compound:
            for (;;) {
                uint8_t child = u8();
                if (child == 0) break;
                std::string name = str();
                NbtTag nested = readPayload(static_cast<NbtType>(child), depth + 1);
                nested.type = static_cast<NbtType>(child);
                nested.name = std::move(name);
                tag.children.push_back(std::move(nested));
            }
            break;
        case NbtType::IntArray: {
            int32_t n = i32();
            if (n < 0) fail("Negative NBT int-array length");
            if (static_cast<size_t>(n) > static_cast<size_t>(end - p) / 4) fail("Truncated NBT int array");
            tag.ints.reserve(static_cast<size_t>(n));
            for (int32_t i = 0; i < n; i++) tag.ints.push_back(i32());
            break;
        }
        case NbtType::LongArray: {
            int32_t n = i32();
            if (n < 0) fail("Negative NBT long-array length");
            if (static_cast<size_t>(n) > static_cast<size_t>(end - p) / 8) fail("Truncated NBT long array");
            tag.longs.reserve(static_cast<size_t>(n));
            for (int32_t i = 0; i < n; i++) tag.longs.push_back(i64());
            break;
        }
        case NbtType::End:
            break;
        default:
            fail("Unknown NBT tag type");
        }
        return tag;
    }
};

}  // namespace

NbtTag readNbt(const uint8_t* data, size_t size) {
    if (!data || size == 0) fail("Empty NBT");
    Reader r{data, data + size};
    NbtTag root = r.readNamed();
    if (root.type != NbtType::Compound) fail(tr("NBT root is not a compound", "Корень NBT не является compound"));
    return root;
}

const NbtTag* nbtFind(const NbtTag& compound, const char* name) {
    for (const NbtTag& child : compound.children) {
        if (child.name == name) return &child;
    }
    return nullptr;
}

int64_t nbtInt(const NbtTag& compound, const char* name, bool required) {
    const NbtTag* tag = nbtFind(compound, name);
    if (!tag) {
        if (required) fail(std::string(tr("Missing NBT tag: ", "Нет тега NBT: ")) + name);
        return 0;
    }
    switch (tag->type) {
    case NbtType::Byte:
    case NbtType::Short:
    case NbtType::Int:
    case NbtType::Long:
        return tag->number;
    default:
        fail("NBT numeric tag has the wrong type");
    }
}

const std::vector<uint8_t>* nbtBytes(const NbtTag& compound, const char* name, bool required) {
    const NbtTag* tag = nbtFind(compound, name);
    if (!tag) {
        if (required) fail(std::string(tr("Missing NBT tag: ", "Нет тега NBT: ")) + name);
        return nullptr;
    }
    if (tag->type != NbtType::ByteArray) fail("NBT tag is not a byte array");
    return &tag->bytes;
}

const std::string* nbtString(const NbtTag& compound, const char* name) {
    const NbtTag* tag = nbtFind(compound, name);
    if (!tag) return nullptr;
    if (tag->type != NbtType::String) fail("NBT tag is not a string");
    return &tag->text;
}
