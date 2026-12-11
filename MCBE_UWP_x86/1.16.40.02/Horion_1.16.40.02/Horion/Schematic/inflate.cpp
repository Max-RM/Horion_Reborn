#include "inflate.hpp"

#include "i18n.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace {

[[noreturn]] void fail(const char* message) {
    throw std::runtime_error(message);
}

uint32_t crcTable[256];
bool crcReady = false;

void initCrc() {
    if (crcReady) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crcTable[i] = c;
    }
    crcReady = true;
}

struct BitReader {
    const uint8_t* p;
    const uint8_t* end;
    uint32_t acc = 0;
    int bits = 0;

    uint32_t get(int n) {
        while (bits < n) {
            if (p >= end) fail("Deflate stream ended early");
            acc |= static_cast<uint32_t>(*p++) << bits;
            bits += 8;
        }
        uint32_t v = acc & ((1u << n) - 1u);
        acc >>= n;
        bits -= n;
        return v;
    }
};

// Canonical Huffman decoder, same counting scheme as the public-domain puff.
struct Huffman {
    int count[16]{};
    int symbol[288]{};

    // Returns >0 if the tree is incomplete (allowed until a missing code is used).
    int construct(const int* lengths, int n) {
        for (int i = 0; i < 16; i++) count[i] = 0;
        for (int i = 0; i < n; i++) {
            if (lengths[i] < 0 || lengths[i] > 15) fail("Invalid Huffman code length");
            count[lengths[i]]++;
        }
        if (count[0] == n) return 0;
        int left = 1;
        for (int len = 1; len <= 15; len++) {
            left <<= 1;
            left -= count[len];
            if (left < 0) fail("Over-subscribed Huffman tree");
        }
        int offs[16]{};
        offs[1] = 0;
        for (int len = 1; len < 15; len++) offs[len + 1] = offs[len] + count[len];
        for (int i = 0; i < n; i++) {
            if (lengths[i] != 0) symbol[offs[lengths[i]]++] = i;
        }
        return left;
    }

    int decode(BitReader& br) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= 15; len++) {
            code |= static_cast<int>(br.get(1));
            int cnt = count[len];
            if (code - cnt < first) return symbol[index + (code - first)];
            index += cnt;
            first += cnt;
            first <<= 1;
            code <<= 1;
        }
        fail("Invalid Huffman code");
    }
};

const int kLenBase[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int kLenExtra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int kDistBase[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
    12289, 16385, 24577};
const int kDistExtra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
const int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

void ensureRoom(std::vector<uint8_t>& out, size_t more) {
    if (more > kMaxUncompressedBytes - out.size()) fail("Uncompressed data exceeds the 64 MiB x86 import budget");
}

void inflateStored(BitReader& br, std::vector<uint8_t>& out) {
    int unused = br.bits & 7;
    if (unused) {
        br.acc >>= unused;
        br.bits -= unused;
    }
    if (br.p + 4 > br.end) fail("Stored block header is truncated");
    uint16_t len = static_cast<uint16_t>(br.p[0] | (br.p[1] << 8));
    uint16_t nlen = static_cast<uint16_t>(br.p[2] | (br.p[3] << 8));
    br.p += 4;
    if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) fail("Stored block length check failed");
    if (br.p + len > br.end) fail("Stored block is truncated");
    ensureRoom(out, len);
    out.insert(out.end(), br.p, br.p + len);
    br.p += len;
    br.acc = 0;
    br.bits = 0;
}

void copyMatch(std::vector<uint8_t>& out, int length, int distance) {
    if (distance <= 0 || static_cast<size_t>(distance) > out.size()) fail("Invalid LZ77 distance");
    ensureRoom(out, static_cast<size_t>(length));
    size_t start = out.size();
    out.resize(start + static_cast<size_t>(length));
    for (int i = 0; i < length; i++) {
        out[start + static_cast<size_t>(i)] = out[start + static_cast<size_t>(i) - static_cast<size_t>(distance)];
    }
}

void inflateCodes(BitReader& br, std::vector<uint8_t>& out, const Huffman& lit, const Huffman& dist) {
    for (;;) {
        int sym = lit.decode(br);
        if (sym < 256) {
            ensureRoom(out, 1);
            out.push_back(static_cast<uint8_t>(sym));
            continue;
        }
        if (sym == 256) return;
        if (sym > 285) fail("Invalid length symbol");
        int len = kLenBase[sym - 257] + static_cast<int>(br.get(kLenExtra[sym - 257]));
        int dsym = dist.decode(br);
        if (dsym < 0 || dsym > 29) fail("Invalid distance symbol");
        int distance = kDistBase[dsym] + static_cast<int>(br.get(kDistExtra[dsym]));
        copyMatch(out, len, distance);
    }
}

void buildFixed(Huffman& lit, Huffman& dist) {
    int lengths[288];
    int i = 0;
    for (; i < 144; i++) lengths[i] = 8;
    for (; i < 256; i++) lengths[i] = 9;
    for (; i < 280; i++) lengths[i] = 7;
    for (; i < 288; i++) lengths[i] = 8;
    lit.construct(lengths, 288);
    int dl[32];
    for (int d = 0; d < 32; d++) dl[d] = 5;
    dist.construct(dl, 32);
}

