/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_SYNTHESIS_H
#include <fontconfig/fontconfig.h>
#include "platform.h"
#include "utf8.h"
#include "ft_internal.h"

/* Fonts through fontconfig and FreeType (ft_internal.h). Opening a font
   is something an application does on every repaint, so the faces and
   the letters drawn from them are kept. */

static i32 g_dpi = 96;

void ft_set_dpi(i32 dpi) { if (dpi >= 48 && dpi <= 960) g_dpi = dpi; }

/* Through long, 64 bits where this backend runs: a long document's
   height in twips times the resolution is past 32. */
i32 ft_twips_to_px(i32 twips) { return (i32)(((long)twips * g_dpi) / 1440); }

i32 ft_px_to_twips(i32 px)
{
    long t = (long)px * 1440;
    return (i32)(t >= 0 ? (t + g_dpi - 1) / g_dpi : t / g_dpi);
}

/* ---- Installed faces, opened ------------------------------------------- */

struct ft_family {
    struct ft_family *next;
    char *file;
    int index;
    wp_bool embolden, slant;   /* the family has no bold or italic: made */
    FT_Face face;
    i32 size;                  /* what it is set to, in 64ths of a pixel */
};

/* What was asked for, and which face answers it. */
typedef struct ft_request {
    struct ft_request *next;
    char name[80];
    u16 style;
    struct ft_family *fam;
} ft_request;

/* Which face has a character the font asked for lacks. */
typedef struct ft_stand_in {
    struct ft_stand_in *next;
    u32 cp;
    u16 style;
    struct ft_family *fam;     /* NULL: no installed font has it */
} ft_stand_in;

typedef struct {
    const struct ft_family *fam;   /* the font asked for; NULL: empty */
    u32 cp;
    i32 size;
    int quarter;
    u8 *bits;
    i32 w, h, left, top, advance;
} ft_kept;

#define FT_KEPT 8192u
#define FT_STYLE_FACE (PLAT_STYLE_BOLD | PLAT_STYLE_ITALIC)

static FT_Library g_lib = NULL;
static wp_bool g_failed = WP_FALSE;
static struct ft_family *g_fams = NULL;
static ft_request *g_reqs = NULL;
static ft_stand_in *g_stand = NULL;
static ft_kept *g_kept = NULL;

static char **g_faces = NULL;
static u32 g_face_count = 0;
static wp_bool g_faces_read = WP_FALSE;

static wp_bool ft_ready(void)
{
    if (g_lib != NULL) return WP_TRUE;
    if (g_failed) return WP_FALSE;
    if (!FcInit() || FT_Init_FreeType(&g_lib) != 0) { g_lib = NULL; g_failed = WP_TRUE; return WP_FALSE; }
    return WP_TRUE;
}

void *ft_library(void) { return ft_ready() ? (void *)g_lib : NULL; }

/* The face fontconfig's answer names, opened once however often it is
   the answer. */
static struct ft_family *open_match(FcPattern *m, u16 style)
{
    FcChar8 *file = NULL;
    int index = 0, weight = FC_WEIGHT_REGULAR, slant = FC_SLANT_ROMAN;
    struct ft_family *f;
    wp_bool embolden, lean;

    if (FcPatternGetString(m, FC_FILE, 0, &file) != FcResultMatch) return NULL;
    (void)FcPatternGetInteger(m, FC_INDEX, 0, &index);
    (void)FcPatternGetInteger(m, FC_WEIGHT, 0, &weight);
    (void)FcPatternGetInteger(m, FC_SLANT, 0, &slant);
    embolden = (wp_bool)((style & PLAT_STYLE_BOLD) != 0 && weight < FC_WEIGHT_DEMIBOLD);
    lean = (wp_bool)((style & PLAT_STYLE_ITALIC) != 0 && slant == FC_SLANT_ROMAN);
    for (f = g_fams; f != NULL; f = f->next)
        if (f->index == index && f->embolden == embolden && f->slant == lean &&
            strcmp(f->file, (const char *)file) == 0) return f;
    f = (struct ft_family *)calloc(1, sizeof *f);
    if (f == NULL) return NULL;
    f->file = (char *)malloc(strlen((const char *)file) + 1);
    if (f->file == NULL) { free(f); return NULL; }
    strcpy(f->file, (const char *)file);
    f->index = index;
    f->embolden = embolden;
    f->slant = lean;
    if (FT_New_Face(g_lib, f->file, (FT_Long)index, &f->face) != 0) { free(f->file); free(f); return NULL; }
    (void)FT_Select_Charmap(f->face, FT_ENCODING_UNICODE);
    f->next = g_fams;
    g_fams = f;
    return f;
}

