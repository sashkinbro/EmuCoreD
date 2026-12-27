/* Tile tags: for every pixel the console's video chip draws, which 8x8 character (tile) it came from, where inside
 * that tile, and which background map cell put it there, so the picture can be coloured by tile (colour packs) and
 * by layer instead of only by shade.
 *
 * From VBoyColor's tile tracker (GPL-3.0). Changed for EmuCoreD: called straight from vip.c and vip_draw.inc, whole
 * character rows of sprites, whole eyes on display, revisions.
 *
 * How it works: while a frame buffer is drawn, every drawn pixel gets a 64-bit tag (character slot, pixel inside the
 * tile, palette, layer, map cell - see TILE_TAG_*) in a buffer by rows, as the characters
 * are drawn, double-buffered like the console's own frame buffer. Each drawing pass has a stamp; tags of older passes don't match it, so
 * nothing is cleared per frame. At the start of each pass the character memory is copied and every tile hashed once,
 * so a tag's tile is known by content even after the game has streamed new graphics in.
 *
 * Fills: background tiles' transparent pixels can be tagged too - where nothing else is drawn, the backmost non-blank
 * tile's transparent pixel is what the player sees there, so a pack can colour it. Only in the map cells the pack has
 * fill colours for.
 *
 * Kinds: the colours by layer without a pack need only the layer or the sprite palette of a pixel, so then that is all
 * that is written down, a byte for each, and another byte that tells neighbouring tiles apart.
 *
 * While switched off the core draws as if this wasn't there (a check per drawing call). */
#ifndef TILE_TAGS_H
#define TILE_TAGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TILE_TAGS_WIDTH  384
#define TILE_TAGS_HEIGHT 224
#define TILE_TAGS_EYE_PIXELS (TILE_TAGS_WIDTH * TILE_TAGS_HEIGHT)

/* ---- Tags (the tracker's own per-pixel format) -------------------------- */

#define TILE_TAG_CHAR(t)     ((unsigned)(t) & 0x7FF)          /* character slot 0-2047 */
#define TILE_TAG_INDEX(t)    ((unsigned)((t) >> 11) & 63)     /* pixel in the tile: y * 8 + x (tile space, flips undone) */
#define TILE_TAG_SUBX(t)     ((unsigned)((t) >> 11) & 7)
#define TILE_TAG_SUBY(t)     ((unsigned)((t) >> 14) & 7)
#define TILE_TAG_PALETTE(t)  ((unsigned)((t) >> 17) & 3)      /* GPLT/JPLT palette number */
#define TILE_TAG_IS_OBJ(t)   ((unsigned)((t) >> 19) & 1)      /* 1 = sprite (OBJ) */
#define TILE_TAG_PIXEL(t)    ((unsigned)((t) >> 20) & 3)      /* raw 2-bit value; 0 = a fill (transparent pixel) */
#define TILE_TAG_WORLD(t)    ((unsigned)((t) >> 22) & 31)     /* world (layer) that drew it */
#define TILE_TAG_HAS_CELL(t) ((unsigned)((t) >> 27) & 1)      /* drawn from a BG map cell (not a sprite) */
#define TILE_TAG_CELL(t)     ((unsigned)((t) >> 28) & 0xFFFF) /* that cell's halfword index in VIP DRAM */
#define TILE_TAG_OBJ_NO(t)   ((unsigned)((t) >> 28) & 0x3FF)  /* sprites: the OBJ (0-1023) - same bits, no cell */
#define TILE_TAG_STAMP(t)    ((unsigned)((t) >> 48))          /* drawing pass that wrote it */

/* ---- Kinds -------------------------------------------------------------- */

