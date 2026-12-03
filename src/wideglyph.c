/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>
#include "platform.h"
#include "wideglyph.h"
#include "utf8.h"

/* -- Which characters are wide ----------------------------------------- */

/* utf8.h's: the engine lays text out by the same table. */
wp_bool rp_wide_is(u32 cp)
{
    return utf8_east_asian_wide(cp);
}

/* -- The file ------------------------------------------------------------ */

#define WIDE_PATH_MAX 160
#define WIDE_DIR_ENTRY 36          /* page u16, first u16, 32 bytes of bits */
#define WIDE_GLYPH_BYTES 32

/* The cache: 8-way, 512 glyphs (about 19 KB) where the memory is there,
   else 256, else 128. A screen of Japanese shows a few hundred different
   characters, and every one the cache cannot hold is read again at each
   redraw -- of every rectangle a closing dialog uncovers -- which a first
   cut of 128 4-way made seconds long on an ST (2026-12-02). A set by a
   multiplicative hash, so neighbouring kana and the Kanji of one text
   spread over all of them. */
#define WIDE_WAYS 8
#ifdef __DOS__
/* Text mode reads a glyph once, into the adapter's font (draw_dos.c),
   and its heap is what 640 KB leaves: a token cache. */
#define WIDE_SLOTS_MAX 16
#define WIDE_SLOTS_MIN 8
#else
#define WIDE_SLOTS_MAX 512
#define WIDE_SLOTS_MIN 128
#endif

typedef struct {
    u32 cp;                        /* 0: empty */
    u16 rows[16];
    u8 age;                        /* 0 the newest in its set */
    u8 pad_[3];
} wide_slot;

static char g_path[WIDE_PATH_MAX];
static plat_file *g_file = NULL;
static wp_bool g_failed = WP_FALSE;     /* tried and could not: until set again */
static u8 *g_dir = NULL;                /* the page directory */
static u16 g_pages = 0;
static u32 g_glyphs = 0;
static u32 g_glyph_at = 0;              /* the file offset of glyph 0 */
static wide_slot *g_cache = NULL;
static u32 g_sets = 0;                  /* a power of two */

static u16 be16(const u8 *p) { return (u16)(((u16)p[0] << 8) | p[1]); }
static u32 be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

void rp_wide_release(void)
{
    if (g_file != NULL) plat_file_close(g_file);
    if (g_dir != NULL) mem_free(g_dir);
    if (g_cache != NULL) mem_free(g_cache);
    g_file = NULL;
    g_dir = NULL;
    g_cache = NULL;
    g_pages = 0;
    g_glyphs = 0;
    g_sets = 0;
}

void rp_wide_set_file(const char *native_path)
{
    u32 n = native_path != NULL ? (u32)strlen(native_path) : 0;

    rp_wide_release();
    g_failed = WP_FALSE;
    if (n >= WIDE_PATH_MAX) n = 0;
    memcpy(g_path, native_path != NULL ? native_path : "", n);
    g_path[n] = '\0';
}

static wp_bool read_exact(u8 *buf, u32 n)
{
    u32 got = 0;

    return (wp_bool)(plat_file_read(g_file, buf, n, &got) == WP_OK && got == n);
}

/* Opens the file and reads its directory; WP_FALSE (and g_failed) when
   there is none or it is not one. */
static wp_bool open_file(void)
{
    u8 head[16];
    u32 dir_bytes, slots = 0;

    if (g_file != NULL) return WP_TRUE;
    if (g_failed || g_path[0] == '\0') return WP_FALSE;
    g_failed = WP_TRUE;
    if (plat_file_open(g_path, PLAT_FILE_READ, &g_file) != WP_OK) { g_file = NULL; return WP_FALSE; }
    if (!read_exact(head, 16) || memcmp(head, "RWCJ", 4) != 0 || be16(head + 4) != 1 ||
        head[6] != 16 || head[7] != 16) {
        rp_wide_release();
        return WP_FALSE;
    }
    g_pages = be16(head + 10);
    g_glyphs = be32(head + 12);
    dir_bytes = (u32)g_pages * WIDE_DIR_ENTRY;
    g_glyph_at = 16 + dir_bytes;
    g_dir = (u8 *)mem_alloc(dir_bytes > 0 ? dir_bytes : 1);
    for (slots = WIDE_SLOTS_MAX; slots >= WIDE_SLOTS_MIN && g_dir != NULL; slots /= 2) {
        g_cache = (wide_slot *)mem_alloc((u32)(slots * sizeof(wide_slot)));
        if (g_cache != NULL) break;
    }
    if (g_dir == NULL || g_cache == NULL || !read_exact(g_dir, dir_bytes)) {
        rp_wide_release();
        return WP_FALSE;
    }
    g_sets = slots / WIDE_WAYS;
    memset(g_cache, 0, slots * sizeof(wide_slot));
    g_failed = WP_FALSE;
    return WP_TRUE;
}

static u8 bits_in(u8 b)
{
    u8 n = 0;

    while (b != 0) { n = (u8)(n + (b & 1u)); b = (u8)(b >> 1); }
    return n;
}

/* cp's glyph index in the file, or -1 when it has none. */
static i32 glyph_index(u32 cp)
{
    u32 lo = 0, hi = g_pages, page = cp >> 8;

    if (cp > 0xFFFF) return -1;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        const u8 *e = g_dir + mid * WIDE_DIR_ENTRY;
        u32 p = be16(e);
        if (p == page) {
            const u8 *bits = e + 4;
            u32 at = cp & 0xFF, i;
            u32 index = be16(e + 2);
            if (!(bits[at >> 3] & (0x80u >> (at & 7)))) return -1;
            for (i = 0; i < (at >> 3); i++) index += bits_in(bits[i]);
            index += bits_in((u8)(bits[at >> 3] >> (8 - (at & 7))));
            return index < g_glyphs ? (i32)index : -1;
        }
        if (p < page) lo = mid + 1; else hi = mid;
    }
    return -1;
}

const u16 *rp_wide_rows(u32 cp)
{
    wide_slot *set, *victim;
    u8 buf[WIDE_GLYPH_BYTES];
    i32 gi;
    u32 w, r;

    if (cp == 0 || !rp_wide_is(cp) || !open_file()) return NULL;
    set = g_cache + (((u32)(cp * 2654435761UL) >> 16) & (g_sets - 1)) * WIDE_WAYS;
    for (w = 0; w < WIDE_WAYS; w++) {
        if (set[w].cp == cp) {
            u32 k;
            for (k = 0; k < WIDE_WAYS; k++) if (set[k].age < set[w].age) set[k].age++;
            set[w].age = 0;
            return set[w].rows;
        }
    }
    gi = glyph_index(cp);
    if (gi < 0) return NULL;
    if (plat_file_seek(g_file, (i32)(g_glyph_at + (u32)gi * WIDE_GLYPH_BYTES), PLAT_SEEK_SET) != WP_OK ||
        !read_exact(buf, WIDE_GLYPH_BYTES)) {
        return NULL;
    }
    /* The oldest way, or an empty one. */
    victim = set;
    for (w = 0; w < WIDE_WAYS; w++) {
        if (set[w].cp == 0) { victim = &set[w]; break; }
        if (set[w].age > victim->age) victim = &set[w];
    }
    for (w = 0; w < WIDE_WAYS; w++) if (set[w].age < WIDE_WAYS - 1) set[w].age++;
    victim->cp = cp;
    victim->age = 0;
    for (r = 0; r < 16; r++) victim->rows[r] = be16(buf + r * 2);
    return victim->rows;
}
