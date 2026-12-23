/*
 * Android boot image handling: parse, unpack, repack, patch.
 *
 * Covers header v0-v2 (page aligned) and v3/v4 (fixed 4096 layout), plus the
 * AVB footer that sits at the end of a dumped partition. Repacking keeps every
 * byte of the original layout, so an unmodified round trip is byte identical.
 */
#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <zlib.h>

#define BOOT_MAGIC "ANDROID!"
#define V3_HEADER_SIZE 1584

typedef struct {
    uint8_t *raw;
    size_t   size;

    uint32_t version;
    uint32_t page_size;
    uint32_t kernel_size;
    uint32_t ramdisk_size;
    uint32_t second_size;
    uint32_t os_version;
    uint32_t header_size;
    uint32_t signature_size;

    size_t kernel_off;
    size_t ramdisk_off;
    size_t second_off;

    int      has_avb;
    uint64_t avb_orig_size;
    uint64_t avb_vbmeta_off;
    uint64_t avb_vbmeta_size;
} nk_boot;

static uint32_t r32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t r64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

static uint64_t rd_be64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}

static size_t align_up(size_t v, size_t a) { return (v + a - 1) / a * a; }

static int boot_load(nk_boot *b, const char *path)
{
    memset(b, 0, sizeof *b);
    FILE *f = fopen(path, "rb");
    if (!f) return NK_EIO;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    if (n <= 0) { fclose(f); return NK_EIO; }

    b->raw = malloc((size_t)n);
    if (!b->raw) { fclose(f); return NK_EIO; }
    if (fread(b->raw, 1, (size_t)n, f) != (size_t)n) { fclose(f); return NK_EIO; }
    fclose(f);
    b->size = (size_t)n;

    if (memcmp(b->raw, BOOT_MAGIC, 8) != 0) return NK_EFORMAT;

    /* v3+ shares the first 12 bytes, then diverges from v0-v2 */
    b->version = r32(b->raw + 0x28);
    if (b->version >= 3) {
        b->kernel_size  = r32(b->raw + 0x08);
        b->ramdisk_size = r32(b->raw + 0x0C);
        b->os_version   = r32(b->raw + 0x10);
        b->header_size  = r32(b->raw + 0x14);
        if (b->version >= 4) b->signature_size = r32(b->raw + 0x630);

        b->kernel_off  = 0x1000;
        b->ramdisk_off = align_up(b->kernel_off + b->kernel_size, 4096);
        b->second_off  = align_up(b->ramdisk_off + b->ramdisk_size, 4096);
    } else {
        b->kernel_size  = r32(b->raw + 0x08);
        b->ramdisk_size = r32(b->raw + 0x10);
        b->second_size  = r32(b->raw + 0x18);
        b->page_size    = r32(b->raw + 0x24);
        if (b->page_size == 0) return NK_EFORMAT;
        b->header_size  = b->page_size;
        size_t page = b->page_size;
        b->kernel_off  = align_up(0x800 + 0x400 /* cmdline */ + 0x400 /* extra */, page);
        if (b->kernel_off < page) b->kernel_off = page;
        b->ramdisk_off = align_up(b->kernel_off + b->kernel_size, page);
        b->second_off  = align_up(b->ramdisk_off + b->ramdisk_size, page);
    }

    /* AVB footer lives in the last 64 bytes of the partition */
    if (b->size > 64) {
        const uint8_t *foot = b->raw + b->size - 64;
        if (!memcmp(foot, "AVBf", 4)) {
            b->has_avb = 1;
            b->avb_orig_size   = rd_be64(foot + 12);
            b->avb_vbmeta_off  = rd_be64(foot + 20);
            b->avb_vbmeta_size = rd_be64(foot + 28);
        }
    }
    return NK_OK;
}

static void boot_free(nk_boot *b)
{
    free(b->raw);
    memset(b, 0, sizeof *b);
}

int nk_boot_info(const char *path)
{
    nk_boot b;
    int rc = boot_load(&b, path);
    if (rc != NK_OK) {
        fprintf(stderr, "error: not a boot image (magic mismatch or unreadable)\n");
        return rc;
    }

    printf("image       : %s\n", path);
    printf("size        : %zu bytes (0x%zx)\n", b.size, b.size);
    printf("header      : v%u, header_size %u\n", b.version, b.header_size);
    printf("kernel      : offset 0x%zx, size %u (%.2f MiB)\n", b.kernel_off, b.kernel_size,
           b.kernel_size / 1048576.0);
    printf("ramdisk     : offset 0x%zx, size %u%s\n", b.ramdisk_off, b.ramdisk_size,
           b.ramdisk_size ? "" : " (none, expect init_boot)");
    if (b.version < 3) printf("page_size   : %u\n", b.page_size);
    printf("os_version  : 0x%08x\n", b.os_version);
    if (b.version >= 4) printf("signature   : %u byte(s)\n", b.signature_size);

    if (b.has_avb) {
        printf("avb         : footer found\n");
        printf("  orig_size : 0x%llx\n", (unsigned long long)b.avb_orig_size);
        printf("  vbmeta    : offset 0x%llx, size %llu\n",
               (unsigned long long)b.avb_vbmeta_off, (unsigned long long)b.avb_vbmeta_size);
    } else {
        printf("avb         : no footer\n");
    }

    const uint8_t *k = b.raw + b.kernel_off;
    if (b.kernel_size > 0x40) {
        uint32_t magic = r32(k + 0x38);
        printf("kernel      : %s\n", magic == 0x644d5241u ? "ARM64 Image (raw)" : "unknown/compressed");
        if (magic == 0x644d5241u)
            printf("  text_off  : 0x%llx, image_size 0x%llx\n",
                   (unsigned long long)r64(k + 0x08), (unsigned long long)r64(k + 0x10));
        printf("  first 8B  : %02x %02x %02x %02x %02x %02x %02x %02x\n",
               k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7]);
    }
    boot_free(&b);
    return NK_OK;
}

