
#define BGM_AFFINE	0x2
#define BGM_OBJ		0x3

/* Draws one 8-pixel character row; transparent pixels keep what is there. */
static INLINE void DrawCharRow(uint8 *target, uint8 row[2][256][4], uint32 pixels, unsigned hflip)
{
   uint32 a  = hflip ? (pixels >> 8) : (pixels & 0xFF);
   uint32 b  = hflip ? (pixels & 0xFF) : (pixels >> 8);
   uint32 t0, t1, v0, v1, m0, m1;

   memcpy(&t0, target, 4);
   memcpy(&t1, target + 4, 4);
   memcpy(&v0, row[hflip][a], 4);
   memcpy(&v1, row[hflip][b], 4);
   memcpy(&m0, PLT_RowMask[hflip][a], 4);
   memcpy(&m1, PLT_RowMask[hflip][b], 4);
   t0 = (t0 & ~m0) | v0;
   t1 = (t1 & ~m1) | v1;
   memcpy(target, &t0, 4);
   memcpy(target + 4, &t1, 4);
}

static INLINE void DrawKind(uint8 *kinds, uint8 kind, uint8 id)
{
   kinds[0]             = kind;
   kinds[TILE_KINDS_ID] = id;
}

/* A character in a block of 8 rows. */
typedef struct
{
   uint8x16_t shifts[2]; /* two rows of 2-bit pixels, each byte four times: these shifts bring its pixels down */
   uint8x16_t bytes[2][4]; /* which bytes those are: [mirrored][rows 0-1, 2-3, 4-5, 6-7] */
} CharTables;

static INLINE CharTables LoadCharTables(void)
{
   static const int8 Shifts[2][8] = {{0, -2, -4, -6, 0, -2, -4, -6}, {-6, -4, -2, 0, -6, -4, -2, 0}};
   static const uint8 First[2][16] = {{0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3},
                                      {1, 1, 1, 1, 0, 0, 0, 0, 3, 3, 3, 3, 2, 2, 2, 2}};
   CharTables tables;
   int flip, pair;
   for(flip = 0; flip < 2; flip++)
   {
      tables.shifts[flip] = vreinterpretq_u8_s8(vcombine_s8(vld1_s8(Shifts[flip]), vld1_s8(Shifts[flip])));
      for(pair = 0; pair < 4; pair++)
         tables.bytes[flip][pair] = vaddq_u8(vld1q_u8(First[flip]), vdupq_n_u8(pair * 4));
   }
   return tables;
}

/* The bytes of a character's rows (vqtbl1q) for the rows of a block: row y of the block shows row (sub_y + y) & 7 of
 * the character, turned over with flip, and nothing where rows has no bit y. */
static INLINE uint8x16_t RowsOfChar(uint32 sub_y, unsigned flip, uint32 rows)
{
   uint8 at[16];
   int y;
   for(y = 0; y < 8; y++)
   {
      const uint32 row = ((sub_y + y) & 7) ^ (flip ? 7 : 0);
      at[y * 2]        = (rows >> y) & 1 ? row * 2 : 0xFF;
      at[y * 2 + 1]    = (rows >> y) & 1 ? row * 2 + 1 : 0xFF;
   }
   return vld1q_u8(at);
}

/* Draws 8 rows of 8 pixels: rows holds them as stored, transparent pixels (and columns not in edge) keep what is
 * there. palette: the shades of the four pixel values. kinds: NULL, or where to write down kind and id. */
