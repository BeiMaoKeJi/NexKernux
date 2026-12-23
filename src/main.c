#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr,
        "nexkernux - kernel patching and hooking primitives (ARM64)\n"
        "\n"
        "  nexkernux info   <image>\n"
        "  nexkernux sym    <image> [pattern]\n"
        "  nexkernux scan   <image>\n"
        "  nexkernux patch  <image> <symbol> <hex> -o <out>\n"
        "  nexkernux hook   <image> <symbol> <handler-addr> -o <out>\n"
        "  nexkernux syshook <image> <nr> <handler-addr> -o <out>\n"
        "  nexkernux agent  <image> --socket <path>   (serve primitives to RinUx)\n"
        "\n"
        "  nexkernux boot info   <boot.img>\n"
        "  nexkernux boot unpack <boot.img> <outdir>\n"
        "  nexkernux boot repack <boot.img> <kernel.img> <out>\n"
        "  nexkernux boot patch  <boot.img> <out> <kernel-off> <hex>\n"
        "\n"
        "<image> is Image, Image.gz or a stripped vmlinux blob.\n");
}

static int hex2bin(const char *hex, uint8_t *out, size_t cap)
{
    size_t n = 0;
    while (*hex && n < cap) {
        while (*hex == ' ' || *hex == ':') hex++;
        if (!*hex) break;
        char b[3] = { hex[0], hex[1], 0 };
        char *end = NULL;
        unsigned v = strtoul(b, &end, 16);
        if (!end || *end) return -1;
        out[n++] = (uint8_t)v;
        hex += 2;
    }
    return (int)n;
}

static uint64_t parse_addr(const char *s)
{
    return strtoull(s, NULL, 0);
}

static int load(nk_image *img, const char *path, int need_syms)
{
    int rc = nk_image_load(img, path);
    if (rc != NK_OK) { fprintf(stderr, "error: cannot read %s\n", path); return rc; }
    if (!need_syms) return NK_OK;

    rc = nk_kallsyms_recover(img);
    if (rc != NK_OK) {
        fprintf(stderr, "error: no recoverable symbol table in %s\n", path);
        return rc;
    }
    printf("symbols: %zu recovered, base 0x%llx\n",
           img->syms.n, (unsigned long long)img->runtime_base);
    return NK_OK;
}

