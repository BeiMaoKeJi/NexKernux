/*
 * Test fixture builder.
 *
 * Produces a synthetic stripped ARM64 kernel blob: header + NOP text + a
 * syscall pointer table + a kallsyms blob laid out the way the kernel keeps it
 * (offsets | num_syms | compressed names | markers | token table | token index |
 * relative base). Nothing here comes from a real device; it exists so the
 * recovery and patch paths can be verified end to end.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NSYM     300
#define TEXT_OFF 0x1000
#define TEXT_LEN 0x10000
#define BASE     0xffffffc008000000ull

static void put32(unsigned char *p, unsigned v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8 * i)); }
static void put64(unsigned char *p, unsigned long long v) { for (int i = 0; i < 8; i++) p[i] = (unsigned char)(v >> (8 * i)); }

static const char CHARSET[] =
    "TabcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.$";

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "tests/fixture.img";
    FILE *f = fopen(out, "wb");
    if (!f) { perror("open"); return 1; }

    /* offsets array */
    unsigned offs[NSYM];
    char names[NSYM][64];
    for (int i = 0; i < NSYM; i++) {
        if (i == 0) snprintf(names[i], sizeof names[i], "T_stext");
        else if (i == 1) snprintf(names[i], sizeof names[i], "tdo_exit");
        else snprintf(names[i], sizeof names[i], "tsys_probe_%03d", i);
        offs[i] = TEXT_OFF + (unsigned)i * 0x40;
    }

    /* compressed names: one token per character of the charset */
    unsigned char comp[NSYM][128];
    int complen[NSYM];
    for (int i = 0; i < NSYM; i++) {
        int l = (int)strlen(names[i]);
        comp[i][0] = (unsigned char)l;
        for (int k = 0; k < l; k++) {
            const char *pos = strchr(CHARSET, names[i][k]);
            comp[i][1 + k] = (unsigned char)(pos ? (pos - CHARSET) : 0);
        }
        complen[i] = 1 + l;
    }

    /* token table: one string per charset char, rest empty */
    unsigned char tok[4096];
    unsigned short tidx[256];
    size_t tl = 0;
    int nchar = (int)strlen(CHARSET);
    for (int i = 0; i < 256; i++) {
        tidx[i] = (unsigned short)tl;
        if (i < nchar) tok[tl++] = (unsigned char)CHARSET[i];
        tok[tl++] = 0;
    }

    size_t names_len = 0;
    for (int i = 0; i < NSYM; i++) names_len += (size_t)complen[i];
    size_t markers_len = 8;

    size_t blob_off = TEXT_OFF + TEXT_LEN + NSYM * 8;
    size_t names_off = blob_off + NSYM * 4 + 4;
    size_t markers_off = names_off + names_len;
    size_t tok_off = markers_off + markers_len;
    size_t ti_off = tok_off + tl;
    size_t base_off = ti_off + 512;
    size_t total = base_off + 8;

    unsigned char *img = calloc(1, total);
    if (!img) return 1;

    put64(img + 0x08, TEXT_OFF);          /* text_offset: text starts here */
    put64(img + 0x10, total);             /* image_size */
    put64(img + 0x18, 0);                 /* flags */
    put32(img + 0x38, 0x644d5241u);       /* ARM64 magic */

    for (size_t i = 0; i < TEXT_LEN; i += 4U) put32(img + TEXT_OFF + i, 0xD503201Fu); /* nop */

    /* syscall table: 300 pointers into text */
    for (int i = 0; i < NSYM; i++)
        put64(img + TEXT_OFF + TEXT_LEN + (size_t)i * 8, BASE + TEXT_OFF + (unsigned long long)i * 4);

    for (int i = 0; i < NSYM; i++) put32(img + blob_off + (size_t)i * 4, offs[i]);
    put32(img + blob_off + NSYM * 4, NSYM);  /* num_syms */

    unsigned char *p = img + names_off;
    for (int i = 0; i < NSYM; i++) { memcpy(p, comp[i], (size_t)complen[i]); p += complen[i]; }
    put32(img + markers_off, 0);
    put32(img + markers_off + 4, 256);
    memcpy(img + tok_off, tok, tl);
    for (int i = 0; i < 256; i++) { img[ti_off + i * 2] = (unsigned char)tidx[i]; img[ti_off + i * 2 + 1] = (unsigned char)(tidx[i] >> 8); }
    put64(img + base_off, BASE);

    fwrite(img, 1, total, f);
    fclose(f);
    free(img);

    printf("fixture: %s  (%zu bytes)\n  text   : +0x%x..+0x%x\n  symbols: %d\n  systab : +0x%zx (%d entries)\n",
           out, total, TEXT_OFF, TEXT_OFF + TEXT_LEN, NSYM,
           (size_t)(TEXT_OFF + TEXT_LEN), NSYM);
    return 0;
}