void buildDynamic(BitReader& br, Huffman& lit, Huffman& dist) {
    int nlit = static_cast<int>(br.get(5)) + 257;
    int ndist = static_cast<int>(br.get(5)) + 1;
    int nlen = static_cast<int>(br.get(4)) + 4;
    if (nlit > 286 || ndist > 32) fail("Dynamic Huffman header is out of range");
    int clen[19]{};
    for (int i = 0; i < nlen; i++) clen[kOrder[i]] = static_cast<int>(br.get(3));
    Huffman cl;
    cl.construct(clen, 19);
    int lengths[288 + 32]{};
    int total = nlit + ndist;
    int filled = 0;
    while (filled < total) {
        int sym = cl.decode(br);
        if (sym < 16) {
            lengths[filled++] = sym;
            continue;
        }
        int rep = 0;
        int value = 0;
        if (sym == 16) {
            if (filled == 0) fail("Repeat code with no previous length");
            value = lengths[filled - 1];
            rep = 3 + static_cast<int>(br.get(2));
        } else if (sym == 17) {
            rep = 3 + static_cast<int>(br.get(3));
        } else if (sym == 18) {
            rep = 11 + static_cast<int>(br.get(7));
        } else {
            fail("Invalid code-length symbol");
        }
        if (filled + rep > total) fail("Code-length repeat runs past the alphabet");
        for (int i = 0; i < rep; i++) lengths[filled++] = value;
    }
    lit.construct(lengths, nlit);
    dist.construct(lengths + nlit, ndist);
}

std::vector<uint8_t> inflateRaw(const uint8_t* data, size_t size, size_t* consumed) {
    BitReader br{data, data + size, 0, 0};
    std::vector<uint8_t> out;
    out.reserve(std::min(size, kMaxUncompressedBytes));
    bool finalBlock = false;
    while (!finalBlock) {
        finalBlock = br.get(1) != 0;
        uint32_t type = br.get(2);
        if (type == 0) {
            inflateStored(br, out);
        } else if (type == 1) {
            Huffman lit, dist;
            buildFixed(lit, dist);
            inflateCodes(br, out, lit, dist);
        } else if (type == 2) {
            Huffman lit, dist;
            buildDynamic(br, lit, dist);
            inflateCodes(br, out, lit, dist);
        } else {
            fail("Reserved deflate block type");
        }
    }
    if (consumed) {
        // Leftover bits belong to the last consumed byte. The next byte is br.p.
        *consumed = static_cast<size_t>(br.p - data);
    }
    return out;
}

bool looksLikeNbt(const uint8_t* data, size_t size) {
    if (size < 3 || data[0] != 0x0A) return false;
    uint16_t nameLen = static_cast<uint16_t>((data[1] << 8) | data[2]);
    return size >= static_cast<size_t>(3 + nameLen);
}

}  // namespace

uint32_t crc32IEEE(const uint8_t* data, size_t size) {
    initCrc();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; i++) {
        c = crcTable[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

std::vector<uint8_t> decompressContainer(const uint8_t* data, size_t size) {
    if (!data || size == 0) fail(tr("Empty file", "Пустой файл"));
    if (size >= 2 && data[0] == 0x1F && data[1] == 0x8B) {
        if (size < 18 || data[2] != 8) fail(tr("Unsupported gzip method", "Неподдерживаемый метод gzip"));
        uint8_t flags = data[3];
        size_t pos = 10;
        if (flags & 0x04) {
            if (pos + 2 > size) fail("Truncated gzip extra field");
            uint16_t xlen = static_cast<uint16_t>(data[pos] | (data[pos + 1] << 8));
            pos += 2u + xlen;
        }
        if (flags & 0x08) {
            while (pos < size && data[pos] != 0) pos++;
            if (pos >= size) fail("Truncated gzip file name");
            pos++;
        }
        if (flags & 0x10) {
            while (pos < size && data[pos] != 0) pos++;
            if (pos >= size) fail("Truncated gzip comment");
            pos++;
        }
        if (flags & 0x02) pos += 2;
        if (pos >= size) fail("Truncated gzip header");
        size_t consumed = 0;
        std::vector<uint8_t> out = inflateRaw(data + pos, size - pos, &consumed);
        pos += consumed;
        if (pos + 8 > size) fail("Truncated gzip trailer");
        uint32_t expectCrc = static_cast<uint32_t>(data[pos] | (data[pos + 1] << 8) |
                                                   (data[pos + 2] << 16) | (data[pos + 3] << 24));
        uint32_t expectSize = static_cast<uint32_t>(data[pos + 4] | (data[pos + 5] << 8) |
                                                    (data[pos + 6] << 16) | (data[pos + 7] << 24));
        if (crc32IEEE(out.data(), out.size()) != expectCrc) fail(tr("Gzip CRC mismatch", "Контрольная сумма gzip не совпала"));
        if ((static_cast<uint32_t>(out.size()) & 0xFFFFFFFFu) != expectSize) fail(tr("Gzip size mismatch", "Размер данных gzip не совпал"));
        return out;
    }
    if (size >= 6 && data[0] == 0x78 && ((static_cast<unsigned>(data[0]) << 8 | data[1]) % 31u) == 0) {
        unsigned cm = data[0] & 0x0Fu;
        if (cm != 8) fail("Unsupported zlib method");
        size_t consumed = 0;
        std::vector<uint8_t> out = inflateRaw(data + 2, size - 2, &consumed);
        return out;
    }
    if (looksLikeNbt(data, size)) {
        return std::vector<uint8_t>(data, data + size);
    }
    fail(tr("Not a gzip, zlib, or uncompressed NBT schematic", "Это не gzip, zlib и не несжатый NBT schematic"));
}
