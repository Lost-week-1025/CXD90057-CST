/*
 * scan_refs.c —— 只读：在 appFw 数据段中搜索"引用关键 descriptor 的指针"
 *
 * 判定问题：像素位移的 descriptor 是否被 UI 系统持有？
 *   目标1 px_shift descriptor  0x048ABAC8
 *   目标2 CineEI    descriptor  0x048B4950   [对照]
 *   目标3 PID 表基址            0x047EEBC0
 *   目标4 表描述符 slot         0x04E2D58
 *
 * 扫描范围：.data.rel.ro / .data / .got（约 16 MB）
 * 全部只读：仅 pread，不写内存、不写 flash。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

#define V_PX_DESC     0x048ABAC8ULL
#define V_CINEEI_DESC 0x048B4950ULL
#define V_PIDTBL      0x047EEBC0ULL
#define V_RESDESC     0x04E2D58ULL

/* 段表：vaddr, size */
static const struct { unsigned long long va, size; const char *name; } SECS[] = {
    {0x0449A430ULL, 0x09ABFC0ULL, ".data.rel.ro"},
    {0x04E46700ULL, 0x00D88E8ULL, ".got"},
    {0x04F20950ULL, 0x05D6458ULL, ".data"},
};

#define MAXHIT 24
#define CHUNK  (256 * 1024)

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

int scanrefs_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0, 0, 0, 0};
        fwrite(z4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== scan_refs start ===");
    lg("build %s %s pid=%d", __DATE__, __TIME__, getpid());

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("open mem errno=%d", errno); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    /* 目标运行时地址 */
    unsigned long long tva[4] = {V_PX_DESC, V_CINEEI_DESC, V_PIDTBL, V_RESDESC};
    unsigned long long tgt[4];
    const char *tname[4] = {
        "px_shift desc", "CineEI desc", "PID table", "res-desc slot"
    };
    int hits[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; i++) tgt[i] = base + tva[i];

    lg("");
    lg("目标:");
    for (int i = 0; i < 4; i++)
        lg("  [%d] %-14s vaddr=0x%08llx rt=0x%llx", i, tname[i], tva[i], tgt[i]);

    unsigned char *buf = (unsigned char *)malloc(CHUNK);
    if (!buf) { lg("malloc 失败"); fclose(mf); if (g_out) fclose(g_out); return 1; }

    for (unsigned s = 0; s < sizeof SECS / sizeof SECS[0]; s++) {
        unsigned long long va = SECS[s].va, size = SECS[s].size;
        lg("");
        lg("---- 扫描 %s vaddr=0x%llx size=0x%llx ----", SECS[s].name, va, size);
        unsigned long long done = 0;
        int readerr = 0;
        while (done < size) {
            size_t want = (size_t)((size - done) < CHUNK ? (size - done) : CHUNK);
            ssize_t n = pread(fd, buf, want, (off_t)(base + va + done));
            if (n <= 0) { readerr++; done += want; continue; }
            for (ssize_t i = 0; i + 8 <= n; i += 8) {
                unsigned long long v;
                memcpy(&v, buf + i, 8);
                for (int t = 0; t < 4; t++) {
                    if (v == tgt[t]) {
                        if (hits[t] < MAXHIT)
                            lg("  HIT [%d] %s  @ ref_vaddr=0x%llx",
                               t, tname[t], va + done + (unsigned long long)i);
                        hits[t]++;
                    }
                }
            }
            done += (unsigned long long)n;
        }
        if (readerr) lg("  (有 %d 块不可读)", readerr);
    }

    free(buf);
    lg("");
    lg("==== 汇总 ====");
    for (int t = 0; t < 4; t++)
        lg("  [%d] %-14s 命中 %d", t, tname[t], hits[t]);

    fclose(mf);
    lg("=== scan_refs end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void sr_ctor(void) { scanrefs_entry(); }