static INLINE void DrawChar(uint8 *target, uint8 *kinds, const CharTables *tables, uint8x16_t rows, unsigned flip,
                            const uint8 *palette, uint8x16_t edge, uint8 kind, uint8 id)
{
   const uint8x16_t shades = vreinterpretq_u8_u32(vld1q_dup_u32((const uint32 *)palette));
   const uint8x16_t three  = vdupq_n_u8(3);
   int pair;
   for(pair = 0; pair < 4; pair++, target += 1024)
   {
      const uint8x16_t pixels = vandq_u8(vshlq_u8(vqtbl1q_u8(rows, tables->bytes[flip][pair]),
                                                  vreinterpretq_s8_u8(tables->shifts[flip])), three);
      const uint8x16_t drawn  = vandq_u8(vtstq_u8(pixels, pixels), edge);
      uint8x16_t to           = vcombine_u8(vld1_u8(target), vld1_u8(target + 512));
      to                      = vbslq_u8(drawn, vqtbl1q_u8(shades, pixels), to);
      vst1_u8(target, vget_low_u8(to));
      vst1_u8(target + 512, vget_high_u8(to));
      if(kinds)
      {
         uint8 *ids = kinds + TILE_KINDS_ID;
         to = vcombine_u8(vld1_u8(kinds), vld1_u8(kinds + TILE_KINDS_ROW));
         to = vbslq_u8(drawn, vdupq_n_u8(kind), to);
         vst1_u8(kinds, vget_low_u8(to));
         vst1_u8(kinds + TILE_KINDS_ROW, vget_high_u8(to));
         if(TILE_KIND_IS_BG(kind))
         {
            to = vcombine_u8(vld1_u8(ids), vld1_u8(ids + TILE_KINDS_ROW));
            to = vbslq_u8(drawn, vdupq_n_u8(id), to);
            vst1_u8(ids, vget_low_u8(to));
            vst1_u8(ids + TILE_KINDS_ROW, vget_high_u8(to));
         }
         kinds += 2 * TILE_KINDS_ROW;
      }
   }
}

/* Rows of a block (rows: a bit for each) that show a background from the same column on. SourceY belongs to row 0 of
 * the block. DrawBG is the same row by row, with tags. */
static void DrawBGBlock(uint8 *target, const CharTables *tables, uint32 rows, uint8 bgmap_base_raw, bool overplane,
                        uint16 overplane_char, uint32 SourceX, uint32 SourceY, uint32 scx, uint32 scy, uint16 DestX,
                        uint16 DestWidth)
{
   static const uint8 Columns[8] = {0, 1, 2, 3, 4, 5, 6, 7};
   const uint32 SourceX_Size = 512 << scx, SourceY_Size = 512 << scy;
   const uint32 SourceX_Mask = overplane ? 0x1FFF : (SourceX_Size - 1);
   const uint32 SourceY_Mask = overplane ? 0x1FFF : (SourceY_Size - 1);
   const uint32 sub_y        = SourceY & 7;
   const uint32 upper        = 0xFF >> sub_y; /* the rows in the first of two rows of characters */
   const uint8 kind          = TILE_KIND_BG(tile_tags_world, 0);
   uint8 *const kinds        = tile_kinds_row(target);
   int32 start_x, final_x;
   int part;

   DestX = sign_10_to_s16(DestX);
   if(DestX & 0x8000)
      SourceX -= DestX;
   start_x = (int16)DestX;
   final_x = (int16)DestX + DestWidth;
   if(start_x < 0)
      start_x = 0;
   if(final_x > 383)
      final_x = 383;
   if(start_x > final_x)
      return;

   for(part = 0; part < 2; part++, SourceY += 8)
   {
      const uint32 part_rows = rows & (part ? ~upper : upper);
      const uint32 y         = SourceY & SourceY_Mask;
      const uint32 map       = (bgmap_base_raw << 12) | (((y >> 3) & 0x3F) * 0x40) | (((y << 3) & ~0xFFF) << scx);
      uint8x16_t rows_of[2];
      uint32 source = SourceX;
      int32 x;
      if(!part_rows)
         continue;
      rows_of[0] = RowsOfChar(sub_y, 0, part_rows);
      rows_of[1] = RowsOfChar(sub_y, 1, part_rows);

      for(x = start_x - (int32)(SourceX & 7), source -= SourceX & 7; x <= final_x; x += 8, source += 8)
      {
         uint32 cell = overplane_char, bgsc;
         uint8x16_t pixels, edge = vdupq_n_u8(0xFF);

         source &= SourceX_Mask;
         if(source < SourceX_Size && y < SourceY_Size)
            cell = (map | ((source << 3) & ~0xFFF) | (source >> 3 & 0x3F)) & 0xFFFF;
         bgsc   = DRAM[cell];
         pixels = vqtbl1q_u8(vreinterpretq_u8_u16(vld1q_u16(&CHR_RAM[(bgsc & 0x7FF) * 8])), rows_of[(bgsc >> 12) & 1]);
         if(!vmaxvq_u32(vreinterpretq_u32_u8(pixels)))
            continue;
         if(x < start_x || x + 7 > final_x)
         {
            const int8x8_t at     = vadd_s8(vreinterpret_s8_u8(vld1_u8(Columns)), vdup_n_s8(x < start_x ? x - start_x : 0));
            const uint8x8_t left  = vcge_s8(at, vdup_n_s8(0));
            const uint8x8_t right = vcle_s8(vreinterpret_s8_u8(vld1_u8(Columns)), vdup_n_s8(final_x - x < 7 ? final_x - x : 7));
            edge                  = vcombine_u8(vand_u8(left, right), vand_u8(left, right));
         }
         DrawChar(target + x, kinds ? kinds + x : NULL, tables, pixels, (bgsc >> 13) & 1, GPLT_Cache[bgsc >> 14], edge,
                  kind | (bgsc >> 14), tile_kind_id(bgsc & 0x7FF, cell));
      }
   }
}

