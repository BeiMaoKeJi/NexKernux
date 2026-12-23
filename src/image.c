#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define ARM64_MAGIC 0x644d5241u   /* "ARM\x64" LE at 0x38 */

static int read_all(const char *path, uint8_t **out, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NK_EIO;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NK_EIO; }
    long n = ftell(f);
    if (n <= 0) { fclose(f); return NK_EIO; }
    rewind(f);
    uint8_t *buf = malloc((size_t)n);
    if (!buf) { fclose(f); return NK_EIO; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NK_EIO; }
    fclose(f);
    *out = buf;
    *out_len = (size_t)n;
    return NK_OK;
}

/* gunzip into a fresh buffer */
static int gunzip(uint8_t *in, size_t in_len, uint8_t **out, size_t *out_len)
{
    z_stream zs;
    memset(&zs, 0, sizeof zs);
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) return NK_EIO;
    zs.next_in = in;
    zs.avail_in = (uInt)in_len;

    size_t cap = in_len * 8 + (1u << 20);
    uint8_t *buf = malloc(cap);
    if (!buf) { inflateEnd(&zs); return NK_EIO; }

    for (;;) {
        zs.next_out = buf + zs.total_out;
        zs.avail_out = (uInt)(cap - zs.total_out);
        int rc = inflate(&zs, Z_NO_FLUSH);
        if (rc == Z_STREAM_END) break;
        if (rc != Z_OK) { free(buf); inflateEnd(&zs); return NK_EFORMAT; }
        if (zs.avail_out == 0) {
            cap *= 2;
            uint8_t *nb = realloc(buf, cap);
            if (!nb) { free(buf); inflateEnd(&zs); return NK_EIO; }
            buf = nb;
        }
    }
    *out_len = zs.total_out;
    *out = buf;
    inflateEnd(&zs);
    return NK_OK;
}

static uint64_t rd64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

int nk_image_load(nk_image *img, const char *path)
{
    memset(img, 0, sizeof *img);
    snprintf(img->path, sizeof img->path, "%s", path);

    uint8_t *raw = NULL;
    size_t raw_len = 0;
    if (read_all(path, &raw, &raw_len) != NK_OK) return NK_EIO;

    if (raw_len > 2 && raw[0] == 0x1f && raw[1] == 0x8b) {
        img->gzip = 1;
        uint8_t *plain = NULL;
        size_t plain_len = 0;
        int rc = gunzip(raw, raw_len, &plain, &plain_len);
        free(raw);
        if (rc != NK_OK) return rc;
        img->data = plain;
        img->size = plain_len;
    } else {
        img->data = raw;
        img->size = raw_len;
    }

    /* ARM64 Image header lives at 0x08.. with magic at 0x38.
     * A bare vmlinux/ELF has no such header - that is fine, header
     * fields stay zero and symbol recovery works on the blob anyway. */
    if (img->size > 0x40 && *(const uint32_t *)(img->data + 0x38) == ARM64_MAGIC) {
        img->text_offset = rd64(img->data + 0x08);
        img->image_size  = rd64(img->data + 0x10);
        img->flags       = rd64(img->data + 0x18);
    }
    return NK_OK;
}

void nk_image_free(nk_image *img)
{
    if (!img) return;
    free(img->data);
    free(img->syms.v);
    memset(img, 0, sizeof *img);
}

int nk_image_save(const nk_image *img, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return NK_EIO;
    size_t w = fwrite(img->data, 1, img->size, f);
    fclose(f);
    return w == img->size ? NK_OK : NK_EIO;
}

int nk_image_info(const nk_image *img)
{
    printf("image      : %s\n", img->path);
    printf("size       : %zu bytes%s\n", img->size, img->gzip ? " (gunzipped)" : "");
    printf("magic      : %s\n", img->image_size ? "ARM64 Image (valid)" : "no ARM64 header (raw blob)");
    if (img->image_size) {
        printf("text_offset: 0x%llx\n", (unsigned long long)img->text_offset);
        printf("image_size : 0x%llx (%llu KiB)\n",
               (unsigned long long)img->image_size,
               (unsigned long long)(img->image_size / 1024));
        printf("flags      : 0x%llx\n", (unsigned long long)img->flags);
    }
    if (img->syms.n)
        printf("symbols    : %zu recovered\n", img->syms.n);
    return NK_OK;
}
