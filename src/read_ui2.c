/*
 * read_ui2.c —— 只读：小范围精读 UI 全局区
 *   1) 读 base+0x54F85C0 起 0x1000 字节，逐 qword 打印并标注指针归属
 *   2) 跟随前若干个 bss/heap 指针，各 dump 0x60 字节
 * 只读：仅有界 pread。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define GLOB 0x54F85C0ULL
#define LEN  0x1000
#define MAXF 8

static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[400]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}
static int fd = -1;
static int rd(unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}
static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r"); if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *p = line; unsigned long long lo = 0;
        for (; p < line + 32 && *p && *p != '-'; p++) {
            int v; char c = *p;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        if (!strstr(line, " 00000000 ")) { if (!base) base = lo; continue; }
        base = lo; break;
    }
    fclose(m); return base;
}

int readui2_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_ui2 start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long a0 = base + GLOB;
    unsigned long long bss_lo = base + 0x54F6DA8ULL;
    unsigned long long bss_hi = bss_lo + 0xF3F1E18ULL;
    unsigned long long txt_lo = base + 0x176D090ULL;
    unsigned long long txt_hi = base + 0x3632CC0ULL;
    unsigned long long rod_lo = base + 0x3632CD0ULL;
    unsigned long long rod_hi = base + 0x4482CCCULL;

    static uint64_t q[LEN / 8];
    if (rd(a0, q, LEN)) { lg("bulk read fail"); fclose(mf); if (g_out) fclose(g_out); return 1; }
    lg("bulk read ok: 0x%llx..0x%llx", a0, a0 + LEN);

    int follow[MAXF]; int nf = 0;
    for (int i = 0; i < LEN / 8; i++) {
        uint64_t v = q[i];
        if (!v) continue;
        const char *tag = "";
        if (txt_lo <= v && v < txt_hi) tag = "TEXT";
        else if (rod_lo <= v && v < rod_hi) tag = "RODATA";
        else if (bss_lo <= v && v < bss_hi) tag = "BSS";
        else if (v >= 0x7f0000000000ULL) tag = "HEAP/LIB";
        else if (v < 0x100000) tag = "small";
        lg("+%04X: 0x%016llx  %s", i * 8, (unsigned long long)v, tag);
        if ((tag[0] == 'B' || tag[0] == 'H') && nf < MAXF) follow[nf++] = i;
    }
    lg("");
    lg("followers=%d", nf);
    for (int k = 0; k < nf; k++) {
        int i = follow[k];
        unsigned long long p = q[i];
        lg("");
        lg("---- follow +%04X -> 0x%llx ----", i * 8, p);
        for (int o = 0; o < 0x60; o += 8) {
            uint64_t v = 0;
            if (rd(p + o, &v, 8)) { lg("  +%02X <fail>", o); break; }
            lg("  +%02X: 0x%016llx", o, (unsigned long long)v);
        }
    }
    fclose(mf);
    lg("=== read_ui2 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readui2_ctor(void) { readui2_entry(); }