int main(int argc, char **argv)
{
    if (argc < 3) { usage(); return 1; }
    const char *cmd = argv[1];
    const char *path = argv[2];
    nk_image img;
    memset(&img, 0, sizeof img);

    if (!strcmp(cmd, "info")) {
        if (nk_image_load(&img, path) != NK_OK) { fprintf(stderr, "error: cannot read %s\n", path); return 1; }
        nk_image_info(&img);
        if (nk_kallsyms_recover(&img) == NK_OK)
            printf("symbols    : %zu recovered, base 0x%llx\n",
                   img.syms.n, (unsigned long long)img.runtime_base);
        else
            printf("symbols    : none (table not found or stripped away)\n");
        nk_image_free(&img);
        return 0;
    }

    if (!strcmp(cmd, "sym")) {
        if (load(&img, path, 1) != NK_OK) return 1;
        const char *pat = argc > 3 ? argv[3] : NULL;
        size_t shown = 0;
        for (size_t i = 0; i < img.syms.n; i++) {
            if (pat && !strstr(img.syms.v[i].name, pat)) continue;
            printf("0x%016llx  %s\n", (unsigned long long)img.syms.v[i].addr, img.syms.v[i].name);
            if (++shown >= 5000) break;
        }
        printf("-- %zu shown of %zu\n", shown, img.syms.n);
        nk_image_free(&img);
        return 0;
    }

    if (!strcmp(cmd, "boot")) {
        const char *sub = argc > 2 ? argv[2] : "";
        if (!strcmp(sub, "info")) return nk_boot_info(argv[3] ? argv[3] : "") == NK_OK ? 0 : 1;
        if (!strcmp(sub, "unpack")) {
            if (argc < 5) { fprintf(stderr, "usage: boot unpack <boot.img> <outdir>\n"); return 1; }
            return nk_boot_unpack(argv[3], argv[4]) == NK_OK ? 0 : 1;
        }
        if (!strcmp(sub, "repack")) {
            if (argc < 6) { fprintf(stderr, "usage: boot repack <boot.img> <kernel.img> <out>\n"); return 1; }
            return nk_boot_repack(argv[3], argv[4], argv[5]) == NK_OK ? 0 : 1;
        }
        if (!strcmp(sub, "patch")) {
            if (argc < 7) { fprintf(stderr, "usage: boot patch <boot.img> <out> <kernel-off> <hex>\n"); return 1; }
            uint8_t bytes[4096];
            int len = hex2bin(argv[6], bytes, sizeof bytes);
            if (len <= 0) { fprintf(stderr, "error: bad hex\n"); return 1; }
            size_t off = strtoull(argv[5], NULL, 0);
            return nk_boot_patch(argv[3], argv[4], off, bytes, (size_t)len) == NK_OK ? 0 : 1;
        }
        fprintf(stderr, "usage: boot info|unpack|repack|patch\n");
        return 1;
    }

    if (!strcmp(cmd, "agent")) {
        const char *sock = "/data/adb/rinux/nexkernux.sock";
        for (int i = 3; i < argc - 1; i++)
            if (!strcmp(argv[i], "--socket")) sock = argv[i + 1];
        if (load(&img, path, 1) != NK_OK) return 1;
        int rc = agent_run(&img, sock);
        nk_image_free(&img);
        return rc;
    }

    if (!strcmp(cmd, "diff")) {
        nk_image a, b;
        memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
        if (!argv[2] || argc < 4) { usage(); return 1; }
        if (nk_image_load(&a, argv[2]) != NK_OK || nk_image_load(&b, argv[3]) != NK_OK) {
            fprintf(stderr, "error: cannot read inputs\n");
            return 1;
        }
        printf("diff   : %s -> %s\n", a.path, b.path);
        nk_patch_diff_report(&a, &b);
        nk_image_free(&a);
        nk_image_free(&b);
        return 0;
    }

    if (!strcmp(cmd, "scan")) {
        if (load(&img, path, 1) != NK_OK) return 1;
        nk_systab tab;
        if (nk_syscall_scan(&img, &tab) != NK_OK) {
            fprintf(stderr, "error: syscall table not found\n");
            nk_image_free(&img);
            return 2;
        }
        printf("syscall table : file offset 0x%llx, %zu entries, first 0x%llx\n",
               (unsigned long long)tab.off, tab.entries, (unsigned long long)tab.first);
        for (uint32_t nr = 0; nr < 8 && nr < tab.entries; nr++)
            printf("  nr %-3u -> 0x%llx\n", nr,
                   (unsigned long long)nk_syscall_get(&img, &tab, nr));
        nk_image_free(&img);
        return 0;
    }

    /* writers share the -o handling */
    const char *out = NULL;
    for (int i = 3; i < argc - 1; i++)
        if (!strcmp(argv[i], "-o")) out = argv[i + 1];
    if (!out) { fprintf(stderr, "error: missing -o <out>\n"); return 1; }

    if (!strcmp(cmd, "patch")) {
        if (argc < 5) { usage(); return 1; }
        if (load(&img, path, 1) != NK_OK) return 1;
        uint8_t bytes[16];
        int len = hex2bin(argv[4], bytes, sizeof bytes);
        if (len <= 0) { fprintf(stderr, "error: bad hex\n"); return 1; }

        nk_patch *p = nk_patch_at_sym(&img, argv[3], bytes, (uint8_t)len);
        if (!p) { fprintf(stderr, "error: symbol %s not found or out of range\n", argv[3]); return 1; }

        printf("patch  : %s @ +0x%llx (%d bytes)\n", argv[3], (unsigned long long)p->off, p->len);
        printf("  before: ");
        for (int i = 0; i < p->len; i++) printf("%02x", p->orig[i]);
        printf("\n  after : ");
        for (int i = 0; i < p->len; i++) printf("%02x", p->repl[i]);
        printf("\n");

        nk_patch_write(&img, p);
        int rc = nk_image_save(&img, out);
        printf("  write : %s (%s)\n", out, rc == NK_OK ? "ok" : "failed");
        nk_patch_list_free(p);
        nk_image_free(&img);
        return rc == NK_OK ? 0 : 1;
    }

    if (!strcmp(cmd, "hook")) {
        if (argc < 5) { usage(); return 1; }
        if (load(&img, path, 1) != NK_OK) return 1;
        nk_hook h;
        int rc = nk_hook_install(&img, &h, argv[3], parse_addr(argv[4]));
        if (rc != NK_OK) { fprintf(stderr, "error: cannot hook %s\n", argv[3]); return 1; }
        nk_hook_dump(&img, &h);
        rc = nk_image_save(&img, out);
        printf("  write : %s (%s)\n", out, rc == NK_OK ? "ok" : "failed");
        nk_image_free(&img);
        return rc == NK_OK ? 0 : 1;
    }

    if (!strcmp(cmd, "syshook")) {
        if (argc < 5) { usage(); return 1; }
        if (load(&img, path, 1) != NK_OK) return 1;
        nk_systab tab;
        if (nk_syscall_scan(&img, &tab) != NK_OK) { fprintf(stderr, "error: syscall table not found\n"); return 2; }
        uint32_t nr = (uint32_t)strtoul(argv[3], NULL, 0);
        uint64_t handler = parse_addr(argv[4]);
        uint64_t old = nk_syscall_get(&img, &tab, nr);
        if (nk_syscall_hook(&img, &tab, nr, handler) != NK_OK) {
            fprintf(stderr, "error: syscall %u out of range (table has %zu)\n", nr, tab.entries);
            return 1;
        }
        printf("syshook: nr %u  0x%llx -> 0x%llx\n", nr,
               (unsigned long long)old, (unsigned long long)handler);
        int rc = nk_image_save(&img, out);
        printf("  write : %s (%s)\n", out, rc == NK_OK ? "ok" : "failed");
        nk_image_free(&img);
        return rc == NK_OK ? 0 : 1;
    }

    usage();
    return 1;
}
