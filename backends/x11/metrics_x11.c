/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <X11/Xlib.h>
#include "platform.h"
#include "glyphrun.h"
#include "x11_internal.h"

/* X11 core fonts through Xlib (x11_internal.h says why a point is a
   pixel and why ISO-8859-1). */

i32 x11_twips_to_px(i32 twips) { return twips / X11_TWIPS_PER_POINT; }
i32 x11_px_to_twips(i32 px) { return px * X11_TWIPS_PER_POINT; }

static Display *g_dpy = NULL;

void x11_metrics_init(Display *dpy) { g_dpy = dpy; }
Display *x11_metrics_display(void) { return g_dpy; }

/* ---- The families, for a font menu ------------------------------------
   Every family the server has in ISO-8859-1, medium and upright, from
   its XLFD names (-foundry-FAMILY-weight-slant-...), each once, read on
   first use. A server's font path rarely changes under a running word
   processor. */
#define X11_MAX_FACES 64
#define X11_FACE_CAP 40
static char g_faces[X11_MAX_FACES][X11_FACE_CAP];
static u32 g_face_count = 0;
static wp_bool g_faces_read = WP_FALSE;

/* The n'th '-'-separated field of an XLFD name (0 is the empty one
   before the first '-'), copied into out; WP_FALSE if it has fewer. */
static wp_bool xlfd_field(const char *name, int n, char *out, u32 cap)
{
    const char *p = name;
    u32 k = 0;
    int i;

    for (i = 0; i < n; i++) {
        p = strchr(p, '-');
        if (p == NULL) return WP_FALSE;
        p++;
    }
    while (p[k] != '\0' && p[k] != '-' && k + 1 < cap) { out[k] = p[k]; k++; }
    out[k] = '\0';
    return WP_TRUE;
}

static void read_faces(void)
{
    char **names;
    int count = 0, i;

    if (g_faces_read || g_dpy == NULL) return;
    g_faces_read = WP_TRUE;
    names = XListFonts(g_dpy, "-*-*-medium-r-normal--*-*-*-*-*-*-iso8859-1", 2000, &count);
    if (names == NULL) return;
    for (i = 0; i < count && g_face_count < X11_MAX_FACES; i++) {
        char fam[X11_FACE_CAP];
        u32 k;
        wp_bool dup = WP_FALSE;

        if (!xlfd_field(names[i], 2, fam, (u32)sizeof fam) || fam[0] == '\0') continue;
        if (strcmp(fam, "nil") == 0 || strcmp(fam, "fixed") == 0 || strcmp(fam, "cursor") == 0)
            continue;   /* the server's own odds and ends, not faces to set text in */
        for (k = 0; k < g_face_count; k++)
            if (strcmp(g_faces[k], fam) == 0) { dup = WP_TRUE; break; }
        if (dup) continue;
        strcpy(g_faces[g_face_count++], fam);
    }
    XFreeFontNames(names);
}

static const char *face_name_at(u32 index, void *user)
{
    (void)user;
    return g_faces[index];
}

