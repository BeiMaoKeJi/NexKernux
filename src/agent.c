/*
 * Agent mode: exposes the primitives over a unix socket so the manager layer
 * (RinUx) can drive patching and hooking without knowing the ABI.
 *
 * Protocol is line based, one request per connection, replies are lines:
 *   INFO                     -> image summary
 *   SYM <pattern>            -> symbol dump
 *   SCAN                     -> syscall table location
 *   HOOK_ADD <sym> <handler> -> install inline hook
 *   HOOK_DEL <sym>           -> remove hook
 *   HOOK_LIST                -> installed hooks
 *   KM_LOAD <path>           -> register a kernel module image
 *   KM_LIST                  -> registered kernel modules
 *   PATCH <sym> <hex>        -> patch function bytes
 */
#include "nk.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define MAX_HOOKS 32
#define MAX_KMS   32

static nk_hook g_hooks[MAX_HOOKS];
static int     g_nhooks;
static char    g_kms[MAX_KMS][256];
static int     g_nkms;

static void out(int fd, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    size_t n = strlen(buf);
    if (write(fd, buf, n) != (ssize_t)n) { /* peer closed */ }
}

static nk_hook *find_hook(const char *sym)
{
    for (int i = 0; i < g_nhooks; i++)
        if (!strcmp(g_hooks[i].sym, sym)) return &g_hooks[i];
    return NULL;
}

static void handle(int fd, nk_image *img, char *line)
{
    line[strcspn(line, "\r\n")] = 0;

    if (!strcmp(line, "INFO")) {
        out(fd, "image %s size %zu base 0x%llx syms %zu\n",
            img->path, img->size, (unsigned long long)img->runtime_base, img->syms.n);
        return;
    }
    if (!strcmp(line, "SCAN")) {
        nk_systab tab;
        if (nk_syscall_scan(img, &tab) != NK_OK) { out(fd, "ERR no-systab\n"); return; }
        out(fd, "systab off=0x%llx entries=%zu first=0x%llx\n",
            (unsigned long long)tab.off, tab.entries, (unsigned long long)tab.first);
        return;
    }
    if (!strncmp(line, "SYM", 3)) {
        const char *pat = line[3] == ' ' ? line + 4 : "";
        int shown = 0;
        for (size_t i = 0; i < img->syms.n && shown < 64; i++) {
            if (*pat && !strstr(img->syms.v[i].name, pat)) continue;
            out(fd, "0x%llx %s\n", (unsigned long long)img->syms.v[i].addr, img->syms.v[i].name);
            shown++;
        }
        out(fd, "OK %d symbol(s)\n", shown);
        return;
    }
    if (!strncmp(line, "HOOK_ADD ", 9)) {
        char sym[NK_NAME_MAX] = {0};
        unsigned long long handler = 0;
        if (sscanf(line + 9, "%159s 0x%llx", sym, &handler) < 2 &&
            sscanf(line + 9, "%159s %llu", sym, &handler) < 2) {
            out(fd, "ERR args\n");
            return;
        }
        if (find_hook(sym)) { out(fd, "ERR already-hooked\n"); return; }
        if (g_nhooks >= MAX_HOOKS) { out(fd, "ERR table-full\n"); return; }
        nk_hook *h = &g_hooks[g_nhooks];
        if (nk_hook_install(img, h, sym, handler) != NK_OK) {
            out(fd, "ERR no-symbol-or-range\n");
            return;
        }
        g_nhooks++;
        out(fd, "OK hook %s at +0x%llx -> 0x%llx\n", sym,
            (unsigned long long)h->site, handler);
        return;
    }
    if (!strncmp(line, "HOOK_DEL ", 9)) {
        char sym[NK_NAME_MAX] = {0};
        sscanf(line + 9, "%159s", sym);
        nk_hook *h = find_hook(sym);
        if (!h) { out(fd, "ERR not-hooked\n"); return; }
        if (nk_hook_remove(img, h) != NK_OK) { out(fd, "ERR restore-failed\n"); return; }
        *h = g_hooks[--g_nhooks];
        out(fd, "OK removed %s\n", sym);
        return;
    }
    if (!strcmp(line, "HOOK_LIST")) {
        if (!g_nhooks) out(fd, "(none)\n");
        for (int i = 0; i < g_nhooks; i++)
            out(fd, "hook|%s @ +0x%llx\n", g_hooks[i].sym, (unsigned long long)g_hooks[i].site);
        return;
    }
    if (!strncmp(line, "KM_LOAD ", 8)) {
        if (g_nkms >= MAX_KMS) { out(fd, "ERR table-full\n"); return; }
        snprintf(g_kms[g_nkms++], 256, "%s", line + 8);
        out(fd, "OK loaded %s\n", line + 8);
        return;
    }
    if (!strcmp(line, "KM_LIST")) {
        if (!g_nkms) out(fd, "(none)\n");
        for (int i = 0; i < g_nkms; i++) out(fd, "ko|%s\n", g_kms[i]);
        return;
    }
    if (!strncmp(line, "PATCH ", 6)) {
        char sym[NK_NAME_MAX] = {0}, hex[64] = {0};
        sscanf(line + 6, "%159s %63s", sym, hex);
        uint8_t bytes[16];
        int len = 0;
        for (int i = 0; hex[i] && hex[i + 1] && len < 16; i += 2) {
            char b[3] = { hex[i], hex[i + 1], 0 };
            bytes[len++] = (uint8_t)strtoul(b, NULL, 16);
        }
        nk_patch *p = nk_patch_at_sym(img, sym, bytes, (uint8_t)len);
        if (!p) { out(fd, "ERR no-symbol\n"); return; }
        nk_patch_write(img, p);
        out(fd, "OK patched %s (+0x%llx) %d byte(s)\n", sym,
            (unsigned long long)p->off, p->len);
        nk_patch_list_free(p);
        return;
    }
    out(fd, "ERR unknown-command\n");
}

int agent_run(nk_image *img, const char *sockpath)
{
    unlink(sockpath);

    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }

    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", sockpath);

    if (bind(srv, (struct sockaddr *)&sa, sizeof sa) != 0) { perror("bind"); return 1; }
    chmod(sockpath, 0660);
    if (listen(srv, 16) != 0) { perror("listen"); return 1; }

    signal(SIGPIPE, SIG_IGN);
    fprintf(stderr, "nexkernux: agent on %s, %zu symbols, base 0x%llx\n",
            sockpath, img->syms.n, (unsigned long long)img->runtime_base);

    for (;;) {
        int fd = accept(srv, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        char line[1024];
        ssize_t n = read(fd, line, sizeof line - 1);
        if (n > 0) {
            line[n] = 0;
            handle(fd, img, line);
        }
        close(fd);
    }
    close(srv);
    return 0;
}
