/* SPDX-License-Identifier: GPL-3.0-only
 *
 * gta6-sky-fix-pssr: stops the sky flashing in GTA VI on PS5 Pro with PSSR on.
 *
 * Every frame the game hands PSSR its own exposure texture with option flags 1.
 * Setting bit 1 (kAutoExposure) makes libScePsml ignore that texture and measure
 * exposure itself. The patch is one byte in game memory, found by signature.
 *
 * Stays running and patches every launch of the game until the console reboots.
 * Process listing and memory access are based on ViceTuner by HSgod.
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unistd.h>

#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <ps5/mdbg.h>

#include "ptwalk.h"

#define NAME      "GTA VI sky fix"
#define LOCK_PORT 47104
#define CHUNK     0x100000u
#define TEXT_MAX  0x0a000000u   /* the game's code is about 0x08f00000 bytes */
#define FLAG_OFF  14u
#define STOCK     0x01u
#define AUTO_EXP  0x03u

static const char *const TITLES[] = { "PPSA01547", "PPSA29660", "PPSA38500" };

/* Known places, checked first. Any other version is searched. */
static const uint32_t KNOWN[] = {
    0x61f5ad5u,   /* 01.003.001 */
    0x62e6fb5u,   /* 01.002.001 */
};

/* mov [r15+0x130],1.0f / mov [rbp-0x48],FLAGS / mov qword [rbp-0x5c],0 */
static const uint8_t SITE[] = {
    0x41,0xc7,0x87,0x30,0x01,0x00,0x00,0x00,0x00,0x80,0x3f,
    0xc7,0x45,0xb8,0x01,0x00,0x00,0x00,
    0x48,0xc7,0x45,0xa4,0x00,0x00,0x00,0x00
};

typedef struct {
    char useless1[45];
    char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);
int sceKernelGetAppInfo(pid_t pid, void *info);

static void notify(const char *fmt, ...) {
    notify_request_t req;
    va_list ap;
    int n;
    memset(&req, 0, sizeof req);
    n = snprintf(req.message, sizeof req.message, NAME ": ");
    va_start(ap, fmt);
    vsnprintf(req.message + n, sizeof req.message - (size_t)n, fmt, ap);
    va_end(ap);
    klog_printf("%s\n", req.message);
    sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}

static int rd(pid_t pid, uint64_t addr, void *out, size_t len) {
    return mdbg_copyout(pid, (intptr_t)addr, out, len) ? -1 : 0;
}

static int wr(pid_t pid, uint64_t addr, const void *src, size_t len) {
    /* From 8.40 mdbg cannot write to a game's code pages. */
    if ((kernel_get_fw_version() & 0xffff0000u) >= 0x08400000u &&
        ptwalk_write((uint32_t)pid, addr, src, len) == PTWALK_OK)
        return 0;
    return mdbg_copyin(pid, src, (intptr_t)addr, len) ? -1 : 0;
}

static int is_gta(pid_t pid) {
    uint8_t info[0x100] = { 0 };
    if (sceKernelGetAppInfo(pid, info)) return 0;
    for (size_t i = 0; i + 9 <= sizeof info; i++)
        for (size_t t = 0; t < sizeof TITLES / sizeof *TITLES; t++)
            if (!memcmp(info + i, TITLES[t], 9)) return 1;
    return 0;
}

static pid_t find_game(void) {
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0 };
    size_t size = 0;
    uint8_t *buf;
    pid_t pid = 0;
    if (sysctl(mib, 4, NULL, &size, NULL, 0) || !(buf = malloc(size))) return 0;
    if (!sysctl(mib, 4, buf, &size, NULL, 0))
        for (uint8_t *p = buf; p < buf + size && !pid;) {
            struct kinfo_proc *ki = (struct kinfo_proc *)p;
            if (ki->ki_structsize <= 0) break;
            p += ki->ki_structsize;
            if (ki->ki_pid > 0 && !strncmp(ki->ki_comm, "eboot.bin", 9) && is_gta(ki->ki_pid))
                pid = ki->ki_pid;
        }
    free(buf);
    return pid;
}

