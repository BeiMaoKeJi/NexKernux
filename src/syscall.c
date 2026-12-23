#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t rd64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

static void wr64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)((v >> (i * 8)) & 0xFF);
}

/*
 * The syscall table is a contiguous array of function pointers inside the text
 * range. A run of consecutive, in-range, word-aligned pointers is the table;
 * a real table has several hundred entries.
 */
int nk_syscall_scan(const nk_image *img, nk_systab *out)
{
    if (!img->runtime_base || !img->syms.n) return NK_ENOSYM;

    uint64_t lo = img->runtime_base;
    uint64_t hi = img->runtime_base + img->size;
    size_t best_len = 0, best_off = 0;

    size_t i = 0;
    while (i + 8 <= img->size) {
        uint64_t v = rd64(img->data + i);
        if (v < lo || v >= hi) { i += 8; continue; }

        size_t start = i, len = 0;
        while (i + 8 <= img->size) {
            uint64_t p = rd64(img->data + i);
            if (p < lo || p >= hi) break;
            len++;
            i += 8;
        }
        if (len > best_len) { best_len = len; best_off = start; }
    }

    if (best_len < 64) return NK_ENOSYM;

    out->off = best_off;
    out->entries = best_len;
    out->first = rd64(img->data + best_off);
    return NK_OK;
}

uint64_t nk_syscall_get(const nk_image *img, const nk_systab *tab, uint32_t nr)
{
    if (nr >= tab->entries) return 0;
    return rd64(img->data + tab->off + (size_t)nr * 8);
}

int nk_syscall_hook(nk_image *img, const nk_systab *tab, uint32_t nr, uint64_t handler)
{
    if (nr >= tab->entries) return NK_EINVAL;
    size_t at = (size_t)tab->off + (size_t)nr * 8;
    if (at + 8 > img->size) return NK_EINVAL;
    wr64(img->data + at, handler);
    return NK_OK;
}