static FcPattern *new_pattern(u16 style)
{
    FcPattern *p = FcPatternCreate();

    if (p == NULL) return NULL;
    FcPatternAddBool(p, FC_SCALABLE, FcTrue);
    FcPatternAddBool(p, FC_COLOR, FcFalse);
    FcPatternAddInteger(p, FC_WEIGHT, (style & PLAT_STYLE_BOLD) ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(p, FC_SLANT, (style & PLAT_STYLE_ITALIC) ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    return p;
}

static struct ft_family *match_pattern(FcPattern *p, u16 style)
{
    FcResult res;
    FcPattern *m;
    struct ft_family *f = NULL;

    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    m = FcFontMatch(NULL, p, &res);
    if (m != NULL) { f = open_match(m, style); FcPatternDestroy(m); }
    return f;
}

static struct ft_family *find_family(const char *name, const char *generic, u16 style)
{
    ft_request *r;
    FcPattern *p;

    for (r = g_reqs; r != NULL; r = r->next)
        if (r->style == style && strcmp(r->name, name[0] != '\0' ? name : generic) == 0) return r->fam;
    if (!ft_ready() || (p = new_pattern(style)) == NULL) return NULL;
    if (name[0] != '\0') FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)name);
    /* A face with the printer's widths first, if there is one (Liberation,
       Nimbus, TeX Gyre: fontconfig knows them by these names). */
    if (strcmp(generic, "serif") == 0) FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)"Times New Roman");
    if (strcmp(generic, "sans-serif") == 0) FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)"Arial");
    FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)generic);
    r = (ft_request *)calloc(1, sizeof *r);
    if (r == NULL) { FcPatternDestroy(p); return NULL; }
    strcpy(r->name, name[0] != '\0' ? name : generic);
    r->style = style;
    r->fam = match_pattern(p, style);
    FcPatternDestroy(p);
    r->next = g_reqs;
    g_reqs = r;
    return r->fam;
}

/* An installed face with codepoint cp, near `like`'s own kind. */
static struct ft_family *stand_in(const struct ft_family *like, u32 cp, u16 style)
{
    ft_stand_in *s;
    FcPattern *p;
    FcCharSet *cs;

    for (s = g_stand; s != NULL; s = s->next)
        if (s->cp == cp && s->style == style) return s->fam;
    s = (ft_stand_in *)calloc(1, sizeof *s);
    if (s == NULL) return NULL;
    s->cp = cp;
    s->style = style;
    p = new_pattern(style);
    cs = FcCharSetCreate();
    if (p != NULL && cs != NULL) {
        FcCharSetAddChar(cs, (FcChar32)cp);
        FcPatternAddCharSet(p, FC_CHARSET, cs);
        if (like->face->family_name != NULL)
            FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)like->face->family_name);
        s->fam = match_pattern(p, style);
        if (s->fam != NULL && FT_Get_Char_Index(s->fam->face, (FT_ULong)cp) == 0) s->fam = NULL;
    }
    if (cs != NULL) FcCharSetDestroy(cs);
    if (p != NULL) FcPatternDestroy(p);
    s->next = g_stand;
    g_stand = s;
    return s->fam;
}

static wp_bool set_size(struct ft_family *f, i32 size)
{
    if (f->size == size) return WP_TRUE;
    if (FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)size, 72, 72) != 0) return WP_FALSE;
    f->size = size;
    return WP_TRUE;
}

/* ---- Letters ------------------------------------------------------------ */

static void draw_letter(ft_kept *k, const ft_font *f, u32 cp, int quarter)
{
    struct ft_family *fam = f->fam;
    FT_UInt gi = FT_Get_Char_Index(fam->face, (FT_ULong)cp);
    FT_GlyphSlot g;
    i32 y;

    if (gi == 0 && cp >= 0x80) {
        struct ft_family *other = stand_in(fam, cp, (u16)(f->style & FT_STYLE_FACE));
        if (other != NULL) { fam = other; gi = FT_Get_Char_Index(fam->face, (FT_ULong)cp); }
    }
    /* Light hinting: stems on whole rows, widths as designed. */
    if (!set_size(fam, f->size) || FT_Load_Glyph(fam->face, gi, FT_LOAD_TARGET_LIGHT) != 0) {
        k->advance = f->size / 2;
        return;
    }
    g = fam->face->glyph;
    k->advance = (i32)((g->linearHoriAdvance + 512) >> 10);   /* 16.16 to 64ths */
    if (fam->embolden) {
        FT_Pos before = g->advance.x;
        FT_GlyphSlot_Embolden(g);
        k->advance += (i32)(g->advance.x - before);
    }
    if (fam->slant) FT_GlyphSlot_Oblique(g);
    if (quarter != 0 && g->format == FT_GLYPH_FORMAT_OUTLINE) FT_Outline_Translate(&g->outline, quarter * 16, 0);
    if (FT_Render_Glyph(g, FT_RENDER_MODE_NORMAL) != 0 || g->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY ||
        g->bitmap.width == 0 || g->bitmap.rows == 0) return;
    k->bits = (u8 *)malloc((size_t)g->bitmap.width * g->bitmap.rows);
    if (k->bits == NULL) return;
    k->w = (i32)g->bitmap.width;
    k->h = (i32)g->bitmap.rows;
    k->left = (i32)g->bitmap_left;
    k->top = (i32)g->bitmap_top;
    for (y = 0; y < k->h; y++)
        memcpy(k->bits + y * k->w, g->bitmap.buffer + (long)y * g->bitmap.pitch, (size_t)k->w);
}