static int write_file(const char *path, const uint8_t *p, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = fwrite(p, 1, n, f);
    fclose(f);
    return w == n ? 0 : -1;
}

int nk_boot_unpack(const char *path, const char *outdir)
{
    nk_boot b;
    int rc = boot_load(&b, path);
    if (rc != NK_OK) return rc;

    if (mkdir(outdir, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "error: cannot create %s: %s\n", outdir, strerror(errno));
        boot_free(&b);
        return NK_EIO;
    }

    char p[1024];
    snprintf(p, sizeof p, "%s/kernel.img", outdir);
    if (write_file(p, b.raw + b.kernel_off, b.kernel_size) != 0) {
        fprintf(stderr, "error: cannot write %s\n", p);
        boot_free(&b);
        return NK_EIO;
    }
    printf("kernel  -> %s (%u bytes)\n", p, b.kernel_size);

    if (b.ramdisk_size) {
        snprintf(p, sizeof p, "%s/ramdisk.cpio.gz", outdir);
        if (write_file(p, b.raw + b.ramdisk_off, b.ramdisk_size) == 0)
            printf("ramdisk -> %s (%u bytes)\n", p, b.ramdisk_size);
    }
    if (b.second_size) {
        snprintf(p, sizeof p, "%s/second.bin", outdir);
        if (write_file(p, b.raw + b.second_off, b.second_size) == 0)
            printf("second  -> %s (%u bytes)\n", p, b.second_size);
    }
    if (b.has_avb && b.avb_vbmeta_size) {
        snprintf(p, sizeof p, "%s/vbmeta.img", outdir);
        if (write_file(p, b.raw + b.avb_vbmeta_off, (size_t)b.avb_vbmeta_size) == 0)
            printf("vbmeta  -> %s (%llu bytes)\n", p, (unsigned long long)b.avb_vbmeta_size);
    }

    /* keep the original as the reference for diffing */
    snprintf(p, sizeof p, "%s/original.img", outdir);
    if (write_file(p, b.raw, b.size) == 0) printf("orig    -> %s (%zu bytes)\n", p, b.size);
    boot_free(&b);
    return NK_OK;
}

/* Rebuild the image with a replacement kernel of the same size or smaller.
 * Everything else (header, ramdisk, padding, AVB footer area) is preserved. */
int nk_boot_repack(const char *src, const char *kernel_path, const char *out)
{
    nk_boot b;
    int rc = boot_load(&b, src);
    if (rc != NK_OK) return rc;

    uint8_t *k = NULL;
    size_t klen = 0;
    FILE *f = fopen(kernel_path, "rb");
    if (!f) { boot_free(&b); return NK_EIO; }
    fseek(f, 0, SEEK_END);
    long kn = ftell(f);
    rewind(f);
    klen = (size_t)kn;
    k = malloc(klen);
    if (!k || fread(k, 1, klen, f) != klen) { fclose(f); boot_free(&b); free(k); return NK_EIO; }
    fclose(f);

    if (klen > b.kernel_size) {
        fprintf(stderr, "error: new kernel is %zu bytes, slot is %u (rebuild with a smaller image)\n",
                klen, b.kernel_size);
        free(k);
        boot_free(&b);
        return NK_EINVAL;
    }

    uint8_t *nb = malloc(b.size);
    if (!nb) { free(k); boot_free(&b); return NK_EIO; }
    memcpy(nb, b.raw, b.size);
    memcpy(nb + b.kernel_off, k, klen);
    if (klen < b.kernel_size) memset(nb + b.kernel_off + klen, 0, b.kernel_size - klen);

    rc = write_file(out, nb, b.size) == 0 ? NK_OK : NK_EIO;
    printf("repack : %s -> %s (%zu bytes)\n", src, out, b.size);
    printf("kernel : %zu byte(s) written into slot %u\n", klen, b.kernel_size);
    if (b.has_avb)
        printf("avb    : footer preserved, kernel digest now stale (disable verity or re-sign vbmeta)\n");

    free(nb);
    free(k);
    boot_free(&b);
    return rc;
}

/* Raw byte patch inside the kernel area: offset is relative to the kernel. */
int nk_boot_patch(const char *src, const char *out, size_t koff, const uint8_t *bytes, size_t n)
{
    nk_boot b;
    int rc = boot_load(&b, src);
    if (rc != NK_OK) return rc;

    if (koff + n > b.kernel_size) {
        fprintf(stderr, "error: patch range 0x%zx..0x%zx outside kernel (size %u)\n",
                koff, koff + n, b.kernel_size);
        boot_free(&b);
        return NK_EINVAL;
    }

    uint8_t *nb = malloc(b.size);
    if (!nb) { boot_free(&b); return NK_EIO; }
    memcpy(nb, b.raw, b.size);

    size_t at = b.kernel_off + koff;
    printf("patch  : kernel+0x%zx (%zu byte(s))\n", koff, n);
    printf("  before: ");
    for (size_t i = 0; i < n; i++) printf("%02x", nb[at + i]);
    printf("\n  after : ");
    for (size_t i = 0; i < n; i++) printf("%02x", bytes[i]);
    printf("\n");
    memcpy(nb + at, bytes, n);

    rc = write_file(out, nb, b.size) == 0 ? NK_OK : NK_EIO;
    printf("  write : %s (%s)\n", out, rc == NK_OK ? "ok" : "failed");
    if (b.has_avb) printf("  avb   : signature invalidated, boot will hit verification\n");
    free(nb);
    boot_free(&b);
    return rc;
}
