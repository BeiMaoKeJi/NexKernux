/*
 * Symbol recovery from a stripped kernel blob.
 *
 * The kernel keeps a compressed symbol table for oops reporting: a 256-entry
 * token table, a token index, a length-prefixed name stream, a marker array and
 * an address (or offset) array. Stripping removes ELF sections, not that table.
 *
 * Layout, position-independent (each piece is located by scanning):
 *   addresses[] | num_syms(u32) | names[] | markers[] | token_table | token_index[256] | relative_base
 *
 * A candidate is accepted only when the name stream decodes to exactly num_syms
 * entries AND the leftover bytes before the token table match the marker array
 * size, which makes false positives very unlikely.
 */
#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { long ti; long tt; } tokpair;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

static int name_char(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '$';
}

/* token table is 256 NUL-terminated strings ending exactly at token_index */
static long token_table_start(const uint8_t *d, size_t n, size_t ti_off)
{
    long pos = (long)ti_off;
    for (int i = 0; i < 256; i++) {
        if (pos <= 1 || (size_t)pos > n || d[pos - 1] != 0) return -1;
        long s = pos - 1;
        while (s > 0 && d[s - 1] != 0) s--;
        pos = s;
    }
    return pos;
}

/* collect candidate (token_index, token_table) pairs; overlapping windows are
 * collapsed because a single table produces 256 shifts of itself */
static int collect_tokens(const uint8_t *d, size_t n, tokpair *out, int max)
{
    int got = 0;
    long last = -(1L << 30);
    for (size_t p = 0; p + 512 <= n && got < max; p++) {
        if ((long)p - last < 600) continue;
        if (rd16(d + p) != 0) continue;
        uint16_t prev = 0;
        int ok = 1;
        for (int i = 1; i < 256; i++) {
            uint16_t cur = rd16(d + p + (size_t)i * 2);
            if (cur <= prev || cur > 0x8000) { ok = 0; break; }
            prev = cur;
        }
        if (!ok) continue;
        long tt = token_table_start(d, n, p);
        if (tt < 0 || (size_t)tt >= p || p - (size_t)tt < 64) continue;
        out[got].ti = (long)p;
        out[got].tt = tt;
        got++;
        last = (long)p;
    }
    return got;
}

/* decode one symbol; the kernel uses one or two length bytes */
static int expand(const uint8_t *d, size_t n, size_t pos,
                  const uint8_t *tok, const uint8_t *tidx,
                  char *out, size_t cap, size_t *next)
{
    if (pos >= n) return -1;
    size_t len = d[pos++];
    if (len & 0x80) {
        if (pos >= n) return -1;
        len = (len & 0x7F) | ((size_t)d[pos++] << 7);
    }
    if (len == 0 || len > 4096) return -1;

    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        if (pos >= n) return -1;
        uint16_t off = rd16(tidx + (size_t)d[pos++] * 2);
        for (size_t k = off; tok[k] != 0; k++) {
            if (o + 1 >= cap) return -1;
            out[o++] = (char)tok[k];
        }
    }
    out[o] = 0;
    *next = pos;
    return (int)o;
}