#define TILE_KINDS_ROW 400 /* bytes per row: 8 more on both sides for characters that stand out */
#define TILE_KINDS_ID (2 * TILE_TAGS_HEIGHT * TILE_KINDS_ROW) /* from a pixel's kind to the byte for its tile */
/* 0: no tile, 1-4: a sprite, by palette, from 128 on: a background layer. */
#define TILE_KIND_SPRITE(pal) (1 + (pal))
#define TILE_KIND_BG(world, pal) (0x80 | ((world) << 2) | (pal))
#define TILE_KIND_IS_BG(kind) ((kind) >> 7)
#define TILE_KIND_WORLD(kind) (((kind) >> 2) & 31)
/* Of a background pixel: another one for another character or map cell (but for one in 256). */
static inline uint8_t tile_kind_id(unsigned chr, unsigned cell) { return (uint8_t)(((cell << 11 | chr) * 0x9E3779B1u) >> 24); }

/* ---- For the colouring ------------------------------------------------- */

typedef enum { TILE_TAGS_OFF, TILE_TAGS_KINDS, TILE_TAGS_FULL } tile_tags_detail;
void tile_tags_set_detail(tile_tags_detail detail);
tile_tags_detail tile_tags_get_detail(void);
/* Forget every tag (a new game, or a save state loaded: what's in the frame
 * buffers now wasn't drawn by anything tracked - a game that draws with its
 * CPU and never runs a drawing pass would otherwise keep showing the old tags). */
void tile_tags_reset(void);
/* Forget one frame buffer eye's tags, as if the CPU had drawn all of it (a save state put other pixels there).
 * Rewinding and run-ahead load states a frame or two away, whose buffers still hold nearly what was tagged: only the
 * ones that changed a lot are forgotten (machine.cpp). */
void tile_tags_forget_buffer(unsigned fb, unsigned lr);
/* true: what follows is a look into the future, false: back to where it began,
 * with the tags of then. The game's state is put back by the caller. */
void tile_tags_look_ahead(bool ahead);

#define TILE_TAGS_FILLS_NONE 0
#define TILE_TAGS_FILLS_PACK 1 /* only in cells marked with tile_tags_set_fill_cells */
void tile_tags_set_fill_mode(int mode);
/* 65536-bit map (8 KB): bit n set = BG map cell n has fill colors. Copied. */
void tile_tags_set_fill_cells(const uint8_t *bits);

/* What one eye showed in the frame most recently displayed:
 * a tag for every pixel, row by row,
 * plus the stamp tags must carry to belong to it and the drawing pass's
 * tile hashes / character memory (index by TILE_TAG_CHAR). */
typedef struct
{
   const uint64_t *tags; /* [y * TILE_TAGS_WIDTH + x]; NULL: only kinds */
   const uint8_t *kinds; /* [y * TILE_KINDS_ROW + x]; NULL: only tags. No hashes, blank flags and character memory then. */
   uint64_t stamp; /* compare with (tag >> 48) */
   const uint32_t *hashes;   /* 2048 */
   const uint8_t *blank;     /* 2048: 1 = all 64 pixels transparent */
   const uint16_t *chr;      /* 2048 * 8 rows (2 bits per pixel, pixel 0 in the low bits) */
   /* As the drawing pass started (NULL if the core didn't say): the 32 world
    * attribute blocks (16 halfwords each, VIP 0x3D800 - which eyes draw a
    * world, its type, parallax...) and the OBJ attribute memory (1024 x 4
    * halfwords, VIP 0x3E000 - a sprite's JX, JP/JLON/JRON, JY, char). */
   const uint16_t *worlds;
   const uint16_t *oam;
   /* 1 if the game's CPU wrote into this buffer since its drawing pass
    * (pixels no tile drew - see tile_tags_cpu_fb_write), or what's in
    * it isn't known (a reset since) - 0: every pixel shown came from the pass. */
   int cpu_drawn;
   /* Sprite palettes (bit per JPLT0-3) that showed every pixel value 1-3 in
    * one shade as the pass started - a silhouette: games flash a hit enemy
    * by switching it to such a palette. */
   unsigned flat_obj_palettes;
   uint64_t revision; /* the same number: the same tags, but for the stamp */
} tile_tags_eye_view;