static uint64_t game_base(pid_t pid) {
    uint32_t h;
    intptr_t b;
    if (kernel_dynlib_handle(pid, "eboot.bin", &h)) return 0;
    b = kernel_dynlib_mapbase_addr(pid, h);
    return b > 0 ? (uint64_t)b : 0;
}

/* The whole signature must match; only the flag byte may be stock or patched. */
static int is_site(const uint8_t *p) {
    return (p[FLAG_OFF] == STOCK || p[FLAG_OFF] == AUTO_EXP) &&
           !memcmp(p, SITE, FLAG_OFF) &&
           !memcmp(p + FLAG_OFF + 1, SITE + FLAG_OFF + 1, sizeof SITE - FLAG_OFF - 1);
}

static uint32_t known_site(pid_t pid, uint64_t base) {
    uint8_t cur[sizeof SITE];
    for (size_t i = 0; i < sizeof KNOWN / sizeof *KNOWN; i++)
        if (!rd(pid, base + KNOWN[i], cur, sizeof cur) && is_site(cur)) return KNOWN[i];
    return 0;
}

/* Used only if exactly one place in the game matches. */
static uint32_t search_site(pid_t pid, uint64_t base) {
    uint8_t *buf = malloc(CHUNK + sizeof SITE);
    uint32_t found = 0, hits = 0;
    if (!buf) return 0;
    for (uint32_t off = 0; off < TEXT_MAX; off += CHUNK) {
        size_t len = CHUNK + sizeof SITE - 1;   /* overlap, so a split match is seen once */
        if (rd(pid, base + off, buf, len)) {
            /* end of the code, or a hole: take what is readable page by page */
            memset(buf, 0, len);
            for (size_t p = 0; p < len; p += 0x1000)
                rd(pid, base + off + p, buf + p, len - p < 0x1000 ? len - p : 0x1000);
        }
        for (size_t i = 0; i < CHUNK; i++)
            if (buf[i] == SITE[0] && is_site(buf + i)) { found = off + (uint32_t)i; hits++; }
    }
    free(buf);
    klog_printf(NAME ": search found %u match(es), last at 0x%x\n", hits, found);
    return hits == 1 ? found : 0;
}

static void patch_game(pid_t pid) {
    const uint8_t on = AUTO_EXP;
    uint8_t cur = 0;
    uint64_t base = 0;
    uint32_t site = 0;

    /* The process shows up a moment before its code is loaded. */
    for (int i = 0; i < 100 && !site; i++) {
        if ((base = game_base(pid))) site = known_site(pid, base);
        if (!site) usleep(100000);
    }
    if (!base) { notify("could not reach the game. Nothing changed."); return; }
    if (!site) site = search_site(pid, base);
    if (!site) { notify("this game version is not supported. Nothing changed."); return; }

    if (!rd(pid, base + site + FLAG_OFF, &cur, 1) && cur == AUTO_EXP) { notify("already on"); return; }
    if (wr(pid, base + site + FLAG_OFF, &on, 1) || rd(pid, base + site + FLAG_OFF, &cur, 1) || cur != AUTO_EXP)
        notify("write failed. Restart the game and try again.");
    else
        notify("on");
}

int main(void) {
    struct sockaddr_in sa = { 0 };
    int lock = socket(AF_INET, SOCK_DGRAM, 0);
    pid_t pid;

    /* A bound port marks the running copy. */
    sa.sin_family = AF_INET;
    sa.sin_port = htons(LOCK_PORT);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (lock >= 0 && bind(lock, (struct sockaddr *)&sa, sizeof sa)) {
        notify("already running");
        return 1;
    }
    if (!find_game()) notify("ready. Start GTA VI.");
    for (;;) {
        while (!(pid = find_game())) usleep(500000);
        patch_game(pid);
        while (find_game() == pid) usleep(1000000);
    }
}
