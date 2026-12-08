/*
 * scan_refs2.c —— 只读：搜索 UI 资源表 / PRM / VAL / handler 表的持有者
 *
 * 上一轮结论：descriptor 只被 PID 表引用，PID 表零引用。
 * 本轮换目标：看"UI 资源表项"等是否被运行时持有，从而找到 UI 数据入口。
 *
 * 全部只读：仅 pread。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

#define N 6
static const unsigned long long TVA[N] = {
    0x04941670ULL,  /* px_shift UI 资源表项 */
    0x04941690ULL,  /* 0x12DC UI 资源表项 */
    0x047F1990ULL,  /* handler 表项 */
    0x0491D8E0ULL,  /* PRM_setting_px_shift 名表项 */
    0x0492DD98ULL,  /* VAL_..._OFF 名表项 */
    0x047EEBC0ULL,  /* PID 表（对照，已知 0） */
};
static const char *TN[N] = {
    "px UI res", "0x12DC res", "handler tbl", "PRM tbl", "VAL tbl", "PID tbl"
};

static const struct { unsigned long long va, size; const char *name; } SECS[] = {
    {0x0449A430ULL, 0x09ABFC0ULL, ".data.rel.ro"},
    {0x04E46700ULL, 0x00D88E8ULL, ".got"},
    {0x04F20950ULL, 0x05D6458ULL, ".data"},
};

#define MAXHIT 16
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

int scanrefs2_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0, 0, 0, 0};
        fwrite(z4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== scan_refs2 start ===");
    lg("build %s %s pid=%d", __DATE__, __TIME__, getpid());

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("open mem errno=%d", errno); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    unsigned long long tgt[N];
    int hits[N];
    for (int i = 0; i < N; i++) { tgt[i] = base + TVA[i]; hits[i] = 0; }

    lg("目标:");
    for (int i = 0; i < N; i++)
        lg("  [%d] %-12s vaddr=0x%08llx", i, TN[i], TVA[i]);

    unsigned char *buf = (unsigned char *)malloc(CHUNK);
    if (!buf) { fclose(mf); if (g_out) fclose(g_out); return 1; }

    for (unsigned s = 0; s < sizeof SECS / sizeof SECS[0]; s++) {
        unsigned long long va = SECS[s].va, size = SECS[s].size, done = 0;
        int readerr = 0;
        while (done < size) {
            size_t want = (size_t)((size - done) < CHUNK ? (size - done) : CHUNK);
            ssize_t n = pread(fd, buf, want, (off_t)(base + va + done));
            if (n <= 0) { readerr++; done += want; continue; }
            for (ssize_t i = 0; i + 8 <= n; i += 8) {
                unsigned long long v;
                memcpy(&v, buf + i, 8);
                for (int t = 0; t < N; t++) {
                    if (v == tgt[t]) {
                        if (hits[t] < MAXHIT)
                            lg("  HIT [%d] %-12s @ %s+0x%llx (vaddr 0x%llx)",
                               t, TN[t], SECS[s].name,
                               done + (unsigned long long)i,
                               va + done + (unsigned long long)i);
                        hits[t]++;
                    }
                }
            }
            done += (unsigned long long)n;
        }
        if (readerr) lg("  (%s 有 %d 块不可读)", SECS[s].name, readerr);
    }

    free(buf);
    lg("");
    lg("==== 汇总 ====");
    for (int t = 0; t < N; t++) lg("  [%d] %-12s 命中 %d", t, TN[t], hits[t]);

    fclose(mf);
    lg("=== scan_refs2 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void sr2_ctor(void) { scanrefs2_entry(); }
