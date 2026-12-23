#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

nk_patch *nk_patch_new(uint64_t off, const uint8_t *repl, uint8_t len)
{
    if (len == 0 || len > 16) return NULL;
    nk_patch *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->off = off;
    p->len = len;
    memcpy(p->repl, repl, len);
    return p;
}

void nk_patch_list_free(nk_patch *p)
{
    while (p) { nk_patch *n = p->next; free(p); p = n; }
}

/* apply every patch in the list to the image buffer; original bytes are kept so
 * the change can be diffed or rolled back */
int nk_patch_write(nk_image *img, nk_patch *list)
{
    int applied = 0;
    for (nk_patch *p = list; p; p = p->next) {
        if (p->off + p->len > img->size) return NK_EINVAL;
        memcpy(p->orig, img->data + p->off, p->len);
        memcpy(img->data + p->off, p->repl, p->len);
        applied++;
    }
    return applied;
}

nk_patch *nk_patch_at_sym(nk_image *img, const char *sym, const uint8_t *repl, uint8_t len)
{
    const nk_sym *s = nk_sym_find(img, sym);
    if (!s) return NULL;
    if (s->addr < img->runtime_base) return NULL;
    uint64_t off = s->addr - img->runtime_base;
    if (off + len > img->size) return NULL;

    nk_patch *p = nk_patch_new(off, repl, len);
    if (p) memcpy(p->orig, img->data + off, len);
    return p;
}

/* diff helper used by the CLI: print the byte ranges that differ from a saved copy */
int nk_patch_diff_report(const nk_image *a, const nk_image *b);
int nk_patch_diff_report(const nk_image *a, const nk_image *b)
{
    size_t n = a->size < b->size ? a->size : b->size;
    size_t ranges = 0, bytes = 0;
    size_t i = 0;
    while (i < n) {
        if (a->data[i] == b->data[i]) { i++; continue; }
        size_t start = i;
        while (i < n && a->data[i] != b->data[i]) i++;
        printf("  diff @0x%08zx  %zu byte(s)\n", start, i - start);
        ranges++;
        bytes += i - start;
    }
    printf("  summary: %zu range(s), %zu byte(s)\n", ranges, bytes);
    return bytes ? NK_OK : NK_EINVAL;
}