/* World attribute fields (w = 16 halfwords of one world). */
#define TILE_WORLD_LON(w)   (((w)[0] >> 15) & 1)
#define TILE_WORLD_RON(w)   (((w)[0] >> 14) & 1)
#define TILE_WORLD_TYPE(w)  (((w)[0] >> 12) & 3) /* 0 normal, 1 H-bias, 2 affine, 3 OBJ */
#define TILE_WORLD_END(w)   (((w)[0] >> 6) & 1)
#define TILE_WORLD_MAP(w)   ((w)[0] & 15)
/* A sprite's parallax (signed: left eye x = JX - JP, right eye x = JX + JP). */
static inline int tile_obj_parallax(const uint16_t *oam, unsigned obj)
{
   const int jp = oam[obj * 4 + 1] & 0x3FFF;
   return (jp & 0x200) ? (jp & 0x3FF) - 0x400 : (jp & 0x3FF);
}

/* False if that eye has shown nothing tracked yet. view: NULL if only that matters. */
bool tile_tags_view(unsigned eye, tile_tags_eye_view *view);

/* ---- For the video chip (vip.c, vip_draw.inc) -------------------------- */

extern int tile_tags_on;  /* tags */
extern int tile_kinds_on; /* or kinds */
extern uint8_t *tile_kinds_dst[2];
extern int tile_tags_fill;
extern uint32_t tile_tags_world;
extern const uint8_t *tile_tags_block_base;
extern uint64_t *tile_tags_dst[2];
extern uint64_t tile_tags_stamp_bits;
extern const uint8_t *tile_tags_blank;
extern uint8_t tile_tags_fill_cells[8192];

#define TILE_TAGS_CELL_BITS(cell) (((uint64_t)1 << 27) | ((uint64_t)(cell) << 28))
/* Sprites: no cell, but which OBJ drew the pixel (the same in both eyes). */
#define TILE_TAGS_OBJ_BITS(obj) ((uint64_t)((obj) & 0x3FF) << 28)

/* Background (map) drawing - DrawBG/DrawAffine - only ever draws pixels 0-383
 * of one row, so its tags are found once per call: pixel x of the row
 * row_target (that call's target) is tagged at row[x].
 * NULL while tracking is off. */
static inline uint64_t *tile_tags_row(const void *row_target)
{
   ptrdiff_t i;
   if (!tile_tags_on)
      return (uint64_t *)0;
   i = (const uint8_t *)row_target - tile_tags_block_base;
   return &tile_tags_dst[(i >> 12) & 1][((i >> 9) & 7) * TILE_TAGS_WIDTH];
}

/* The same for kinds, which have room for pixels -8 to 391. */
static inline uint8_t *tile_kinds_row(const void *row_target)
{
   ptrdiff_t i;
   if (!tile_kinds_on)
      return (uint8_t *)0;
   i = (const uint8_t *)row_target - tile_tags_block_base;
   return &tile_kinds_dst[(i >> 12) & 1][((i >> 9) & 7) * TILE_KINDS_ROW];
}

/* What's the same for every tag of one drawing call: the pass's stamp and
 * the world drawing. */
static inline uint64_t tile_tags_call_bits(void) { return tile_tags_stamp_bits | ((uint64_t)tile_tags_world << 22); }

/* The rest of a BG pixel's tag (pv 0 = a fill). */
#define TILE_TAGS_BG_BITS(chr, sx, sy, pal, pv, cell)                                                       \
   (TILE_TAGS_CELL_BITS(cell) | (uint64_t)((uint32_t)(chr) | ((uint32_t)(sx) << 11) | ((uint32_t)(sy) << 14) | \
                                         ((uint32_t)(pal) << 17) | ((uint32_t)(pv) << 20)))

/* A transparent pixel of a BG tile (only if tile_tags_fills_from) at d: tagged
 * as a fill (tag: pv 0) unless something was already drawn or filled there
 * this pass - the backmost tile wins, drawn pixels always win. */
static inline void tile_tags_fill_at(uint64_t *d, uint64_t tag)
{
   if ((*d >> 48) != (tag >> 48))
      *d = tag;
}

