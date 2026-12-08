/*
 * dump_cap.c —— 只读：dump 0x053920B8 表前后各 0x600 字节
 *
 * 目的：看这张表的完整结构。每 16 字节一条：(id, node, counter, flag)
 *       邻近条目如果是"可见"的菜单项，其 flag 应该与像素位移不同，
 *       对照就能确认字段含义与门禁位置。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define TABLE_FILE_ADDR 0x053920B8ULL
#define SEG1_FILE_START 0x4489AA0ULL
#define SEG1_DELTA      0x10000ULL
#define RANGE_BEFORE    0x600
#define RANGE_AFTER     0x600

static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

/* 找 appFw 基址（复用之前的办法：扫 /proc/self/maps） */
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
        /* 第一个映射通常是 offset 0 的段 */
        const char *off = strstr(line, " 00000000 ");
        if (off) { base = lo; break; }
        if (!base) base = lo;
    }
    fclose(m);
    return base;
}

int dumpcap_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0,0,0,0};
        fwrite(z4, 1, 4, g_out); fflush(g_out);
    }
    lg("=== dump_cap start ===");
    lg("build: %s %s  pid=%d", __DATE__, __TIME__, getpid());

    unsigned long long base = find_base();
    lg("appFw 基址 = 0x%llx", base);
    if (!base) { lg("找不到基址"); if (g_out) fclose(g_out); return 1; }

    unsigned long long vaddr = (TABLE_FILE_ADDR >= SEG1_FILE_START)
                               ? (TABLE_FILE_ADDR + SEG1_DELTA)
                               : TABLE_FILE_ADDR;
    unsigned long long rt = base + vaddr;
    lg("表文件地址 0x%llx → vaddr 0x%llx → 运行时 0x%llx",
       (unsigned long long)TABLE_FILE_ADDR, vaddr, rt);

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("打不开 mem"); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    unsigned long long from = rt - RANGE_BEFORE;
    unsigned long long to = rt + RANGE_AFTER;
    lg("---- 范围 0x%llx..0x%llx（* = 目标条目）----", from, to);

    for (unsigned long long a = from; a + 16 <= to; a += 16) {
        unsigned int w[4];
        if (pread(fd, w, 16, (off_t)a) != 16) break;
        long long delta = (long long)a - (long long)rt;
        lg("%c 0x%llx %+6lld | %08x %08x %08x %08x | id=0x%X n=%u c=%u f=0x%X",
           (a == rt) ? '*' : ' ', a, delta, w[0], w[1], w[2], w[3],
           w[0], w[1], w[2], w[3]);
    }
    fclose(mf);
    lg("=== dump_cap end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void dumpcap_ctor(void) { dumpcap_entry(); }
