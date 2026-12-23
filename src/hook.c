#include "nk.h"

#include <stdio.h>
#include <string.h>

/*
 * Inline hook: rewrite the first instructions of a function with an absolute
 * jump to the handler. The displaced bytes are kept so the hook can be removed
 * and so a trampoline can re-execute them if needed.
 */

int nk_hook_install(nk_image *img, nk_hook *h, const char *sym, uint64_t handler)
{
    memset(h, 0, sizeof *h);
    const nk_sym *s = nk_sym_find(img, sym);
    if (!s) return NK_ENOSYM;
    if (s->addr < img->runtime_base) return NK_EINVAL;

    uint64_t off = s->addr - img->runtime_base;
    if (off + 16 > img->size) return NK_EINVAL;

    snprintf(h->sym, sizeof h->sym, "%s", sym);
    h->site = off;
    h->saved_len = 16;
    memcpy(h->saved, img->data + off, 16);

    uint8_t stub[16];
    nk_arm64_jump(s->addr, handler, stub);
    memcpy(img->data + off, stub, 16);

    h->installed = 1;
    return NK_OK;
}

int nk_hook_remove(nk_image *img, nk_hook *h)
{
    if (!h->installed) return NK_EINVAL;
    if (h->site + h->saved_len > img->size) return NK_EINVAL;
    memcpy(img->data + h->site, h->saved, h->saved_len);
    h->installed = 0;
    return NK_OK;
}

/* dump the 16 bytes at the hook site in both states, for verification */
void nk_hook_dump(const nk_image *img, const nk_hook *h);
void nk_hook_dump(const nk_image *img, const nk_hook *h)
{
    printf("hook   : %s @ +0x%llx\n", h->sym, (unsigned long long)h->site);
    printf("  saved : ");
    for (int i = 0; i < h->saved_len; i++) printf("%02x", h->saved[i]);
    printf("\n  live  : ");
    for (int i = 0; i < h->saved_len && h->site + i < img->size; i++)
        printf("%02x", img->data[h->site + i]);
    printf("\n");
}
