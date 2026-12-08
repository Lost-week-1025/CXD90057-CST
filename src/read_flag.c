/*
 * read_flag.c —— 只读：读三个 UI 项的 flag 字节（descriptor+0x20 指向的地址）
 *
 * 依据 FireHydrant：descriptor 的 +0x20 存放"flag 指针"，flag 字节为 0/1
 *   CineEI   : descriptor 0x048B4950 +0x20 -> 0x8D36D67  （已知可用）
 *   px_shift : descriptor 0x048ABAC8 +0x20 -> 0x8D34318  （待测）
 *   silent   : descriptor 0x048D7E68 +0x20 -> 0x8D4009C0 （已知可见）
 *
 * 全部只读：只做 pread，不写内存、不写 flash。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

#define V_PX_FLAG     0x8D34318ULL
#define V_SILENT_FLAG 0x8D4009C0ULL
#define V_CINEEI_FLAG 0x8D36D67ULL

static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512];
    unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *dash = strchr(line, '-');
        if (!dash) continue;
        unsigned long long lo = 0;
        for (const char *p = line; p < dash; p++) {
            int v;
            if (*p >= '0' && *p <= '9') v = *p - '0';
            else if (*p >= 'a' && *p <= 'f') v = *p - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        const char *off = strstr(line, " 00000000 ");
        if (off) { base = lo; break; }
        if (!base) base = lo;
    }
    fclose(m);
    return base;
}

/* 从 rt - back 读到 rt + fwd，标记 flag 位置 */
static void dump_flag(int fd, unsigned long long base, unsigned long long vaddr,
                      const char *label, long back, long fwd) {
    unsigned long long rt = base + vaddr;
    unsigned long long from = rt - (unsigned long long)back;
    long total = back + fwd;
    unsigned char buf[512];
    if (total > (long)sizeof buf) total = sizeof buf;

    lg("");
    lg("==== %s : flag vaddr=0x%llx rt=0x%llx ====", label, vaddr, rt);
    ssize_t n = pread(fd, buf, (size_t)total, (off_t)from);
    if (n <= 0) {
        lg("  pread 失败 errno=%d (%s)", errno, strerror(errno));
        return;
    }
    lg("  读 0x%llx..0x%llx 共 %ld 字节", from, from + n, (long)n);
    for (ssize_t i = 0; i < n; i += 16) {
        char hex[64];
        char asc[20];
        int hp = 0;
        for (int k = 0; k < 16; k++) {
            if (i + k < n)
                hp += snprintf(hex + hp, sizeof hex - hp, "%02x ", buf[i + k]);
            else
                hp += snprintf(hex + hp, sizeof hex - hp, "   ");
            asc[k] = (i + k < n && buf[i + k] >= 32 && buf[i + k] < 127) ? buf[i + k] : '.';
        }
        asc[16] = 0;
        long rel = (long)(from + i) - (long)rt;
        char mark = (rel <= 0 && rel + 16 > 0) ? '*' : ' ';
        lg("  %c%+04ld  %s |%s|", mark, rel, hex, asc);
    }
    /* 直接报 flag 值 */
    unsigned char fv = 0;
    if (pread(fd, &fv, 1, (off_t)rt) == 1) {
        lg("  >>> FLAG BYTE @0x%llx = 0x%02x (%u)", rt, fv, fv);
    }
}

int readflag_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0, 0, 0, 0};
        fwrite(z4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== read_flag start ===");
    lg("build %s %s pid=%d", __DATE__, __TIME__, getpid());

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("打不开 mem errno=%d", errno); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    dump_flag(fd, base, V_PX_FLAG,     "px_shift  FLAG (PID 719)", 0x40, 0x40);
    dump_flag(fd, base, V_CINEEI_FLAG, "CineEI    FLAG (PID 1127) [可用对照]", 0x20, 0x30);
    dump_flag(fd, base, V_SILENT_FLAG, "silent    FLAG (PID 721) [可见对照]", 0x40, 0x40);

    fclose(mf);
    lg("");
    lg("=== read_flag end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readflag_ctor(void) { readflag_entry(); }
