/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include <arch/zx/esxdos.h>
#include "platform.h"

/* Files through esxDOS: a DivMMC or DivIDE on a 48K, 128K or +2, and
   the Next, whose NextZXOS answers the same calls. A path is esxDOS's
   own ("/DOCS/LETTER.TXT", or relative to its current directory).

   esxDOS answers an error as 255 (a handle) or -1 (a count); a handle
   of 255 is never a file. A read or write moves at most 65535 bytes at
   a time on a 16-bit machine, so a bigger one goes in pieces. */

#define ZX_BAD_HANDLE 255
#define ZX_CHUNK      16384u

typedef struct {
    u8 handle;
} zx_file;

static u8 open_handle(const char *path, u8 mode)
{
    return (u8)esxdos_f_open((void *)path, mode);
}

wp_status plat_file_open(const char *native_path, plat_file_mode mode,
                          plat_file **out)
{
    zx_file *f;
    u8 h;

    if (native_path == NULL || out == NULL) return WP_ERR;
    *out = NULL;
    switch (mode) {
    case PLAT_FILE_READ:
        h = open_handle(native_path, ESXDOS_MODE_R | ESXDOS_MODE_OE);
        break;
    case PLAT_FILE_WRITE:
        h = open_handle(native_path, ESXDOS_MODE_W | ESXDOS_MODE_CT);
        break;
    case PLAT_FILE_APPEND:
        h = open_handle(native_path, ESXDOS_MODE_W | ESXDOS_MODE_OC);
        if (h != ZX_BAD_HANDLE) {
            struct esxdos_stat st;
            if (esxdos_f_fstat(h, &st) != 0
                || esxdos_f_seek(h, st.size, ESXDOS_SEEK_SET) == 0xFFFFFFFFuL) {
                esxdos_f_close(h);
                h = ZX_BAD_HANDLE;
            }
        }
        break;
    default:
        return WP_ERR;
    }
    if (h == ZX_BAD_HANDLE) return WP_ERR;
    f = (zx_file *)mem_alloc((u32)sizeof(zx_file));
    if (f == NULL) { esxdos_f_close(h); return WP_NOMEM; }
    f->handle = h;
    *out = (plat_file *)f;
    return WP_OK;
}

wp_status plat_file_read(plat_file *pf, u8 *buf, u32 cap, u32 *out_len)
{
    zx_file *f = (zx_file *)pf;
    u32 done = 0;

    if (out_len) *out_len = 0;
    if (f == NULL) return WP_ERR;
    while (done < cap) {
        u16 want = (u16)((cap - done) > ZX_CHUNK ? ZX_CHUNK : (cap - done));
        int got = esxdos_f_read(f->handle, buf + done, want);
        if (got < 0) { if (out_len) *out_len = 0; return WP_ERR; }
        done += (u32)(u16)got;
        if ((u16)got < want) break;
    }
    if (out_len) *out_len = done;
    return WP_OK;
}

wp_status plat_file_write(plat_file *pf, const u8 *buf, u32 len)
{
    zx_file *f = (zx_file *)pf;
    u32 done = 0;

    if (f == NULL) return WP_ERR;
    while (done < len) {
        u16 want = (u16)((len - done) > ZX_CHUNK ? ZX_CHUNK : (len - done));
        int put = esxdos_f_write(f->handle, (void *)(buf + done), want);
        if (put < 0 || (u16)put != want) return WP_ERR;
        done += want;
    }
    return WP_OK;
}

wp_status plat_file_size(plat_file *pf, u32 *size_out)
{
    zx_file *f = (zx_file *)pf;
    struct esxdos_stat st;

    if (f == NULL || size_out == NULL) return WP_ERR;
    if (esxdos_f_fstat(f->handle, &st) != 0) return WP_ERR;
    *size_out = st.size;
    return WP_OK;
}

wp_status plat_file_tell(plat_file *pf, u32 *pos_out)
{
    zx_file *f = (zx_file *)pf;

    if (f == NULL || pos_out == NULL) return WP_ERR;
    *pos_out = esxdos_f_fgetpos(f->handle);
    return *pos_out == 0xFFFFFFFFuL ? WP_ERR : WP_OK;
}

