/* From VBoyColor (GPL-3.0), changed for EmuCoreD: see tile_tags.h. */
#include "tile_tags.h"

#include <string.h>

int tile_tags_on = 0;
int tile_kinds_on = 0;
uint8_t *tile_kinds_dst[2];
uint64_t tile_tags_settings = 1;
int tile_tags_fill = TILE_TAGS_FILLS_NONE;
uint32_t tile_tags_world = 0;
const uint8_t *tile_tags_block_base = NULL;
uint64_t *tile_tags_dst[2];
uint64_t tile_tags_stamp_bits = 0;
static const uint8_t s_no_blank[2048];
const uint8_t *tile_tags_blank = s_no_blank;
uint8_t tile_tags_fill_cells[8192];

#define TILE_WORLD_HALFWORDS (32 * 16)
#define TILE_OAM_HALFWORDS (1024 * 4)

typedef struct
{
   /* The last drawing pass's stamp, and the character memory / tile hashes /
    * blank flags, world attribute blocks and OBJ attributes as that pass started. */
   uint16_t stamp;
   uint16_t chr[2048 * 8];
   uint32_t hash[2048];
   uint8_t blank[2048];
   uint16_t worlds[TILE_WORLD_HALFWORDS];
   uint16_t oam[TILE_OAM_HALFWORDS];
   int have_attrs;
   unsigned flat; /* flat sprite palettes as its pass started (see the view) */
   int have;
   int cpu; /* the CPU wrote into it since its pass (or a reset since) */
   uint32_t blocks; /* that have kinds of this pass, bit by bit */
   uint64_t source; /* of all blocks of its pass so far, 0: not of the same */
   uint64_t revision;
} tag_buffer;

/* Which of these belongs to frame buffer 0 and 1. The other two are used
 * while looking ahead, so that what is there now stays as it is. */
static tag_buffer s_buffers[4];
/* [buffer][eye][row * 384 + column], double-buffered like the core's FB, so they're displayed by the same buffer swap
 * logic as the pixels themselves. */
static uint64_t s_tags[4][2][TILE_TAGS_EYE_PIXELS];
static uint8_t s_kinds[4][2 * TILE_KINDS_ID]; /* both eyes, then the bytes for their tiles */
#define KINDS(fb, lr) (&s_kinds[s_at[(fb) & 1]][((lr) & 1) * TILE_TAGS_HEIGHT * TILE_KINDS_ROW + 8])
#define TAGS(fb, lr) (s_tags[s_at[(fb) & 1]][(lr) & 1])
static int s_at[2] = {0, 1};
static uint16_t s_next_stamp;
static uint64_t s_revision; /* even; odd ones say from what a whole pass was drawn */
static int s_kept; /* the pass goes on in the tags of an earlier one */
#define NEW_REVISION() (s_revision += 2)

typedef struct
{
   int at[2];
   int pass_open; /* a drawing pass has started (block 0 seen, or tracking switched on mid-pass) */
   int last_fb;
   int shown[2]; /* per eye: the buffer it shows (0 or 1), -1: blank */
} tag_place;
static int s_pass_open;
static int s_last_fb = -1;
static int s_shown[2] = {-1, -1};

static int s_ahead;
static tag_place s_present;

#define BUFFER(fb) (&s_buffers[s_at[(fb) & 1]])

/* The buffer to write to. Looking ahead that is a spare one, with the same
 * content where keep is set. */
static tag_buffer *Writable(unsigned fb, bool keep)
{
   fb &= 1;
   if (s_ahead && s_at[fb] == s_present.at[fb])
   {
      const int spare = s_at[fb] ^ 2;
      if (keep)
      {
         s_buffers[spare] = s_buffers[s_at[fb]];
         if (tile_tags_on)
            memcpy(s_tags[spare], s_tags[s_at[fb]], sizeof(s_tags[0]));
         if (tile_kinds_on)
            memcpy(s_kinds[spare], s_kinds[s_at[fb]], sizeof(s_kinds[0]));
      }
      s_at[fb] = spare;
   }
   return BUFFER(fb);
}

void tile_tags_look_ahead(bool ahead)
{
   if (ahead && !s_ahead)
   {
      const tag_place now = {{s_at[0], s_at[1]}, s_pass_open, s_last_fb, {s_shown[0], s_shown[1]}};
      s_present = now;
   }
   else if (!ahead && s_ahead)
   {
      s_at[0] = s_present.at[0];
      s_at[1] = s_present.at[1];
      s_pass_open = s_present.pass_open;
      s_last_fb = s_present.last_fb;
      s_shown[0] = s_present.shown[0];
      s_shown[1] = s_present.shown[1];
   }
   s_ahead = ahead;
}

static uint32_t HashChar(const uint16_t *rows)
{
   /* FNV-1a over the 8 rows' values (byte-order independent). */
   uint32_t h = 2166136261u;
   int i;
   for (i = 0; i < 8; i++)
   {
      h = (h ^ (rows[i] & 0xFF)) * 16777619u;
      h = (h ^ (rows[i] >> 8)) * 16777619u;
   }
   return h;
}