static void DrawBG(uint8 *target, uint16 RealY, bool lr, uint8 bgmap_base_raw, bool overplane, uint16 overplane_char, uint32 SourceX, uint32 SourceY, uint32 scx, uint32 scy, uint16 DestX, uint16 DestY, uint16 DestWidth, uint16 DestHeight)
{
 int x;
 const uint16 *CHR16 = CHR_RAM;
 const uint16 *BGMap = DRAM;
 uint32 BGMap_Base = bgmap_base_raw << 12;
 uint32 cell;
 uint64_t *const tags = tile_tags_row(target); /* this row's tile tags */
 const uint64_t tag_bits = tile_tags_call_bits();
 int32 start_x, final_x;
 const uint32 bgsc_overplane = DRAM[overplane_char];
 const uint32 BGMap_XCount = 1 << scx;
 const uint32 BGMap_YCount = 1 << scy;
 const uint32 SourceX_Size = 512 * BGMap_XCount;
 const uint32 SourceY_Size = 512 * BGMap_YCount;
 const uint32 SourceX_Mask = overplane ? 0x1FFF : (SourceX_Size - 1);
 const uint32 SourceY_Mask = overplane ? 0x1FFF : (SourceY_Size - 1);

 if((uint16)(RealY - DestY) > DestHeight)
  return;

 DestX = sign_10_to_s16(DestX);

 if(DestX & 0x8000)
  SourceX -= DestX;

 start_x = (int16)DestX;
 final_x = (int16)DestX + DestWidth;

 if(start_x < 0)
  start_x = 0;

 if(final_x > 383)
  final_x = 383;

 if(start_x > final_x)
  return;

 /* Optimization: */
 SourceY &= SourceY_Mask;
 BGMap_Base |= (((SourceY >> 3) & 0x3F) * 0x40) | (((SourceY << 3) & ~0xFFF) << scx);

 for(x = start_x; x <= final_x; x++)
 {
  unsigned int char_sub_y;
  uint32 bgsc;
  uint32 char_no;
  uint32 palette_selector;
  uint32 hflip_xor;
  uint32 vflip_xor;

  SourceX &= SourceX_Mask;

  bgsc = bgsc_overplane;
  cell = overplane_char;

  if(SourceX < SourceX_Size && SourceY < SourceY_Size)
  {
   cell = (BGMap_Base | ((SourceX << 3) & ~0xFFF) | ((SourceX >> 3) & 0x3F)) & 0xFFFF;
   bgsc = BGMap[cell];
  }

  char_no = bgsc & 0x7FF;
  palette_selector = bgsc >> 14;
  hflip_xor = (bgsc & 0x2000) ? 7 : 0;
  vflip_xor = (bgsc & 0x1000) ? 7 : 0;

  char_sub_y = vflip_xor ^ (SourceY & 0x7);

  if(!(SourceX & 7) && (x + 7) <= final_x)
  {
   uint32 pixels = CHR16[char_no * 8 + char_sub_y];

   if(pixels)
    DrawCharRow(target + x, GPLT_Row[palette_selector], pixels, (bgsc >> 13) & 1);
   if(tags)
    tile_tags_row8(tags + x, pixels, bgsc & 0x2000,
                   tag_bits | TILE_TAGS_BG_BITS(char_no, 0, char_sub_y, palette_selector, 0, cell), char_no, cell);

   x += 7;
   SourceX += 8;
  }
  else
  {
   unsigned int char_sub_x = hflip_xor ^ (SourceX & 0x7);
   uint32 pixels = CHR16[char_no * 8 + char_sub_y];

   if(!pixels)
   {
    /* Fully transparent row: skip to the next character. Nothing is
     * written, so running past final_x only ends the loop. */
    int32 n = 8 - (SourceX & 0x7);

    if(tags && tile_tags_fills_from(char_no, cell))
    {
     int32 i;
     for(i = 0; i < n && x + i <= final_x; i++)
      tile_tags_fill_at(&tags[x + i], tag_bits | TILE_TAGS_BG_BITS(char_no, hflip_xor ^ ((SourceX + i) & 7), char_sub_y, palette_selector, 0, cell));
    }
    x += n - 1;
    SourceX += n;
   }
   else
   {
    uint8 pixel = (pixels >> (char_sub_x * 2)) & 0x3;

    if(pixel)
    {
     target[x] = GPLT_Cache[palette_selector][pixel];
     if(tags)
      tags[x] = tag_bits | TILE_TAGS_BG_BITS(char_no, char_sub_x, char_sub_y, palette_selector, pixel, cell);
    }
    else if(tags && tile_tags_fills_from(char_no, cell))
     tile_tags_fill_at(&tags[x], tag_bits | TILE_TAGS_BG_BITS(char_no, char_sub_x, char_sub_y, palette_selector, 0, cell));
    SourceX++;
   }
  }
 }
}