u32 plat_font_face_count(void)
{
    read_faces();
    return (g_face_count > 1) ? g_face_count : 0u;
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

/* ---- Opening a face -----------------------------------------------------
   The size nearest px among the server's names for this family, weight
   and slant: an exact one, a scalable one (pixel size 0) asked for at
   px, or the nearest bitmap size. Loads it into *out; WP_FALSE if the
   server has the combination in no size. */
static wp_bool load_nearest(const char *family, const char *weight, const char *slant,
                            i32 px, XFontStruct **out)
{
    char pat[160], best[256];
    char **names;
    int count = 0, i;
    long best_d = -1;
    wp_bool scalable = WP_FALSE;
    char scal[256];

    sprintf(pat, "-*-%.40s-%.12s-%.2s-normal--*-*-*-*-*-*-iso8859-1", family, weight, slant);
    names = XListFonts(g_dpy, pat, 500, &count);
    if (names == NULL) return WP_FALSE;
    best[0] = '\0';
    scal[0] = '\0';
    for (i = 0; i < count; i++) {
        char f[16];
        long sz, d;

        if (!xlfd_field(names[i], 7, f, (u32)sizeof f)) continue;
        sz = atol(f);
        if (sz == 0) {   /* scalable: remembered, used if no bitmap size is exact */
            if (!scalable && strlen(names[i]) < sizeof scal) { strcpy(scal, names[i]); scalable = WP_TRUE; }
            continue;
        }
        d = sz > px ? sz - px : px - sz;
        if (best_d < 0 || d < best_d) {
            best_d = d;
            if (strlen(names[i]) < sizeof best) strcpy(best, names[i]);
        }
    }
    XFreeFontNames(names);
    if (scalable && best_d != 0) {
        /* The scalable name's foundry, at the pixel size asked for. */
        char fdry[40];
        if (xlfd_field(scal, 1, fdry, (u32)sizeof fdry)) {
            sprintf(best, "-%.38s-%.40s-%.12s-%.2s-normal--%ld-*-*-*-*-*-iso8859-1",
                    fdry, family, weight, slant, (long)px);
            *out = XLoadQueryFont(g_dpy, best);
            if (*out != NULL) return WP_TRUE;
        }
    }
    if (best[0] == '\0') return WP_FALSE;
    *out = XLoadQueryFont(g_dpy, best);
    return (wp_bool)(*out != NULL);
}

/* The generic family's usual X name: what a request falls back on when
   the server has nothing called what the document asked for. */
static const char *family_default(u16 style_flags)
{
    switch ((style_flags & PLAT_FAMILY_MASK) >> PLAT_FAMILY_SHIFT) {
    case 1:  return "times";         /* roman */
    case 2:  return "helvetica";     /* swiss */
    case 3:  return "courier";       /* modern: fixed pitch */
    default: return "helvetica";
    }
}

wp_status plat_font_open(const u8 *utf8_font_name, u32 name_len,
                          i32 size_twips, u16 style_flags, plat_font **out)
{
    x11_font *f;
    char family[X11_FACE_CAP];
    const char *weights_bold[3];
    const char *slants_it[2];
    i32 px;
    int wi, si;
    wp_bool bold = (wp_bool)((style_flags & PLAT_STYLE_BOLD) != 0);
    wp_bool italic = (wp_bool)((style_flags & PLAT_STYLE_ITALIC) != 0);

    if (out == NULL) return WP_ERR;
    f = (x11_font *)mem_alloc((u32)sizeof(x11_font));
    if (f == NULL) return WP_NOMEM;
    memset(f, 0, sizeof *f);
    px = x11_twips_to_px(size_twips);
    if (px < 4) px = 4;
    f->size_px = px;
    f->style = style_flags;
    plat_paper_face_init(&f->paper, utf8_font_name, name_len, size_twips, style_flags);

    /* An empty name with no family is the fixed-pitch face, as on every
       other backend; a name is matched among the server's families
       (plat_font_pick), else the family's usual face. */
    strcpy(family, (name_len == 0 && (style_flags & PLAT_FAMILY_MASK) == 0) ? "courier"
                                                                            : family_default(style_flags));
    if (name_len > 0 || (style_flags & PLAT_FAMILY_MASK) != 0) {
        i32 at;
        read_faces();
        at = plat_font_pick(face_name_at, NULL, g_face_count, utf8_font_name, name_len, style_flags);
        if (at >= 0) strcpy(family, g_faces[at]);
    }

    weights_bold[0] = bold ? "bold" : "medium";
    weights_bold[1] = bold ? "demibold" : "regular";
    weights_bold[2] = bold ? "black" : "book";
    slants_it[0] = italic ? "i" : "r";
    slants_it[1] = italic ? "o" : "r";

    if (g_dpy != NULL) {
        for (wi = 0; wi < 3 && f->fs == NULL; wi++)
            for (si = 0; si < 2 && f->fs == NULL; si++)
                (void)load_nearest(family, weights_bold[wi], slants_it[si], px, &f->fs);
        if (f->fs == NULL && bold) {
            /* No bold of it: the medium, drawn twice a pixel apart. */
            for (si = 0; si < 2 && f->fs == NULL; si++)
                (void)load_nearest(family, "medium", slants_it[si], px, &f->fs);
            if (f->fs != NULL) f->synth_bold = WP_TRUE;
        }
        if (f->fs == NULL && strcmp(family, "courier") != 0)
            (void)load_nearest("courier", bold ? "bold" : "medium", italic ? "o" : "r", px, &f->fs);
        if (f->fs == NULL) f->fs = XLoadQueryFont(g_dpy, "fixed");
    }
    if (f->fs != NULL) {
        f->prop = (wp_bool)(XTextWidth(f->fs, "i", 1) != XTextWidth(f->fs, "m", 1));
    }
    *out = (plat_font *)f;
    return WP_OK;
}

void plat_font_close(plat_font *f)
{
    x11_font *xf = (x11_font *)f;
    if (xf == NULL) return;
    if (xf->fs != NULL && g_dpy != NULL) XFreeFont(g_dpy, xf->fs);
    mem_free(xf);
}

wp_status plat_font_metrics_get(plat_font *f, plat_font_metrics *out)
{
    x11_font *xf = (x11_font *)f;

    if (xf == NULL || out == NULL) return WP_ERR;
    if (plat_metrics_paper()) { plat_paper_metrics(&xf->paper, out); return WP_OK; }
    if (xf->fs == NULL) {
        out->ascent = x11_px_to_twips(xf->size_px);
        out->descent = 0;
        out->leading = 0;
        return WP_OK;
    }
    out->ascent  = x11_px_to_twips((i32)xf->fs->ascent);
    out->descent = x11_px_to_twips((i32)xf->fs->descent);
    out->leading = 0;   /* folded into ascent and descent, as X gives them */
    {
        /* A Kanji is 16 rows from a 12-pixel cell up: taller than a
           13-pixel font's, it ran into the line above (T28.4). */
        i32 above, below;
        x11_wide_extent(xf, &above, &below);
        out->wide_ascent = above > (i32)xf->fs->ascent ? x11_px_to_twips(above) : 0;
        out->wide_descent = below > (i32)xf->fs->descent ? x11_px_to_twips(below) : 0;
    }
    return WP_OK;
}

wp_status plat_measure_text(plat_font *f, const u8 *utf8, u32 len,
                             i32 *width_twips_out)
{
    x11_font *xf = (x11_font *)f;
    char buf[256];
    u32 n, out_len, unmapped;
    i32 px;
    wp_status st;

    if (xf == NULL || width_twips_out == NULL) return WP_ERR;
    if (plat_metrics_paper()) return plat_paper_measure(&xf->paper, utf8, len, width_twips_out);
    if (xf->fs == NULL) { *width_twips_out = 0; return WP_OK; }

    n = (len < (u32)sizeof(buf)) ? len : (u32)sizeof(buf);
    if (rp_glyphrun_needed(utf8, n)) {
        px = x11_glyphrun(NULL, xf, 0, 0, utf8, n, 0, 0, 0);
    } else {
        st = plat_utf8_to_native(utf8, n, (u8 *)buf, (u32)sizeof(buf), &out_len, &unmapped);
        if (st != WP_OK) return st;
        px = (i32)XTextWidth(xf->fs, buf, (int)out_len);
        if (xf->style & PLAT_STYLE_OUTLINE) px += (i32)out_len;   /* draw_x11.c's outline_text */
    }
    if (xf->synth_bold && px > 0) px += 1;
    *width_twips_out = x11_px_to_twips(px);
    return WP_OK;
}