static void ForgetAll(void)
{
   int i;
   memset(s_kinds, 0, sizeof(s_kinds));
   tile_tags_settings++; /* (nothing there can be kept) */
   for (i = 0; i < 4; i++)
   {
      memset(s_tags[i], 0, sizeof(s_tags[i]));
      s_buffers[i].have = 0;
      s_buffers[i].revision = NEW_REVISION();
   }
}

static void StartPass(unsigned fb, const uint16_t *chr_ram, const uint16_t *dram)
{
   int c;
   tag_buffer *b = Writable(fb, false);
   /* A new stamp; on wrap-around forget every old tag, so a pixel left
    * untouched for 65535 passes can't come back to life. */
   if (++s_next_stamp == 0)
   {
      ForgetAll();
      s_next_stamp = 1;
   }
   b->stamp = s_next_stamp;
   b->blocks = 0;
   b->have_attrs = dram != NULL;
   if (dram)
   {
      memcpy(b->worlds, &dram[0x1D800 >> 1], sizeof(b->worlds));
      memcpy(b->oam, &dram[0x1E000 >> 1], sizeof(b->oam));
   }
   if (tile_tags_on)
      memcpy(b->chr, chr_ram, sizeof(b->chr));
   for (c = 0; tile_tags_on && c < 2048; c++)
   {
      const uint16_t *rows = &b->chr[c * 8];
      b->hash[c] = HashChar(rows);
      b->blank[c] = (rows[0] | rows[1] | rows[2] | rows[3] | rows[4] | rows[5] | rows[6] | rows[7]) == 0;
   }
   /* (Tracking switched on mid-pass: the blocks before this one simply have
    * no tags with this stamp.) */
   b->have = 1;
   b->cpu = 0; /* (the pass draws every pixel of the buffer anew) */
   s_pass_open = 1;
}

void tile_tags_set_detail(tile_tags_detail detail)
{
   if (detail == tile_tags_get_detail())
      return;
   if (tile_tags_on || tile_kinds_on)
   {
      /* What was tracked goes stale while off - nothing to show until the
       * next pass (switched back on: the screen shows tags again once a
       * frame drawn with tracking on is displayed). */
      s_pass_open = 0;
      for (int i = 0; i < 4; i++)
         s_buffers[i].have = 0;
      s_shown[0] = s_shown[1] = -1;
   }
   tile_tags_settings++;
   tile_tags_on = detail == TILE_TAGS_FULL;
   tile_kinds_on = detail == TILE_TAGS_KINDS;
}

tile_tags_detail tile_tags_get_detail(void)
{
   return tile_tags_on ? TILE_TAGS_FULL : tile_kinds_on ? TILE_TAGS_KINDS : TILE_TAGS_OFF;
}

void tile_tags_reset(void)
{
   ForgetAll();
   s_shown[0] = s_shown[1] = -1;
   s_pass_open = 0;
   s_last_fb = -1;
   BUFFER(0)->cpu = BUFFER(1)->cpu = 1;
}

void tile_tags_forget_buffer(unsigned fb, unsigned lr)
{
   tag_buffer *b = Writable(fb, true);
   if (tile_tags_on)
      memset(TAGS(fb, lr), 0, sizeof(s_tags[0][0]));
   if (tile_kinds_on)
      memset(KINDS(fb, lr) - 8, 0, TILE_TAGS_HEIGHT * TILE_KINDS_ROW);
   b->cpu = 1;
   b->source = 0;
   b->revision = NEW_REVISION();
}

void tile_tags_set_fill_mode(int mode)
{
   tile_tags_settings += tile_tags_fill != mode;
   tile_tags_fill = mode;
}

void tile_tags_set_fill_cells(const uint8_t *bits)
{
   tile_tags_settings++;
   if (bits)
      memcpy(tile_tags_fill_cells, bits, sizeof(tile_tags_fill_cells));
   else
      memset(tile_tags_fill_cells, 0, sizeof(tile_tags_fill_cells));
}

