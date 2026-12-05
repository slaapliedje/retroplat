/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdio.h>
#include "platform.h"

/* Files on Unix: stdio, as the host backend's (file_host.c), and one
   thing more -- a name beginning '|' is a command, opened for writing
   as a pipe into it (popen), which is how a printout reaches the
   spooler: the shell's printer is "|lp". The seam's handle is the
   FILE; whether it is a pipe is kept beside it. */

FILE *popen(const char *command, const char *mode);
int pclose(FILE *stream);

#define MAX_PIPES 4
static FILE *g_pipes[MAX_PIPES];

static wp_bool is_pipe(FILE *fp)
{
    int i;
    for (i = 0; i < MAX_PIPES; i++) if (g_pipes[i] == fp && fp != NULL) return WP_TRUE;
    return WP_FALSE;
}

wp_status plat_file_open(const char *native_path, plat_file_mode mode,
                          plat_file **out)
{
    const char *fmode;
    FILE *fp;

    switch (mode) {
        case PLAT_FILE_READ:   fmode = "rb"; break;
        case PLAT_FILE_WRITE:  fmode = "wb"; break;
        case PLAT_FILE_APPEND: fmode = "ab"; break;
        default: return WP_ERR;
    }

    if (native_path[0] == '|') {
        int i;
        if (mode != PLAT_FILE_WRITE) return WP_ERR;
        for (i = 0; i < MAX_PIPES && g_pipes[i] != NULL; i++) {}
        if (i == MAX_PIPES) return WP_ERR;
        fflush(NULL);
        fp = popen(native_path + 1, "w");
        if (fp == NULL) return WP_ERR;
        g_pipes[i] = fp;
        *out = (plat_file *)fp;
        return WP_OK;
    }
    fp = fopen(native_path, fmode);
    if (fp == NULL) return WP_ERR;

    *out = (plat_file *)fp;
    return WP_OK;
}

wp_status plat_file_read(plat_file *f, u8 *buf, u32 cap, u32 *out_len)
{
    size_t n;

    if (out_len) *out_len = 0;          /* platform.h: set on every return */
    if (f == NULL) return WP_ERR;
    if (cap == 0) return WP_OK;
    if (buf == NULL) return WP_ERR;
    n = fread(buf, 1, (size_t)cap, (FILE *)f);
    if (n < (size_t)cap && ferror((FILE *)f)) return WP_ERR;
    if (out_len) *out_len = (u32)n;
    return WP_OK;
}

wp_status plat_file_write(plat_file *f, const u8 *buf, u32 len)
{
    size_t n = fwrite(buf, 1, (size_t)len, (FILE *)f);
    return (n == (size_t)len) ? WP_OK : WP_ERR;
}

wp_status plat_file_seek(plat_file *f, i32 offset, plat_seek_whence whence)
{
    int w;

    if (is_pipe((FILE *)f)) return WP_ERR;
    switch (whence) {
        case PLAT_SEEK_SET: w = SEEK_SET; break;
        case PLAT_SEEK_CUR: w = SEEK_CUR; break;
        case PLAT_SEEK_END: w = SEEK_END; break;
        default: return WP_ERR;
    }
    return (fseek((FILE *)f, (long)offset, w) == 0) ? WP_OK : WP_ERR;
}

wp_status plat_file_tell(plat_file *f, u32 *pos_out)
{
    long pos = ftell((FILE *)f);
    if (pos < 0) return WP_ERR;
    if (pos_out) *pos_out = (u32)pos;
    return WP_OK;
}

wp_status plat_file_size(plat_file *f, u32 *size_out)
{
    FILE *fp = (FILE *)f;
    long cur, end;

    if (is_pipe(fp)) return WP_ERR;
    cur = ftell(fp);
    if (cur < 0) return WP_ERR;
    if (fseek(fp, 0, SEEK_END) != 0) return WP_ERR;
    end = ftell(fp);
    if (end < 0) return WP_ERR;
    if (fseek(fp, cur, SEEK_SET) != 0) return WP_ERR;

    if (size_out) *size_out = (u32)end;
    return WP_OK;
}

void plat_file_close(plat_file *f)
{
    int i;

    if (f == NULL) return;
    for (i = 0; i < MAX_PIPES; i++) {
        if (g_pipes[i] == (FILE *)f) {
            g_pipes[i] = NULL;
            (void)pclose((FILE *)f);
            return;
        }
    }
    fclose((FILE *)f);
}

wp_status plat_file_delete(const char *native_path)
{
    return (remove(native_path) == 0) ? WP_OK : WP_ERR;
}

wp_status plat_file_exists(const char *native_path, wp_bool *exists_out)
{
    FILE *fp = fopen(native_path, "rb");

    if (fp != NULL) {
        fclose(fp);
        if (exists_out) *exists_out = WP_TRUE;
    } else {
        if (exists_out) *exists_out = WP_FALSE;
    }
    return WP_OK;
}

wp_status plat_file_flush(plat_file *f)
{
    if (f == NULL) return WP_ERR;
    return (fflush((FILE *)f) == 0 && !ferror((FILE *)f)) ? WP_OK : WP_ERR;
}

/* rename() would replace `to` on a POSIX host; the seam never does. */
wp_status plat_file_rename(const char *from, const char *to)
{
    wp_bool there = WP_FALSE;

    if (from == NULL || to == NULL) return WP_ERR;
    if (plat_file_exists(to, &there) != WP_OK || there) return WP_ERR;
    return (rename(from, to) == 0) ? WP_OK : WP_ERR;
}
