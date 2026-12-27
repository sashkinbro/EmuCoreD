// SPDX-License-Identifier: GPL-3.0-or-later
#include "colours.h"

#include <cstring>
#include <map>
#include <set>

#include "assembler.h"
#include "colour/tile_tags.h"

namespace {
struct Bytes {
  std::vector<uint8_t> all;
  void add(const void *data, size_t size) { all.insert(all.end(), static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + size); }
  void u16(uint32_t v) { const uint8_t b[] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)}; add(b, 2); }
  void u32(uint32_t v) { u16(v); u16(v >> 16); }
  void u64(uint64_t v) { u32(static_cast<uint32_t>(v)); u32(static_cast<uint32_t>(v >> 32)); }
  void name(const char *magic) { add(magic, 8); }
};
uint64_t next64(v810::Random &random) {
  const uint64_t high = random.next();
  return high << 32 | random.next();
}
void colours(Bytes &to, v810::Random &random) {
  for (int i = 0; i < 64 * 3; ++i) to.all.push_back(static_cast<uint8_t>(random.next()));
}
void tile(Bytes &to, v810::Random &random) {
  to.u64(random.chance(60) ? ~0ull : next64(random));
  colours(to, random);
}
} // namespace

struct Drawn::Seen {
  std::map<uint32_t, uint32_t> worlds;                                // tile -> the layers that drew it
  std::map<std::pair<uint32_t, uint32_t>, std::set<uint32_t>> cells; // map cell and palette -> tiles
  std::set<uint32_t> rightOnly;
};
Drawn::Drawn() : seen_(new Seen) {}
Drawn::~Drawn() { delete seen_; }

void Drawn::look() {
  for (unsigned eye = 0; eye < 2; ++eye) {
    tile_tags_eye_view view;
    if (!tile_tags_view(eye, &view)) continue;
    for (int x = 0; x < TILE_TAGS_WIDTH; x += 3)
      for (int y = 0; y < TILE_TAGS_HEIGHT; y += 3) {
        const uint64_t t = view.tags[y * TILE_TAGS_WIDTH + x];
        if (t >> 48 != view.stamp) continue;
        const uint32_t hash = view.hashes[TILE_TAG_CHAR(t)];
        seen_->worlds[hash] |= 1u << TILE_TAG_WORLD(t);
        if (TILE_TAG_HAS_CELL(t)) seen_->cells[{TILE_TAG_CELL(t), TILE_TAG_PALETTE(t)}].insert(hash);
        else if (view.oam && (view.oam[TILE_TAG_OBJ_NO(t) * 4 + 1] & 0xC000) == 0x4000) seen_->rightOnly.insert(hash);
      }
  }
}

std::vector<uint8_t> Drawn::pack() const {
  v810::Random random(77);
  std::vector<uint32_t> tiles, layered, palettes, shared, markers, ambiguous;
  for (const auto &entry : seen_->worlds) {
    const uint32_t kind = random.below(100);
    if (kind < 60) tiles.push_back(entry.first);
    if (random.chance(15)) layered.push_back(entry.first);
    if (random.chance(15)) palettes.push_back(entry.first);
    if (kind >= 90) shared.push_back(entry.first);
    else if (kind >= 80) markers.push_back(entry.first);
    else if (kind >= 77) ambiguous.push_back(entry.first);
  }
  Bytes b;
  b.name("VBGOCP03");
  b.u32(tiles.size());
  for (const uint32_t hash : tiles) b.u32(hash), tile(b, random);
  Bytes variants;
  uint32_t count = 0;
  for (const uint32_t hash : layered)
    for (uint32_t world = 0; world < 32; ++world)
      if (seen_->worlds.at(hash) >> world & 1 && random.chance(70)) variants.u32(hash), variants.u32(world), tile(variants, random), ++count;
  b.u32(count);
  b.add(variants.all.data(), variants.all.size());
  b.u32(0); // pixels left out for the painter
  b.u32(palettes.size());
  for (const uint32_t hash : palettes) b.u32(hash), b.u32(random.below(4)), tile(b, random);
  Bytes cells;
  count = 0;
  for (const auto &entry : seen_->cells)
    for (const uint32_t hash : entry.second)
      if (hash % 5 == 0 && count < 6000) { // some tiles have colours of their own in the map
        cells.u16(entry.first.first);
        cells.u16(entry.first.second);
        cells.u32(hash);
        cells.u64(next64(random));
        cells.u64(random.chance(20) ? next64(random) & next64(random) : 0);
        colours(cells, random);
        ++count;
      }
  b.u32(count);
  b.add(cells.all.data(), cells.all.size());
  b.u32(50); // the game's brightness
  b.name("VBGOCTX1");
  const uint32_t groups = markers.empty() ? 0 : 6;
  b.u32(groups);
  for (uint32_t g = 0; g < groups; ++g) {
    std::vector<uint32_t> own;
    for (size_t i = g; i < markers.size(); i += groups) own.push_back(markers[i]);
    b.u32(own.size());
    for (const uint32_t hash : own) b.u32(hash);
  }
  b.u32(groups ? shared.size() * 2 : 0);
  for (const uint32_t hash : shared)
    for (int i = 0; groups && i < 2; ++i) b.u32(hash), b.u32(i * 3 + random.below(3)), tile(b, random);
  b.name("VBGOCTXL");
  b.u64(0b010010); // of figures on layers of their own
  b.name("VBGOAMB1");
  b.u32(ambiguous.size());
  for (const uint32_t hash : ambiguous) b.u32(hash);
  b.name("VBGOEYT1");
  b.u32(seen_->rightOnly.size());
  for (const uint32_t hash : seen_->rightOnly) b.u32(hash), b.u64(next64(random));
  return b.all;
}