void ft_letter(const ft_font *f, u32 cp, int quarter, ft_glyph *out)
{
    ft_kept *k;
    unsigned long h;

    memset(out, 0, sizeof *out);
    if (f->fam == NULL) return;
    if (g_kept == NULL) {
        g_kept = (ft_kept *)calloc(FT_KEPT, sizeof *g_kept);
        if (g_kept == NULL) return;
    }
    h = ((unsigned long)cp * 4ul + (unsigned long)quarter) * 31ul + (unsigned long)f->size * 1237ul +
        ((unsigned long)f->fam >> 4) * 7ul;
    k = &g_kept[h % FT_KEPT];
    if (k->fam != f->fam || k->cp != cp || k->size != f->size || k->quarter != quarter) {
        free(k->bits);
        memset(k, 0, sizeof *k);
        k->fam = f->fam;
        k->cp = cp;
        k->size = f->size;
        k->quarter = quarter;
        draw_letter(k, f, cp, quarter);
    }
    out->bits = k->bits;
    out->w = k->w;
    out->h = k->h;
    out->left = k->left;
    out->top = k->top;
    out->advance = k->advance;
}

/* A run's width, in 64ths of a pixel. */
static long text_width(const ft_font *f, const u8 *utf8, u32 len)
{
    u32 pos = 0;
    long w = 0;

    while (pos < len) {
        u32 cp, n = utf8_decode(utf8 + pos, len - pos, &cp);
        ft_glyph g;

        if (n == 0) { n = 1; cp = 0xFFFDu; }
        ft_letter(f, cp, 0, &g);
        w += g.advance + ((f->style & PLAT_STYLE_OUTLINE) ? 64 : 0);   /* draw_ft.c's hollow letters */
        pos += n;
    }
    return w;
}

/* ---- The seam ----------------------------------------------------------- */

/* The families that can set this text: scalable, and with the Latin
   letters -- a desktop's font packages bring a hundred for single
   scripts, which stand_in finds when a character needs one. */
static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void read_faces(void)
{
    FcPattern *p;
    FcObjectSet *os;
    FcFontSet *fs;
    FcCharSet *latin;
    int i;
    u32 n, kept = 0;

    if (g_faces_read || !ft_ready()) return;
    g_faces_read = WP_TRUE;
    p = FcPatternCreate();
    os = FcObjectSetBuild(FC_FAMILY, FC_CHARSET, (char *)NULL);
    latin = FcCharSetCreate();
    FcPatternAddBool(p, FC_SCALABLE, FcTrue);
    for (i = 'A'; i <= 'Z'; i++) { FcCharSetAddChar(latin, (FcChar32)i); FcCharSetAddChar(latin, (FcChar32)(i + 32)); }
    fs = FcFontList(NULL, p, os);
    if (fs != NULL && fs->nfont > 0 && (g_faces = (char **)calloc((size_t)fs->nfont, sizeof *g_faces)) != NULL) {
        for (i = 0; i < fs->nfont; i++) {
            FcChar8 *name = NULL;
            FcCharSet *cs = NULL;

            if (FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &name) != FcResultMatch || name[0] == '.') continue;
            if (FcPatternGetCharSet(fs->fonts[i], FC_CHARSET, 0, &cs) != FcResultMatch ||
                !FcCharSetIsSubset(latin, cs)) continue;
            g_faces[g_face_count] = (char *)malloc(strlen((const char *)name) + 1);
            if (g_faces[g_face_count] == NULL) break;
            strcpy(g_faces[g_face_count++], (const char *)name);
        }
        qsort(g_faces, g_face_count, sizeof *g_faces, by_name);
        for (n = 0; n < g_face_count; n++) {
            if (kept > 0 && strcmp(g_faces[kept - 1], g_faces[n]) == 0) free(g_faces[n]);
            else g_faces[kept++] = g_faces[n];
        }
        g_face_count = kept;
    }
    if (fs != NULL) FcFontSetDestroy(fs);
    FcCharSetDestroy(latin);
    FcObjectSetDestroy(os);
    FcPatternDestroy(p);
}

