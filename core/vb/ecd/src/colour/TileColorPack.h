#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// From VBoyColor (GPL-3.0). Changed for EmuCoreD: only what reads a pack; making one from paintings is not here.
//
// A color pack: painted colors for single 8x8 tiles of one game, keyed by the tile's content hash (tile_tags.h), so a
// tile gets its colors wherever the game draws it. The most specific entry wins:
//  1. Map cell: a background tile at one fixed spot of the map, with colors for its transparent pixels too ("fills").
//  2. Context: a tile several characters share, in the colors of the one whose "marker" tiles were drawn nearby.
//  3. Palette: the tile shown in one of the 4 palettes.
//  4. Layer (world) that draws it.
//  5. The tile itself.

// A set of context groups, one bit each (see TileColorPack::ContextGroups).
struct ContextGroupBits
{
    static constexpr size_t kWords = 4;
    uint64_t w[kWords] = {};
    bool Any() const { return (w[0] | w[1] | w[2] | w[3]) != 0; }
    explicit operator bool() const { return Any(); }
    bool Test(size_t g) const { return (w[g >> 6] >> (g & 63)) & 1; }
    void Set(size_t g) { w[g >> 6] |= 1ull << (g & 63); }
    ContextGroupBits &operator|=(const ContextGroupBits &o)
    {
        for (size_t i = 0; i < kWords; ++i)
            w[i] |= o.w[i];
        return *this;
    }
    ContextGroupBits operator|(const ContextGroupBits &o) const { ContextGroupBits r = *this; return r |= o; }
    ContextGroupBits operator&(const ContextGroupBits &o) const
    {
        ContextGroupBits r;
        for (size_t i = 0; i < kWords; ++i)
            r.w[i] = w[i] & o.w[i];
        return r;
    }
    ContextGroupBits operator~() const
    {
        ContextGroupBits r;
        for (size_t i = 0; i < kWords; ++i)
            r.w[i] = ~w[i];
        return r;
    }
};

class TileColorPack
{
public:
    struct Tile
    {
        uint64_t mask = 0;       // bit (y * 8 + x) set = that tile pixel has a painted color
        uint8_t rgb[64][3] = {}; // indexed the same way
    };

    // Colors one map cell gives the tile it shows (in one palette): only
    // where they differ from the tile's own, plus fills.
    struct CellTile
    {
        uint16_t cell = 0;    // BG map cell (halfword index in VIP DRAM)
        uint8_t palette = 0;  // the palette the cell shows the tile in
        uint32_t hash = 0;    // the tile
        uint64_t mask = 0;    // pixels with a color here (drawn or fill)
        uint64_t keep = 0;    // pixels left uncolored here on purpose (magenta)
        uint8_t rgb[64][3] = {};
    };

    void Clear();
    bool Empty() const { return m_tiles.empty() && m_cellTiles.empty() && m_contextTiles.empty(); }
    size_t TileCount() const { return m_tiles.size(); }
    const Tile *Find(uint32_t hash) const;
    // The tile's colors for one layer (world 0-31) if that layer has its own,
    // else nullptr - then Find(hash) applies.
    const Tile *FindLayer(uint32_t hash, unsigned world) const
    {
        if (m_layerTiles.empty())
            return nullptr;
        const auto it = m_layerTiles.find(LayerKey(hash, world));
        return it == m_layerTiles.end() ? nullptr : &it->second;
    }
    // Same for a palette (0-3).
    const Tile *FindPalette(uint32_t hash, unsigned palette) const
    {
        if (m_paletteTiles.empty())
            return nullptr;
        const auto it = m_paletteTiles.find(PaletteKey(hash, palette));
        return it == m_paletteTiles.end() ? nullptr : &it->second;
    }
    // A shared tile's colors in one object (see "Context" above): they apply
    // where any of the group's marker tiles was drawn nearby.
    struct ContextTile
    {
        uint32_t hash = 0;
        uint32_t group = 0; // index into ContextGroups()
        Tile tile;
    };
    // Per group, its marker tiles (sorted); at most kMaxContextGroups groups.
    static constexpr size_t kMaxContextGroups = 64 * ContextGroupBits::kWords;
    const std::vector<std::vector<uint32_t>> &ContextGroups() const { return m_contextGroups; }
    // Sorted by hash, then group.
    const std::vector<ContextTile> &ContextTiles() const { return m_contextTiles; }
    // Groups (bit per group) found on background figures only: their markers
    // switch them on only on the layer the marker is drawn on - so a figure
    // next to another (portraits in a row) doesn't take its colors.
    const ContextGroupBits &LayerBoundGroups() const { return m_contextLayerBound; }