static void DrawAffine(uint8 *target, uint16 RealY, bool lr, uint32 ParamBase, uint32 BGMap_Base, bool OverplaneMode, uint16 OverplaneChar, uint32 scx, uint32 scy,
			uint16 DestX, uint16 DestY, uint16 DestWidth, uint16 DestHeight)
{
 const uint16 *CHR16 = CHR_RAM;
 const uint16 *BGMap = DRAM;

 const uint32 BGMap_XCount = 1 << scx;
 const uint32 BGMap_YCount = 1 << scy;
 const uint32 SourceX_Size = 512 * BGMap_XCount;
 const uint32 SourceY_Size = 512 * BGMap_YCount;

 /* Each parameter halfword wraps within DRAM on its own. */
 const uint32 param_idx = ParamBase + 8 * (RealY - DestY);
 int16 mx = DRAM[param_idx & 0xFFFF], mp = (DRAM[(param_idx + 1) & 0xFFFF]), my = DRAM[(param_idx + 2) & 0xFFFF], dx = DRAM[(param_idx + 3) & 0xFFFF], dy = DRAM[(param_idx + 4) & 0xFFFF];

 uint32 SourceX, SourceY;
 uint32 SourceX_Mask, SourceY_Mask;

 int32 start_x, final_x;
 const uint32 bgsc_overplane = DRAM[OverplaneChar];
 uint32 cell;
 uint64_t *const tags = tile_tags_row(target);
 const uint64_t tag_bits = tile_tags_call_bits();
 uint8 *const kinds = tile_kinds_row(target);
 const uint8 kind = TILE_KIND_BG(tile_tags_world, 0);


 DestX = sign_10_to_s16(DestX);

 if((uint16)(RealY - DestY) > DestHeight)
  return;

 SourceX = (uint32)(int32)mx << 6;
 SourceY = (uint32)(int32)my << 6;

 if(DestX & 0x8000)
 {
  SourceX += dx * (65536 - DestX);
  SourceY += dy * (65536 - DestX);
 }

 if(mp >= 0 && lr)
 {
  SourceX += dx * mp;
  SourceY += dy * mp;
 }
 else if(mp < 0 && !lr)
 {
  SourceX += dx * -mp;
  SourceY += dy * -mp;
 }

 if(OverplaneMode)
 {
  SourceX_Mask = 0x3FFFFFF;
  SourceY_Mask = 0x3FFFFFF;
 }
 else
 {
  SourceX_Mask = ((uint32)SourceX_Size << 9) - 1;
  SourceY_Mask = ((uint32)SourceY_Size << 9) - 1;
 }

 start_x = (int16)DestX;
 final_x = (int16)DestX + DestWidth;

 if(start_x < 0)
  start_x = 0;

 if(final_x > 383)
  final_x = 383;

if(dy == 0)	/* Optimization for no rotation. */
{
 int x;
 SourceY &= SourceY_Mask;

 if(SourceY >= (SourceY_Size << 9))
  return;

 BGMap_Base |= (((SourceY >> 6) & ~0xFFF) << scx) | (((SourceY >> 12) & 0x3F) * 0x40);
 for(x = start_x; x <= final_x; x++)
 {
  unsigned int char_sub_y;
  unsigned int char_sub_x;
  uint32 bgsc;
  uint32 hflip_xor;
  uint32 vflip_xor;
  uint32 pixel = 0;

  SourceX &= SourceX_Mask;

  bgsc = bgsc_overplane;

  cell = OverplaneChar;
  if(SourceX < (SourceX_Size << 9))
  {
   cell = (BGMap_Base | ((SourceX >> 6) & ~0xFFF) | ((SourceX >> 12) & 0x3F)) & 0xFFFF;
   bgsc = BGMap[cell];
  }

  hflip_xor = ((int32)(bgsc << 18) >> 30) & 0xE;
  vflip_xor = ((int32)(bgsc << 19) >> 31) & 0x7;

  char_sub_y = vflip_xor ^ ((SourceY >> 9) & 0x7);
  char_sub_x = hflip_xor ^ ((SourceX >> 8) & 0xE);

  pixel = (CHR16[((bgsc & 0x7FF) * 8) | char_sub_y] >> char_sub_x) & 0x3;

  if(pixel)
  {
   target[x] = GPLT_Cache[bgsc >> 14][pixel];
   if(kinds)
    DrawKind(kinds + x, kind | (bgsc >> 14), tile_kind_id(bgsc & 0x7FF, cell));
   if(tags)
    tags[x] = tag_bits | TILE_TAGS_BG_BITS(bgsc & 0x7FF, char_sub_x >> 1, char_sub_y, bgsc >> 14, pixel, cell);
  }
  else if(tags && tile_tags_fills_from(bgsc & 0x7FF, cell))
   tile_tags_fill_at(&tags[x], tag_bits | TILE_TAGS_BG_BITS(bgsc & 0x7FF, char_sub_x >> 1, char_sub_y, bgsc >> 14, 0, cell));

  SourceX += dx;
 }
}
else
{
 int x;
 for(x = start_x; x <= final_x; x++)
 {
  uint32 bgsc;
  uint32 char_no;
  uint32 palette_selector;
  uint32 hflip_xor;
  uint32 vflip_xor;
  uint8 pixel = 0;
  unsigned int char_sub_y;
  unsigned int char_sub_x;

  SourceX &= SourceX_Mask;
  SourceY &= SourceY_Mask;

  bgsc = bgsc_overplane;
  cell = OverplaneChar;

  if(SourceX < (SourceX_Size << 9) && SourceY < (SourceY_Size << 9))
  {
   uint32 m_index = ((SourceX >> 6) & ~0xFFF) + (((SourceY >> 6) & ~0xFFF) << scx);
   uint32 sub_index = ((SourceX >> 12) & 0x3F) + (((SourceY >> 12) & 0x3F) * 0x40);

   cell = (BGMap_Base | m_index | sub_index) & 0xFFFF;
   bgsc = BGMap[cell];
  }
  char_no = bgsc & 0x7FF;
  palette_selector = bgsc >> 14;
  hflip_xor = bgsc & 0x2000 ? 7 : 0;
  vflip_xor = bgsc & 0x1000 ? 7 : 0;

  char_sub_y = vflip_xor ^ ((SourceY >> 9) & 0x7);
  char_sub_x = hflip_xor ^ ((SourceX >> 9) & 0x7);

  pixel = (CHR16[char_no * 8 + char_sub_y] >> (char_sub_x * 2)) & 0x3;

  if(pixel)
  {
   target[x] = GPLT_Cache[palette_selector][pixel];
   if(kinds)
    DrawKind(kinds + x, kind | palette_selector, tile_kind_id(char_no, cell));
   if(tags)
    tags[x] = tag_bits | TILE_TAGS_BG_BITS(char_no, char_sub_x, char_sub_y, palette_selector, pixel, cell);
  }
  else if(tags && tile_tags_fills_from(char_no, cell))
   tile_tags_fill_at(&tags[x], tag_bits | TILE_TAGS_BG_BITS(char_no, char_sub_x, char_sub_y, palette_selector, 0, cell));

  SourceX += dx;
  SourceY += dy;
 }
}
}

