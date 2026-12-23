/*
 * NexKernux - kernel patching and hooking primitives for ARM64 Android.
 * Base layer only: symbol recovery, static patching, injection, hooks.
 * No authorization, no module manager, no UI.
 */
#ifndef NK_H
#define NK_H

#include <stdint.h>
#include <stddef.h>

#define NK_OK 0
#define NK_EINVAL 1
#define NK_EIO 2
#define NK_ENOSYM 3
#define NK_EFORMAT 4

#define NK_NAME_MAX 160
#define NK_MAX_SYMS 200000

typedef struct {
    uint64_t addr;
    char name[NK_NAME_MAX];
} nk_sym;

typedef struct {
    nk_sym *v;
    size_t n;
} nk_symtab;

typedef struct {
    char path[512];
    uint8_t *data;
    size_t size;

    int gzip;
    uint64_t text_offset;
    uint64_t image_size;
    uint64_t flags;
    uint64_t runtime_base;   /* _stext runtime address */

    nk_symtab syms;
} nk_image;

typedef struct nk_patch nk_patch;
struct nk_patch {
    uint64_t off;
    uint8_t  orig[16];
    uint8_t  repl[16];
    uint8_t  len;
    nk_patch *next;
};

/* image.c */
int  nk_image_load(nk_image *img, const char *path);
void nk_image_free(nk_image *img);
int  nk_image_save(const nk_image *img, const char *path);
int  nk_image_info(const nk_image *img);

/* kallsyms.c */
int  nk_kallsyms_recover(nk_image *img);
const nk_sym *nk_sym_find(const nk_image *img, const char *name);
int  nk_sym_addr(const nk_image *img, const char *name, uint64_t *out);

/* arm64.c */
uint32_t nk_arm64_br(uint32_t rn);
uint32_t nk_arm64_ldr_lit(uint32_t rt, int64_t byte_off);
uint32_t nk_arm64_movz(uint32_t rd, uint16_t imm16, int shift);
uint32_t nk_arm64_movk(uint32_t rd, uint16_t imm16, int shift);
int  nk_arm64_mov_imm(uint64_t value, uint32_t rd, uint32_t out[4]);
uint8_t nk_arm64_jump(uint64_t from, uint64_t to, uint8_t out[16]);

/* patch.c */
nk_patch *nk_patch_new(uint64_t off, const uint8_t *repl, uint8_t len);
void      nk_patch_list_free(nk_patch *p);
int       nk_patch_write(nk_image *img, nk_patch *list);
nk_patch *nk_patch_at_sym(nk_image *img, const char *sym, const uint8_t *repl, uint8_t len);
int       nk_patch_diff_report(const nk_image *a, const nk_image *b);

/* hook.c */
typedef struct {
    char     sym[NK_NAME_MAX];
    uint64_t site;
    uint8_t  saved[16];
    uint8_t  saved_len;
    int      installed;
} nk_hook;

int nk_hook_install(nk_image *img, nk_hook *h, const char *sym, uint64_t handler);
int nk_hook_remove(nk_image *img, nk_hook *h);
void nk_hook_dump(const nk_image *img, const nk_hook *h);

int agent_run(nk_image *img, const char *sockpath);

/* boot.c - Android boot image handling */
int nk_boot_info(const char *path);
int nk_boot_unpack(const char *path, const char *outdir);
int nk_boot_repack(const char *src, const char *kernel_path, const char *out);
int nk_boot_patch(const char *src, const char *out, size_t koff, const uint8_t *bytes, size_t n);

/* syscall.c */
typedef struct {
    uint64_t off;      /* byte offset of table inside image */
    size_t   entries;
    uint64_t first;
} nk_systab;

int nk_syscall_scan(const nk_image *img, nk_systab *out);
int nk_syscall_hook(nk_image *img, const nk_systab *tab, uint32_t nr, uint64_t handler);
uint64_t nk_syscall_get(const nk_image *img, const nk_systab *tab, uint32_t nr);

#endif
