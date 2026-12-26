// From VBoyColor (GPL-3.0), changed for EmuCoreD: see TileColorPack.h.

#include "TileColorPack.h"

#include <algorithm>
#include <cstring>
#include <zlib.h>

namespace
{
    constexpr char kPackMagicV1[8] = {'V', 'B', 'G', 'O', 'C', 'P', '0', '1'};
    constexpr char kPackMagicV2[8] = {'V', 'B', 'G', 'O', 'C', 'P', '0', '2'};         // + per-layer colors
    constexpr char kPackMagic[8] = {'V', 'B', 'G', 'O', 'C', 'P', '0', '3'};           // + per-palette colors, map cells
    constexpr char kContextMagic[8] = {'V', 'B', 'G', 'O', 'C', 'T', 'X', '1'};        // then, each optional: context variants
    constexpr char kLayerBoundMagic[8] = {'V', 'B', 'G', 'O', 'C', 'T', 'X', 'L'};     // which of them are layer-bound
    constexpr char kLayerBoundWideMagic[8] = {'V', 'B', 'G', 'O', 'C', 'T', 'X', 'W'}; // (the same, past 64 groups)
    constexpr char kAmbiguousMagic[8] = {'V', 'B', 'G', 'O', 'A', 'M', 'B', '1'};      // tiles painted two ways
    constexpr char kEyeTilesMagic[8] = {'V', 'B', 'G', 'O', 'E', 'Y', 'T', '1'};       // tiles of the right eye
    constexpr char kRomMagic[8] = {'V', 'B', 'G', 'O', 'R', 'O', 'M', '1'};            // the last 16 bytes: + CRC-32, size

    uint32_t ReadLe32(const uint8_t *p)
    {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    }
    uint64_t ReadLe64(const uint8_t *p)
    {
        uint64_t v;
        std::memcpy(&v, p, 8);
        return v;
    }
} // namespace

void TileColorPack::Clear()
{
    *this = TileColorPack{};
}

const TileColorPack::Tile *TileColorPack::Find(uint32_t hash) const
{
    const auto it = m_tiles.find(hash);
    return it == m_tiles.end() ? nullptr : &it->second;
}

bool TileColorPack::RomOf(const std::vector<uint8_t> &packBytes, uint32_t &crc, uint32_t &size)
{
    crc = size = 0;
    if (packBytes.size() < 12 + 16 || std::memcmp(&packBytes[packBytes.size() - 16], kRomMagic, 8) != 0)
        return false;
    crc = ReadLe32(&packBytes[packBytes.size() - 8]);
    size = ReadLe32(&packBytes[packBytes.size() - 4]);
    return true;
}

uint32_t TileColorPack::Crc32(const uint8_t *data, size_t size)
{
    return static_cast<uint32_t>(crc32(0, data, static_cast<uInt>(size)));
}