static int obj_search_which;

static void DrawOBJ(uint8 *const fb[2], const CharTables *tables, uint8 block_no, const bool lron[2])
{
 const int32 end_oam = obj_search_which ? SPT[obj_search_which - 1] : 1023;
 const uint8x16_t whole = vdupq_n_u8(0xFF);
 const uint32 last_y = block_no * 8 + 7;
 int32 oam = SPT[obj_search_which];

 do
 {
  const uint16 *oam_ptr = &DRAM[(0x1E000 + (oam * 8)) >> 1];
  const uint32 below = (last_y - oam_ptr[2]) & 0xFF; /* how far the block's last row is below the sprite's first */
  uint32 bits, rows;
  uint8x16_t pixels;
  int lr;

  if(below >= 15)
  {
   /* Eight sprites at a time that are elsewhere. */
   while(oam >= 8 && (end_oam >= oam || end_oam < oam - 8))
   {
    const uint16x8_t y = vld4q_u16(&DRAM[(0x1E000 + (oam - 8) * 8) >> 1]).val[2];
    if(vminvq_u16(vandq_u16(vsubq_u16(vdupq_n_u16(last_y), y), vdupq_n_u16(0xFF))) < 15)
     break;
    oam -= 8;
   }
   continue;
  }

  bits   = oam_ptr[3];
  rows   = below < 7 ? 0xFF << (7 - below) & 0xFF : 0xFF >> (below - 7);
  pixels = vqtbl1q_u8(vreinterpretq_u8_u16(vld1q_u16(&CHR_RAM[(bits & 0x7FF) * 8])),
                      RowsOfChar(below + 1, (bits >> 12) & 1, rows));
  if(!vmaxvq_u32(vreinterpretq_u32_u8(pixels)))
   continue;

  for(lr = 0; lr < 2; lr++)
  {
   const uint32 jp = oam_ptr[1] & 0x3FFF;
   int32 x;
   if(!lron[lr] || !(oam_ptr[1] & (lr ? 0x4000 : 0x8000)))
    continue;

   x = sign_x_to_s32(10, (oam_ptr[0] + (lr ? jp : -jp))); /* It may actually be 9, TODO? */

   if(x >= -7 && x < 384)	/* Make sure we always keep the pitch of our 384x8 buffer large enough(with padding before and after the visible space) */
   {
    uint8 *const kinds = tile_kinds_row(fb[lr]);
    DrawChar(fb[lr] + x, kinds ? kinds + x : NULL, tables, pixels, (bits >> 13) & 1, JPLT_Cache[bits >> 14], whole,
             TILE_KIND_SPRITE(bits >> 14), 0);
    if(tile_tags_on)
    {
     int y;
     for(y = 0; y < 8; y++)
     {
      const uint32 sub_y = ((below + 1 + y) & 7) ^ (bits & 0x1000 ? 7 : 0);
      if((rows >> y) & 1)
       tile_tags_sprite_row8(fb[lr] + y * 512, x, CHR_RAM[(bits & 0x7FF) * 8 + sub_y], (bits >> 13) & 1, bits & 0x7FF,
                             sub_y, bits >> 14, oam);
     }
    }
   }
  }
 } while( (oam = (oam - 1) & 1023) != end_oam);

}