/* Whether a BG tile drawn from this cell may leave fills: non-blank tiles only, in cells the pack fills. */
static inline int tile_tags_fills_from(unsigned chr, unsigned cell)
{
   return tile_tags_fill && !tile_tags_blank[chr] && ((tile_tags_fill_cells[cell >> 3] >> (cell & 7)) & 1);
}

/* A whole character row drawn by DrawBG's 8-pixel path: its 8 screen pixels
 * are tagged from d on. pixels: the row as stored (tile
 * pixel n in bits 2n); flipped: drawn mirrored (screen pixel k shows tile
 * pixel 7 - k). bits: tile_tags_call_bits() | TILE_TAGS_BG_BITS(chr, 0, sy, pal,
 * 0, cell). Drawn pixels and fills as one at a time would tag them. */
static inline void tile_tags_row8(uint64_t *d, unsigned pixels, int flipped, uint64_t bits, unsigned chr, unsigned cell)
{
   /* (a row with every pixel drawn leaves no fills) */
   const int fills = ((pixels | (pixels >> 1)) & 0x5555) != 0x5555 && tile_tags_fills_from(chr, cell);
   const unsigned x7 = flipped ? 7 : 0;
   unsigned k;
   if (flipped) /* screen order: reverse the 8 2-bit fields */
   {
      pixels = ((pixels >> 2) & 0x3333) | ((pixels & 0x3333) << 2);
      pixels = ((pixels >> 4) & 0x0F0F) | ((pixels & 0x0F0F) << 4);
      pixels = ((pixels >> 8) & 0x00FF) | ((pixels & 0x00FF) << 8);
   }
   if (!fills)
   {
      for (k = 0; k < 8 && pixels; k++, d++, pixels >>= 2)
         if (pixels & 3)
            *d = bits | (uint64_t)(((k ^ x7) << 11) | ((pixels & 3) << 20));
      return;
   }
   for (k = 0; k < 8; k++, d++, pixels >>= 2)
   {
      const uint64_t t = bits | (uint64_t)(((k ^ x7) << 11) | ((pixels & 3) << 20));
      if (pixels & 3)
         *d = t;
      else
         tile_tags_fill_at(d, t);
   }
}

/* A sprite's character row, its first pixel at column x (-7..383) of row_target. */
static inline void tile_tags_sprite_row8(const void *row_target, int x, unsigned pixels, int flipped, unsigned chr,
                                         unsigned sy, unsigned pal, unsigned obj)
{
   uint64_t *const row = tile_tags_row(row_target);
   const uint64_t bits = tile_tags_call_bits() | TILE_TAGS_OBJ_BITS(obj) |
                         (uint64_t)(chr | (sy << 14) | (pal << 17) | (1u << 19));
   unsigned n;
   for (n = 0; n < 8; n++, pixels >>= 2)
   {
      const int at = x + (int)(flipped ? 7 - n : n);
      if ((pixels & 3) && (unsigned)at < TILE_TAGS_WIDTH)
         row[at] = bits | (uint64_t)((n << 11) | ((pixels & 3) << 20));
   }
}

/* dram: the VIP's DRAM (0x20000-0x3FFFF as halfwords), for the world and OBJ attributes. jplt: the sprite palettes as
 * shades (4 x 4: palette, pixel value -> shade). */
/* source: another number whenever something was changed that is drawn from. */
void tile_tags_begin_block(const uint8_t *drawing_buffers, const uint16_t *chr_ram, const uint16_t *dram,
                                unsigned block_no, unsigned fb, const uint8_t *jplt, uint64_t source);
/* A pass begins whose first blocks, at least, would be drawn just as they are there. */
void tile_tags_keep_pass(unsigned fb);
/* Such a pass was stopped before this block. */
void tile_tags_stop(unsigned fb, unsigned block_no);
/* Another number after a change to what is written down. */
extern uint64_t tile_tags_settings;
void tile_tags_display(unsigned fb, unsigned lr, bool display_active);
void tile_tags_cpu_fb_write(unsigned fb, unsigned lr, unsigned offset, unsigned bytes);

#ifdef __cplusplus
}
#endif

#endif
