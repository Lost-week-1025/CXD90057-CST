/*
 * dump_ctx.c —— 只读：扫描菜单 ID → 命中处 dump 上下文
 *
 * 逻辑：
 *   1. 在 appFw 的非执行段里扫 0x12DC / 0x12DD / 0x12E6
 *   2. 每个「新」命中（不在已知 12 处的）dump 前后各 0x200 字节
 *   3. 以 u32 为单位输出，并尝试把值解释成菜单 ID（0x12xx 范围）
 *
 * 只读：仅 /proc/self/maps 与 /proc/self/mem 读取；
 *       唯一写入是 /tmp/jiritsu/tmmc.jit（tmpfs）
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define MAX_HITS 32
#define CTX_BEFORE 0x200
#define CTX_AFTER  0x200
#define MAX_REGION (32u << 20)

static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static unsigned long long hexp(const char *s) {
    unsigned long long v = 0;
    while (*s) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        else break;
        v = v * 16 + (unsigned)d; s++;
    }
    return v;
}

static const unsigned int TARGETS[] = { 0x12DC, 0x12DD, 0x12E6 };
static const char *TNAMES[] = { "主项", "子项", "分组" };
static const int N_T = 3;

/* 已知的 12 个文件内位置 → 换算成 vaddr（段1 从文件 0x4489AA0 起，vaddr 加 0x10000） */
#define SEG1_FILE_START 0x4489AA0ULL
#define SEG1_DELTA      0x10000ULL
static unsigned long long f2v(unsigned long long fo) {
    return (fo >= SEG1_FILE_START) ? (fo + SEG1_DELTA) : fo;
}
static const unsigned long long KNOWN_FILE[] = {
    0x39D8388ULL, 0x3AE8138ULL, 0x3B32C40ULL, 0x53920B8ULL,
    0x4941690ULL, 0x47F1990ULL, 0x3676114ULL, 0x3957B4CULL, 0x395E72CULL,
    0x39D8378ULL, 0x3957B8CULL,
};
static const int N_KNOWN = (int)(sizeof(KNOWN_FILE)/sizeof(KNOWN_FILE[0]));

static int is_known(unsigned long long va) {
    for (int i = 0; i < N_KNOWN; i++) {
        unsigned long long k = f2v(KNOWN_FILE[i]);
        if (va >= k && va < k + 0x40) return 1;
    }
    return 0;
}

/* 把一个 u32 解释成备注 */
static const char *note_u32(unsigned int v, char *buf, size_t n) {
    if (v >= 0x12D0 && v <= 0x12F0) { snprintf(buf, n, "ID?"); return buf; }
    if (v == 0x80000000u) { snprintf(buf, n, "-2147483648"); return buf; }
    if (v <= 0x1000) { snprintf(buf, n, "小值"); return buf; }
    if (v > 0x7f000000u && v < 0x80000000u) { snprintf(buf, n, "指针?"); return buf; }
    snprintf(buf, n, "");
    return buf;
}

static void dump_ctx(int fd, unsigned long long base, unsigned long long hit,
                     unsigned long long lo_region, unsigned long long hi_region) {
    unsigned long long from = hit - CTX_BEFORE;
    if (from < lo_region) from = lo_region;
    unsigned long long to = hit + CTX_AFTER;
    if (to > hi_region) to = hi_region;
    lg("---- 上下文 0x%llx..0x%llx （命中 0x%llx）----", from, to, hit);
    for (unsigned long long a = from; a + 4 <= to; a += 16) {
        unsigned int w[4]; char nb[4][24];
        int ok = 1;
        for (int k = 0; k < 4; k++) {
            if (a + 4*k + 4 > to) { ok = 0; break; }
            if (pread(fd, &w[k], 4, (off_t)(a + 4*k)) != 4) { ok = 0; break; }
        }
        if (!ok) break;
        for (int k = 0; k < 4; k++) note_u32(w[k], nb[k], sizeof nb[k]);
        lg("  %s%08llx: %08x %08x %08x %08x   %-4s %-4s %-4s %-4s",
           (a <= hit && hit < a + 16) ? ">" : " ",
           a, w[0], w[1], w[2], w[3], nb[0], nb[1], nb[2], nb[3]);
    }
}

int dumpctx_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0,0,0,0};
        fwrite(z4, 1, 4, g_out); fflush(g_out);
    }
    lg("=== dump_ctx start ===");
    lg("build: %s %s  pid=%d", __DATE__, __TIME__, getpid());

    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) { lg("打不开 maps"); if (g_out) fclose(g_out); return 1; }

    char line[512];
    int hits = 0, newhits = 0;
    while (fgets(line, sizeof line, m) && newhits < MAX_HITS) {
        unsigned long long lo = hexp(line);
        const char *dash = strchr(line, '-');
        if (!dash) continue;
        unsigned long long hi = hexp(dash + 1);
        const char *sp = strchr(dash, ' ');
        if (!sp) continue;
        sp++;
        if (*sp != 'r') continue;
        if (!strstr(line, "appFw")) continue;
        if (sp[2] == 'x') continue;              /* 跳过可执行段 */
        if (hi <= lo || (hi - lo) > MAX_REGION) continue;

        FILE *mf = fopen("/proc/self/mem", "r");
        if (!mf) break;
        int fd = fileno(mf);
        unsigned char *buf = (unsigned char *)malloc(1 << 20);
        if (!buf) { fclose(mf); break; }
        unsigned long long cur = lo;
        while (cur < hi && newhits < MAX_HITS) {
            size_t want = (size_t)((hi - cur < (1u << 20)) ? (hi - cur) : (1u << 20));
            ssize_t got = pread(fd, buf, want, (off_t)cur);
            if (got < 4) break;
            for (ssize_t i = 0; i + 4 <= got; i += 4) {
                unsigned int v; memcpy(&v, buf + i, 4);
                for (int t = 0; t < N_T; t++) {
                    if (v != TARGETS[t]) continue;
                    hits++;
                    unsigned long long va = cur + (unsigned long long)i;
                    if (is_known(va)) continue;    /* 已知的跳过 */
                    newhits++;
                    lg("[新命中] %s 值=0x%X @0x%llx", TNAMES[t], TARGETS[t], va);
                    dump_ctx(fd, lo, va, lo, hi);
                }
            }
            cur += (unsigned long long)got;
        }
        free(buf);
        fclose(mf);
    }
    fclose(m);
    lg("--- 总命中 %d，其中新命中 %d ---", hits, newhits);
    lg("=== dump_ctx end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void dumpctx_ctor(void) { dumpctx_entry(); }