void VIP_DrawBlock(uint8 block_no, uint8 *fb_l, uint8 *fb_r)
{
 const CharTables tables = LoadCharTables();
 uint8 *const blocks[2] = {fb_l, fb_r};
 int y, world, lr;
 for( y = 0; y < 8; y++)
 {
  memset(fb_l + y * 512, BKCOL, 384);
  memset(fb_r + y * 512, BKCOL, 384);
 }

 obj_search_which = 3;

 for(world = 31; world >= 0; world--)
 {
  const uint16 *world_ptr = &DRAM[(0x1D800 + world * 0x20) >> 1];

  uint32 bgmap_base = world_ptr[0] & 0xF;
  bool end = world_ptr[0] & 0x40;
  bool over = world_ptr[0] & 0x80;
  uint32 scy = (world_ptr[0] >> 8) & 3;
  uint32 scx = (world_ptr[0] >> 10) & 3;
  uint32 bgm = (world_ptr[0] >> 12) & 3;
  bool lron[2];

  uint16 gx = sign_11_to_s16(world_ptr[1]);
  uint16 gp = sign_9_to_s16(world_ptr[2]);
  uint16 gy = sign_11_to_s16(world_ptr[3]);
  uint16 mx = world_ptr[4];
  uint16 mp = sign_9_to_s16(world_ptr[5]);
  uint16 my = world_ptr[6];
  uint16 window_width = sign_11_to_s16(world_ptr[7]);
  uint16 window_height = (world_ptr[8] & 0x3FF);
  /* PARAM_BASE is a halfword address into DRAM. Affine parameter elements are
   * 8 halfwords (16 bytes) each and HBias elements are 2 halfwords (4 bytes),
   * so only the low 3 bits are insignificant for affine and none are for HBias.
   * Masking off 4 bits forced a 32-byte alignment the hardware does not impose,
   * which collapsed every odd-numbered 16-byte parameter slot onto its even
   * neighbour and rendered such worlds one row out of step. Dragon Hopper
   * double-buffers and animates its affine parameter tables across bases like
   * 0x93a0/0x93a8, so the tower layer snapped back and forth by a row between
   * frames while the camera moved. */
  uint32 param_base = world_ptr[9];
  uint16 overplane_char = world_ptr[10];

  if(end)
   break;

  tile_tags_world = world;

  lron[0] = (bool)(world_ptr[0] & 0x8000);
  lron[1] = (bool)(world_ptr[0] & 0x4000);

  if(bgm == BGM_OBJ)
  {
   DrawOBJ(blocks, &tables, block_no, lron);
   if(obj_search_which)
    obj_search_which--;
   continue;
  }

  if(bgm != BGM_AFFINE && !tile_tags_on)
  {
   uint32 rows = 0;
   for(y = 0; y < 8; y++)
    rows |= (uint32)((uint16)(block_no * 8 + y - gy) <= window_height) << y;

   for(lr = 0; lr < 2; lr++)
   {
    const uint16 srcX = mx + (lr ? mp : -mp);
    const uint16 srcY = my + (block_no * 8 - gy);
    uint32 left = lron[lr] ? rows : 0;
    while(left)
    {
     uint32 same = left;
     uint16 shift = 0;
     if(bgm == 1)	/* HBias: rows with the same shift together */
      for(y = 0, same = 0; y < 8; y++)
       if((left >> y) & 1)
       {
        const uint16 of_row = DRAM[((param_base + ((uint16)(block_no * 8 + y - gy) * 2)) | lr) & 0xFFFF];
        if(!same)
         shift = of_row;
        same |= (uint32)(of_row == shift) << y;
       }
     DrawBGBlock(blocks[lr], &tables, same, bgmap_base, over, overplane_char, (int32)(int16)(uint16)(srcX + shift),
                 (int32)(int16)srcY, scx, scy, gx + (lr ? gp : -gp), window_width);
     left &= ~same;
    }
   }
   continue;
  }

  for(y = 0; y < 8; y++)
  {
   uint8 *fb[2];

   fb[0] = &fb_l[y * 512];
   fb[1] = &fb_r[y * 512];

   if(bgm == BGM_AFFINE)
   {
    for(lr = 0; lr < 2; lr++)
    {
     if(lron[lr])
     {
      DrawAffine(fb[lr], (block_no * 8) + y, lr, param_base, bgmap_base * 4096, over, overplane_char, scx, scy,
                        gx + (lr ? gp : -gp), gy, window_width, window_height);
     }
    }
   }
   else
   for(lr = 0; lr < 2; lr++)
   {
    uint16 srcX, srcY;
    uint16 RealY = (block_no * 8) + y;
    uint16 DestX;
    uint16 DestY;

    srcX = mx + (lr ? mp : -mp);
    srcY = my + (RealY - gy);

    DestX = gx + (lr ? gp : -gp);
    DestY = gy;

    if(lron[lr])
    {
     if(bgm == 1)	/* HBias */
      /* The VIP forms HOFSTR's address by OR-ing HOFSTL's with 2, so an odd
       * PARAM_BASE (byte address not divisible by 4) feeds HOFSTL to both eyes.
       * Now that param_base is no longer forced even, OR rather than add.
       * Identical to the previous expression for every even base. */
      srcX += (int16)DRAM[((param_base + ((RealY - DestY) * 2)) | lr) & 0xFFFF];

     DrawBG(fb[lr], RealY, lr, bgmap_base, over, overplane_char, (int32)(int16)srcX, (int32)(int16)srcY, scx, scy, DestX, DestY, window_width, window_height);
    }
   }
  }

 }


}
