/*
 * read_gate.c —— 只读探查：读像素位移门禁相关的运行时 bss 节点
 *
 * 目的：
 *   1) 像素位移 (PID 0x02CF/719) descriptor 0x048ABAC8 的 base = 0x8D343D0
 *   2) 静音模式 (PID 0x02D1) base = 0x8D343F0 —— 已知可见，作对照
 *   3) CineEI (PID 0x0467/1127) base = 0x8D36D64 —— FireHydrant 已确认可用，作对照
 *   4) 三者的 descriptor 本体（确认运行时是否被改写）
 *
 * 全部只读：只通过 /proc/self/mem 做 pread，不写任何内存、不写 flash。
 * 唯一写入是 /tmp/jiritsu/tmmc.jit（tmpfs，断电即消失）。
 *
 * 编译：
 *   aarch64-none-linux-gnu-gcc -shared -fPIC -O2 -o read_gate.so read_gate.c
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

/* 这些是 ELF vaddr（运行时 = appFw 基址 + vaddr） */
#define V_PX_NODE     0x8D343D0ULL   /* 像素位移父项节点 */
#define V_SILENT_NODE 0x8D343F0ULL   /* 静音模式（可见对照） */
#define V_CINEEI_NODE 0x8D36D64ULL   /* CineEI（可用对照） */
#define V_PX_DESC     0x048ABAC8ULL  /* 像素位移 descriptor 本体 */
#define V_SILENT_DESC 0x048D7E68ULL  /* 静音 descriptor */
#define V_CINEEI_DESC 0x048B4950ULL  /* CineEI descriptor */

#define READ_LEN 0x100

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

static void dump_region(int fd, unsigned long long base, unsigned long long vaddr,
                        const char *label) {
    unsigned long long rt = base + vaddr;
    lg("");
    lg("==== %s : vaddr=0x%llx  rt=0x%llx ====", label, vaddr, rt);

    unsigned char buf[READ_LEN];
    ssize_t n = pread(fd, buf, READ_LEN, (off_t)rt);
    if (n <= 0) {
        lg("  pread 失败 errno=%d (%s) —— 该页可能不在映射内", errno, strerror(errno));
        return;
    }
    lg("  读到 %ld 字节", (long)n);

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
        lg("  +%03zx  %s |%s|", (size_t)i, hex, asc);
    }

    /* 若是 qword 数组，顺便按 qword 解读 */
    if (n >= 16) {
        lg("  -- qword 解读 --");
        for (ssize_t i = 0; i + 8 <= n && i < 0x80; i += 8) {
            unsigned long long q = 0;
            memcpy(&q, buf + i, 8);
            lg("    +%03zx: 0x%016llx", (size_t)i, q);
        }
    }
}

int readgate_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0, 0, 0, 0};
        fwrite(z4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== read_gate start ===");
    lg("build %s %s  pid=%d", __DATE__, __TIME__, getpid());

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) {
        lg("找不到 appFw 基址，退出");
        if (g_out) fclose(g_out);
        return 1;
    }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) {
        lg("打不开 /proc/self/mem errno=%d", errno);
        if (g_out) fclose(g_out);
        return 1;
    }
    int fd = fileno(mf);

    /* 1) 三组 bss 节点 */
    dump_region(fd, base, V_PX_NODE,     "px_shift  node (PID 719)  base");
    dump_region(fd, base, V_SILENT_NODE, "silent    node (PID 721)  base  [可见对照]");
    dump_region(fd, base, V_CINEEI_NODE, "CineEI    node (PID 1127) base  [可用对照]");

    /* 2) 三个 descriptor 本体（静态数据，看运行时是否被改写） */
    dump_region(fd, base, V_PX_DESC,     "px_shift  descriptor");
    dump_region(fd, base, V_SILENT_DESC, "silent    descriptor");
    dump_region(fd, base, V_CINEEI_DESC, "CineEI    descriptor");

    fclose(mf);
    lg("");
    lg("=== read_gate end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readgate_ctor(void) { readgate_entry(); }