    // Tiles painted two ways within one frame (white on the shirt, green on the cap): no context can tell those apart,
    // so such a pixel takes the color the same shade has right next to it (ColorPackRenderer).
    bool IsAmbiguous(uint32_t hash) const { return !m_ambiguous.empty() && m_ambiguous.count(hash) != 0; }

    // Tile pixels of right-eye-only sprites with colors of their own, shown as painted rather than in the left
    // picture's colors (0: none).
    uint64_t RightEyePainted(uint32_t hash) const
    {
        if (m_eyeTiles.empty())
            return 0;
        const auto it = m_eyeTiles.find(hash);
        return it == m_eyeTiles.end() ? 0 : it->second;
    }

    bool HasLayerColors() const { return !m_layerTiles.empty(); }
    // Every tile some layer has its own colors for (with or without colors of
    // its own: a plain filled tile can be left to the auto colors but lava on
    // one layer).
    template <typename Fn> void ForEachLayeredHash(Fn fn) const
    {
        for (const auto &entry : m_layerTiles)
            fn(static_cast<uint32_t>(entry.first >> 5));
    }
    bool HasPaletteColors() const { return !m_paletteTiles.empty(); }
    const std::unordered_map<uint32_t, Tile> &Tiles() const { return m_tiles; }
    // Sorted by cell, then palette, then hash.
    const std::vector<CellTile> &CellTiles() const { return m_cellTiles; }

    bool Deserialize(const std::vector<uint8_t> &bytes);

    // The game's usual brightness level (0-63): the
    // painted colors are what the painter wants to see at that brightness,
    // so the runtime fades them relative to it (63 if unknown).
    uint8_t ReferenceLevel() const { return m_referenceLevel; }

    // The ROM the pack was made for - the CRC-32 of the ROM file and its
    // size - so a game finds its pack whatever its file is called (0 if
    // unknown: packs made before this). Kept in a fixed 16-byte footer
    // that RomOf reads without parsing the rest.
    uint32_t RomCrc() const { return m_romCrc; }
    static bool RomOf(const std::vector<uint8_t> &packBytes, uint32_t &crc, uint32_t &size);
    static uint32_t Crc32(const uint8_t *data, size_t size);

private:
    static uint64_t LayerKey(uint32_t hash, unsigned world) { return (static_cast<uint64_t>(hash) << 5) | (world & 31); }
    static uint64_t PaletteKey(uint32_t hash, unsigned palette) { return (static_cast<uint64_t>(hash) << 2) | (palette & 3); }

    std::unordered_map<uint32_t, Tile> m_tiles;
    std::unordered_map<uint64_t, Tile> m_layerTiles;   // LayerKey -> that layer's own colors (only where they differ)
    std::unordered_map<uint64_t, Tile> m_paletteTiles; // PaletteKey -> that palette's own colors (only where they differ)
    std::vector<CellTile> m_cellTiles;
    std::vector<std::vector<uint32_t>> m_contextGroups;
    std::vector<ContextTile> m_contextTiles;
    ContextGroupBits m_contextLayerBound;
    std::unordered_set<uint32_t> m_ambiguous;
    std::unordered_map<uint32_t, uint64_t> m_eyeTiles;   // hash -> right-eye sprite pixels painted (RightEyePainted)
    uint32_t m_romCrc = 0, m_romSize = 0;
    uint8_t m_referenceLevel = 63;
};