bool TileColorPack::Deserialize(const std::vector<uint8_t> &bytes)
{
    Clear();
    constexpr size_t kTileBytes = 8 + 64 * 3;
    if (bytes.size() < 12)
        return false;
    const int version = std::memcmp(bytes.data(), kPackMagic, 8) == 0     ? 3
                        : std::memcmp(bytes.data(), kPackMagicV2, 8) == 0 ? 2
                        : std::memcmp(bytes.data(), kPackMagicV1, 8) == 0 ? 1
                                                                          : 0;
    if (!version)
        return false;
    RomOf(bytes, m_romCrc, m_romSize);
    size_t offset = 8;
    auto have = [&](size_t n) { return bytes.size() >= offset + n; };
    auto readTile = [&](Tile &tile) {
        tile.mask = ReadLe64(&bytes[offset]);
        std::memcpy(tile.rgb, &bytes[offset + 8], sizeof(tile.rgb));
        offset += kTileBytes;
    };
    const uint32_t count = ReadLe32(&bytes[offset]);
    offset += 4;
    if (!have(static_cast<size_t>(count) * (4 + kTileBytes)))
        return false;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t hash = ReadLe32(&bytes[offset]);
        offset += 4;
        readTile(m_tiles[hash]);
    }
    auto readVariants = [&](std::unordered_map<uint64_t, Tile> &into, unsigned bits) {
        if (!have(4))
            return false;
        const uint32_t n = ReadLe32(&bytes[offset]);
        offset += 4;
        if (!have(static_cast<size_t>(n) * (8 + kTileBytes)))
            return false;
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint64_t key = (static_cast<uint64_t>(ReadLe32(&bytes[offset])) << bits) | ReadLe32(&bytes[offset + 4]);
            offset += 8;
            readTile(into[key]);
        }
        return true;
    };
    if (version >= 2 && have(4))
    {
        if (!readVariants(m_layerTiles, 5))
            return false;
        if (have(4))
        {
            const uint32_t left = ReadLe32(&bytes[offset]);
            offset += 4;
            if (!have(static_cast<size_t>(left) * 12))
                return false;
            offset += static_cast<size_t>(left) * 12; // (pixels left uncolored on purpose: only the painter needs them)
        }
    }
    if (version >= 3)
    {
        if (!readVariants(m_paletteTiles, 2) || !have(4))
            return false;
        const uint32_t cellCount = ReadLe32(&bytes[offset]);
        offset += 4;
        constexpr size_t kCellBytes = 2 + 2 + 4 + 8 + 8 + 64 * 3;
        if (!have(static_cast<size_t>(cellCount) * kCellBytes))
            return false;
        m_cellTiles.resize(cellCount);
        for (CellTile &cell : m_cellTiles)
        {
            const uint8_t *p = &bytes[offset];
            cell.cell = static_cast<uint16_t>(p[0] | (p[1] << 8));
            cell.palette = static_cast<uint8_t>(p[2] & 3);
            cell.hash = ReadLe32(p + 4);
            cell.mask = ReadLe64(p + 8);
            cell.keep = ReadLe64(p + 16);
            std::memcpy(cell.rgb, p + 24, sizeof(cell.rgb));
            offset += kCellBytes;
        }
        if (have(4))
        {
            m_referenceLevel = static_cast<uint8_t>(std::min<uint32_t>(63, std::max<uint32_t>(1, ReadLe32(&bytes[offset]))));
            offset += 4;
        }
        std::sort(m_cellTiles.begin(), m_cellTiles.end(), [](const CellTile &a, const CellTile &b) {
            return a.cell != b.cell ? a.cell < b.cell : a.palette != b.palette ? a.palette < b.palette : a.hash < b.hash;
        });
        // Context variants (optional; a damaged block is dropped, the rest stays).
        if (have(12) && std::memcmp(&bytes[offset], kContextMagic, 8) == 0)
        {
            offset += 8;
            std::vector<std::vector<uint32_t>> groups;
            std::vector<ContextTile> tiles;
            bool ok = true;
            const uint32_t groupCount = ReadLe32(&bytes[offset]);
            offset += 4;
            for (uint32_t g = 0; ok && g < groupCount && g < kMaxContextGroups; ++g)
            {
                ok = have(4);
                const uint32_t n = ok ? ReadLe32(&bytes[offset]) : 0;
                offset += 4;
                ok = ok && have(static_cast<size_t>(n) * 4);
                std::vector<uint32_t> markers;
                for (uint32_t i = 0; ok && i < n; ++i, offset += 4)
                    markers.push_back(ReadLe32(&bytes[offset]));
                groups.push_back(std::move(markers));
            }
            ok = ok && groupCount <= kMaxContextGroups && have(4);
            const uint32_t tileCount = ok ? ReadLe32(&bytes[offset]) : 0;
            offset += 4;
            ok = ok && have(static_cast<size_t>(tileCount) * (8 + kTileBytes));
            for (uint32_t i = 0; ok && i < tileCount; ++i)
            {
                ContextTile c;
                c.hash = ReadLe32(&bytes[offset]);
                c.group = ReadLe32(&bytes[offset + 4]);
                offset += 8;
                readTile(c.tile);
                ok = c.group < groups.size();
                tiles.push_back(c);
            }
            if (ok)
            {
                m_contextGroups = std::move(groups);
                m_contextTiles = std::move(tiles);
                if (have(16) && std::memcmp(&bytes[offset], kLayerBoundMagic, 8) == 0)
                {
                    const uint64_t bits = ReadLe64(&bytes[offset + 8]);
                    offset += 16;
                    m_contextLayerBound.w[0] = m_contextGroups.size() >= 64 ? bits : bits & ((1ull << m_contextGroups.size()) - 1);
                }
                else if (have(8 + 8 * ContextGroupBits::kWords) && std::memcmp(&bytes[offset], kLayerBoundWideMagic, 8) == 0)
                {
                    for (size_t i = 0; i < ContextGroupBits::kWords; ++i)
                        m_contextLayerBound.w[i] = ReadLe64(&bytes[offset + 8 + i * 8]);
                    offset += 8 + 8 * ContextGroupBits::kWords;
                    for (size_t g = m_contextGroups.size(); g < kMaxContextGroups; ++g)
                        m_contextLayerBound.w[g >> 6] &= ~(1ull << (g & 63));
                }
            }
        }
        if (have(12) && std::memcmp(&bytes[offset], kAmbiguousMagic, 8) == 0)
        {
            const uint32_t n = ReadLe32(&bytes[offset + 8]);
            offset += 12;
            for (uint32_t i = 0; i < n && have(4); ++i, offset += 4)
                m_ambiguous.insert(ReadLe32(&bytes[offset]));
        }
        if (have(12) && std::memcmp(&bytes[offset], kEyeTilesMagic, 8) == 0)
        {
            const uint32_t n = ReadLe32(&bytes[offset + 8]);
            offset += 12;
            for (uint32_t i = 0; i < n && have(12); ++i, offset += 12)
                m_eyeTiles[ReadLe32(&bytes[offset])] = ReadLe64(&bytes[offset + 4]);
        }
    }
    return true;
}