u32 plat_font_face_count(void)
{
    read_faces();
    return g_face_count > 1 ? g_face_count : 0u;
}

wp_status plat_font_face_name(u32 index, u8 *utf8_out, u32 cap, u32 *len_out)
{
    u32 n;

    *len_out = 0;
    if (index >= plat_font_face_count()) return WP_RANGE;
    n = (u32)strlen(g_faces[index]);
    if (n > cap) n = cap;
    memcpy(utf8_out, g_faces[index], n);
    *len_out = n;
    return WP_OK;
}

wp_status plat_font_open(const u8 *utf8_font_name, u32 name_len,
                          i32 size_twips, u16 style_flags, plat_font **out)
{
    static const char *const k_generic[3] = { "serif", "sans-serif", "monospace" };
    ft_font *f;
    char name[80];
    const char *generic;

    if (out == NULL) return WP_ERR;
    f = (ft_font *)mem_alloc((u32)sizeof *f);
    if (f == NULL) return WP_NOMEM;
    memset(f, 0, sizeof *f);
    f->style = style_flags;
    f->size = (i32)((long)size_twips * g_dpi * 64 / 1440);
    if (f->size < 4 * 64) f->size = 4 * 64;
    plat_paper_face_init(&f->paper, utf8_font_name, name_len, size_twips, style_flags);
    /* A name fontconfig does not know (Dutch, Swiss) gets the desktop's
       own serif, sans or monospace, whichever the paper face says it is;
       no name and no family is the fixed-pitch face, as everywhere --
       unless the layout is paper's, whose widths for it are Times', and
       a fixed-pitch face squeezed into those cannot be read. */
    if (name_len > sizeof name - 1u) name_len = (u32)sizeof name - 1u;
    if (name_len > 0) memcpy(name, utf8_font_name, name_len);
    name[name_len] = '\0';
    generic = (name_len == 0 && (style_flags & PLAT_FAMILY_MASK) == 0 && !plat_metrics_paper()) ? k_generic[2]
                                                                       : k_generic[(f->paper.face / 4) % 3];
    f->fam = find_family(name, generic, (u16)(style_flags & FT_STYLE_FACE));
    *out = (plat_font *)f;
    return WP_OK;
}

void plat_font_close(plat_font *f)
{
    if (f != NULL) mem_free(f);
}

wp_status plat_font_metrics_get(plat_font *f, plat_font_metrics *out)
{
    ft_font *ff = (ft_font *)f;

    if (ff == NULL || out == NULL) return WP_ERR;
    if (plat_metrics_paper()) { plat_paper_metrics(&ff->paper, out); return WP_OK; }
    out->ascent = ft_px_to_twips(ff->size / 64);
    out->descent = 0;
    out->leading = 0;
    if (ff->fam != NULL && set_size(ff->fam, ff->size)) {
        const FT_Size_Metrics *m = &ff->fam->face->size->metrics;
        out->ascent = ft_px_to_twips((i32)((m->ascender + 63) >> 6));
        out->descent = ft_px_to_twips((i32)((-m->descender + 63) >> 6));
    }
    return WP_OK;
}

wp_status plat_measure_text(plat_font *f, const u8 *utf8, u32 len, i32 *width_twips_out)
{
    ft_font *ff = (ft_font *)f;

    if (ff == NULL || width_twips_out == NULL) return WP_ERR;
    if (plat_metrics_paper()) return plat_paper_measure(&ff->paper, utf8, len, width_twips_out);
    *width_twips_out = (i32)((text_width(ff, utf8, len) * 1440 + g_dpi * 32) / ((long)g_dpi * 64));
    return WP_OK;
}

void ft_shutdown(void)
{
    u32 i;

    if (g_kept != NULL) for (i = 0; i < FT_KEPT; i++) free(g_kept[i].bits);
    free(g_kept);
    g_kept = NULL;
    while (g_reqs != NULL) { ft_request *r = g_reqs; g_reqs = r->next; free(r); }
    while (g_stand != NULL) { ft_stand_in *s = g_stand; g_stand = s->next; free(s); }
    while (g_fams != NULL) {
        struct ft_family *f = g_fams;
        g_fams = f->next;
        FT_Done_Face(f->face);
        free(f->file);
        free(f);
    }
    for (i = 0; i < g_face_count; i++) free(g_faces[i]);
    free(g_faces);
    g_faces = NULL;
    g_face_count = 0;
    g_faces_read = WP_FALSE;
    if (g_lib != NULL) FT_Done_FreeType(g_lib);
    g_lib = NULL;
}