int nk_kallsyms_recover(nk_image *img)
{
    const uint8_t *d = img->data;
    size_t n = img->size;

    tokpair toks[32];
    int ntok = collect_tokens(d, n, toks, 32);
    if (getenv("NK_DEBUG")) {
        fprintf(stderr, "tokens: %d candidate table(s)\n", ntok);
        for (int i = 0; i < ntok && i < 8; i++)
            fprintf(stderr, "  ti=0x%lx tt=0x%lx len=%ld\n", toks[i].ti, toks[i].tt, toks[i].ti - toks[i].tt);
    }
    if (!ntok) return NK_ENOSYM;

    for (int t = 0; t < ntok; t++) {
        const uint8_t *tok  = d + toks[t].tt;
        const uint8_t *tidx = d + toks[t].ti;
        long tt = toks[t].tt;

        for (size_t q = 8; q + 4 < (size_t)tt; q += 4) {
            uint32_t declared = rd32(d + q);
            if (declared < 64 || declared > 400000) continue;

            long names_off = (long)q + 4;
            char buf[NK_NAME_MAX];
            size_t pos = (size_t)names_off, next = 0;

            /* cheap filter: first few entries must decode to identifiers */
            int ok = 1;
            for (int k = 0; k < 8 && ok; k++) {
                int l = expand(d, n, pos, tok, tidx, buf, sizeof buf, &next);
                if (l <= 1 || !name_char((unsigned char)buf[0]) || next <= pos) ok = 0;
                else pos = next;
            }
            if (!ok) continue;

            pos = (size_t)names_off;
            uint32_t c = 0;
            while (c < declared) {
                int l = expand(d, n, pos, tok, tidx, buf, sizeof buf, &next);
                if (l <= 0 || next <= pos) { ok = 0; break; }
                pos = next;
                c++;
            }
            if (!ok || c != declared) continue;

            size_t markers = 4 * (((size_t)declared + 255) / 256);
            if ((size_t)tt < pos) continue;
            if ((size_t)tt - pos > markers + 64) continue;

            /* addresses: absolute u64 array, or u32 offsets + relative base */
            long arr_off = 0;
            uint64_t base = 0;
            int mode = 0;

            long q64 = (long)q - (long)declared * 8;
            if (q64 >= 0) {
                uint64_t prev = 0;
                int good = 1;
                for (uint32_t i = 0; i < declared; i++) {
                    uint64_t a = rd64(d + q64 + (long)i * 8);
                    if (a < 0xffffff8000000000ull || a + 1 < prev) { good = 0; break; }
                    prev = a;
                }
                if (good) { mode = 1; arr_off = q64; }
            }
            if (!mode) {
                long q32 = (long)q - (long)declared * 4;
                uint64_t cand = 0;
                for (size_t probe = 512; probe + 8 <= 512 + 128; probe += 8) {
                    uint64_t v = rd64(d + toks[t].ti + (long)probe);
                    if (v >= 0xffffff8000000000ull && (v & 0xfff) == 0) { cand = v; break; }
                }
                if (cand && q32 >= 0) {
                    int good = 1;
                    for (uint32_t i = 0; i < declared; i++)
                        if (rd32(d + q32 + (long)i * 4) & 3) { good = 0; break; }
                    if (good) { mode = 2; arr_off = q32; base = cand; }
                }
            }
            if (!mode) continue;

            nk_sym *syms = calloc(declared, sizeof *syms);
            if (!syms) return NK_EIO;

            pos = (size_t)names_off;
            uint32_t built = 0;
            while (built < declared) {
                int l = expand(d, n, pos, tok, tidx, buf, sizeof buf, &next);
                if (l <= 0) break;
                pos = next;
                if (mode == 1) syms[built].addr = rd64(d + arr_off + (long)built * 8);
                else           syms[built].addr = base + rd32(d + arr_off + (long)built * 4);
                const char *nm = (l > 1) ? buf + 1 : buf;
                snprintf(syms[built].name, sizeof syms[built].name, "%s", nm);
                built++;
            }

            uint64_t stext = 0;
            for (uint32_t i = 0; i < built; i++) {
                if (!strcmp(syms[i].name, "_stext") || !strcmp(syms[i].name, "_text")) {
                    stext = syms[i].addr;
                    break;
                }
            }
            if (!stext && built) stext = syms[0].addr;

            img->syms.v = syms;
            img->syms.n = built;
            img->runtime_base = (img->text_offset && stext > img->text_offset)
                                    ? stext - img->text_offset : stext;
            return built ? NK_OK : NK_ENOSYM;
        }
    }
    return NK_ENOSYM;
}

const nk_sym *nk_sym_find(const nk_image *img, const char *name)
{
    for (size_t i = 0; i < img->syms.n; i++)
        if (!strcmp(img->syms.v[i].name, name)) return &img->syms.v[i];
    return NULL;
}

int nk_sym_addr(const nk_image *img, const char *name, uint64_t *out)
{
    const nk_sym *s = nk_sym_find(img, name);
    if (!s) return NK_ENOSYM;
    *out = s->addr;
    return NK_OK;
}