wp_status plat_file_seek(plat_file *pf, i32 offset, plat_seek_whence whence)
{
    zx_file *f = (zx_file *)pf;
    u32 base, target;

    if (f == NULL) return WP_ERR;
    switch (whence) {
    case PLAT_SEEK_SET: base = 0; break;
    case PLAT_SEEK_CUR: if (plat_file_tell(pf, &base) != WP_OK) return WP_ERR; break;
    case PLAT_SEEK_END: if (plat_file_size(pf, &base) != WP_OK) return WP_ERR; break;
    default: return WP_ERR;
    }
    if (offset < 0 && (u32)(-offset) > base) return WP_ERR;
    target = (u32)((i32)base + offset);
    return esxdos_f_seek(f->handle, target, ESXDOS_SEEK_SET) == 0xFFFFFFFFuL ? WP_ERR : WP_OK;
}

void plat_file_close(plat_file *pf)
{
    zx_file *f = (zx_file *)pf;

    if (f == NULL) return;
    esxdos_f_close(f->handle);
    mem_free(f);
}

wp_status plat_file_flush(plat_file *pf)
{
    zx_file *f = (zx_file *)pf;

    if (f == NULL) return WP_ERR;
    return esxdos_f_sync(f->handle) == 0 ? WP_OK : WP_ERR;
}

wp_status plat_file_exists(const char *native_path, wp_bool *exists_out)
{
    u8 h;

    if (native_path == NULL || exists_out == NULL) return WP_ERR;
    h = open_handle(native_path, ESXDOS_MODE_R | ESXDOS_MODE_OE);
    *exists_out = (wp_bool)(h != ZX_BAD_HANDLE);
    if (h != ZX_BAD_HANDLE) esxdos_f_close(h);
    return WP_OK;
}

wp_status plat_file_delete(const char *native_path)
{
    wp_bool there;

    if (plat_file_exists(native_path, &there) != WP_OK || !there) return WP_ERR;
    return esxdos_f_unlink((void *)native_path) == 0 ? WP_OK : WP_ERR;
}

/* `to`'s directory: the part of `from` before its last '/', then `to`'s
   last part. */
static wp_bool target_path(const char *from, const char *to, char *out, u16 cap)
{
    const char *name = to, *p;
    u16 dir_len = 0, i = 0;

    for (p = to; *p; p++) if (*p == '/') name = p + 1;
    for (p = from; *p; p++) if (*p == '/') dir_len = (u16)(p - from + 1);
    while (i < dir_len) { if (i + 1 >= cap) return WP_FALSE; out[i] = from[i]; i++; }
    while (*name) { if (i + 1 >= cap) return WP_FALSE; out[i++] = *name++; }
    out[i] = '\0';
    return WP_TRUE;
}

/* esxDOS 0.8 on a 48K or 128K has no rename call a program can rely on
   (NextZXOS's F_RENAME is not there), so a file is renamed by copying
   it and deleting the old one -- after checking `to` is not there, so a
   file is never replaced. A copy that fails is removed and the original
   kept. */
wp_status plat_file_rename(const char *from, const char *to)
{
    static char target[ESXDOS_PATH_MAX];
    static u8 buf[512];
    wp_bool there;
    u8 src, dst;
    int got;
    wp_status st = WP_OK;

    if (from == NULL || to == NULL) return WP_ERR;
    if (!target_path(from, to, target, (u16)sizeof(target))) return WP_ERR;
    if (plat_file_exists(from, &there) != WP_OK || !there) return WP_ERR;
    if (plat_file_exists(target, &there) != WP_OK || there) return WP_ERR;
    src = open_handle(from, ESXDOS_MODE_R | ESXDOS_MODE_OE);
    if (src == ZX_BAD_HANDLE) return WP_ERR;
    dst = open_handle(target, ESXDOS_MODE_W | ESXDOS_MODE_CN);
    if (dst == ZX_BAD_HANDLE) { esxdos_f_close(src); return WP_ERR; }
    for (;;) {
        got = esxdos_f_read(src, buf, sizeof(buf));
        if (got < 0) { st = WP_ERR; break; }
        if (got == 0) break;
        if (esxdos_f_write(dst, buf, (u16)got) != got) { st = WP_ERR; break; }
    }
    esxdos_f_close(src);
    if (esxdos_f_close(dst) != 0) st = WP_ERR;
    if (st != WP_OK) { esxdos_f_unlink(target); return WP_ERR; }
    return esxdos_f_unlink((void *)from) == 0 ? WP_OK : WP_ERR;
}