void tile_tags_begin_block(const uint8_t *drawing_buffers, const uint16_t *chr_ram, const uint16_t *dram,
                                unsigned block_no, unsigned fb, const uint8_t *jplt, uint64_t source)
{
   tag_buffer *b;
   unsigned lr;
   if (!tile_tags_on && !tile_kinds_on)
      return;
   fb &= 1;
   /* Once per pass (games update tile graphics between frames), or right
    * after tracking was switched on mid-pass. */
   if (block_no == 0 || !s_pass_open || (int)fb != s_last_fb)
   {
      unsigned p;
      StartPass(fb, chr_ram, dram);
      s_kept = 0;
      b = BUFFER(fb);
      b->source = block_no ? 0 : source;
      b->flat = 0;
      if (jplt)
         for (p = 0; p < 4; p++)
            if (jplt[p * 4 + 1] == jplt[p * 4 + 2] && jplt[p * 4 + 2] == jplt[p * 4 + 3])
               b->flat |= 1u << p;
   }
   b = Writable(fb, true); /* (a pass that began before looking ahead goes on in a copy) */
   tile_tags_stamp_bits = (uint64_t)b->stamp << 48;
   if (b->source != source)
      b->source = 0;
   b->revision = block_no == 27 && b->source ? source * 2 + 1 : NEW_REVISION();
   s_last_fb = (int)fb;
   tile_tags_block_base = drawing_buffers;
   tile_tags_blank = b->blank;
   for (lr = 0; lr < 2; lr++)
   {
      tile_tags_dst[lr] = &TAGS(fb, lr)[block_no * 8 * TILE_TAGS_WIDTH];
      tile_kinds_dst[lr] = KINDS(fb, lr) + block_no * 8 * TILE_KINDS_ROW;
      if (tile_kinds_on)
         memset(tile_kinds_dst[lr] - 8, 0, 8 * TILE_KINDS_ROW);
      else if (s_kept) /* (the same stamp as what is there) */
         memset(tile_tags_dst[lr], 0, 8 * TILE_TAGS_WIDTH * sizeof(uint64_t));
   }
   b->blocks |= 1u << block_no;
   tile_tags_world = 0;
}

void tile_tags_keep_pass(unsigned fb)
{
   tag_buffer *b;
   if (!tile_tags_on && !tile_kinds_on)
      return;
   b = Writable(fb, true);
   if (b->cpu)
   {
      b->cpu = 0;
      b->revision = NEW_REVISION();
   }
   s_pass_open = 1;
   s_last_fb = (int)(fb & 1);
   s_kept = 1;
}

void tile_tags_stop(unsigned fb, unsigned block_no)
{
   tag_buffer *b;
   unsigned lr;
   if (!tile_tags_on && !tile_kinds_on)
      return;
   b = Writable(fb, true);
   b->revision = NEW_REVISION();
   b->source = 0;
   b->blocks &= (1u << block_no) - 1;
   for (lr = 0; tile_tags_on && lr < 2; lr++)
      memset(&TAGS(fb, lr)[block_no * 8 * TILE_TAGS_WIDTH], 0, (28 - block_no) * 8 * TILE_TAGS_WIDTH * sizeof(uint64_t));
}

void tile_tags_display(unsigned fb, unsigned lr, bool display_active)
{
   if (tile_tags_on || tile_kinds_on)
      s_shown[lr & 1] = display_active ? (int)(fb & 1) : -1;
}

void tile_tags_cpu_fb_write(unsigned fb, unsigned lr, unsigned offset, unsigned bytes)
{
   /* Pixels the game's CPU writes straight into the framebuffer (not drawn
    * from tiles) - forget whatever tile was there. 4 pixels per byte,
    * 64 bytes per column. */
   unsigned b, p;
   tag_buffer *to;
   if (!tile_tags_on && !tile_kinds_on)
      return;
   to = Writable(fb, true);
   to->cpu = 1;
   to->source = 0;
   to->revision = NEW_REVISION();
   for (b = 0; b < bytes; b++)
   {
      const unsigned o = offset + b;
      const unsigned column = o / 64, row = (o % 64) * 4;
      if (column >= TILE_TAGS_WIDTH || row >= TILE_TAGS_HEIGHT)
         continue;
      for (p = 0; p < 4; p++)
         if (tile_kinds_on)
            KINDS(fb, lr)[(row + p) * TILE_KINDS_ROW + column] = 0;
         else
            TAGS(fb, lr)[(row + p) * TILE_TAGS_WIDTH + column] = 0;
   }
}

bool tile_tags_view(unsigned eye, tile_tags_eye_view *view)
{
   const int fb = s_shown[eye & 1];
   tag_buffer *b;
   if (fb < 0 || !BUFFER(fb)->have)
      return false;
   if (!view)
      return true;
   b = BUFFER(fb);
   view->stamp = b->stamp;
   view->hashes = b->hash;
   view->blank = b->blank;
   view->chr = b->chr;
   view->worlds = b->have_attrs ? b->worlds : NULL;
   view->oam = b->have_attrs ? b->oam : NULL;
   view->cpu_drawn = b->cpu;
   view->flat_obj_palettes = b->flat;
   view->revision = b->revision;
   view->tags = tile_tags_on ? TAGS(fb, eye) : NULL;
   view->kinds = tile_kinds_on ? KINDS(fb, eye) : NULL;
   if (tile_kinds_on && b->blocks != 0x0FFFFFFF)
   {
      /* A pass that was stopped: what an earlier one drew there does not count. */
      unsigned block, lr;
      for (block = 0; block < 28; block++)
         for (lr = 0; !(b->blocks >> block & 1) && lr < 2; lr++)
            memset(KINDS(fb, lr) - 8 + block * 8 * TILE_KINDS_ROW, 0, 8 * TILE_KINDS_ROW);
      b->blocks = 0x0FFFFFFF;
   }
   return true;
}
