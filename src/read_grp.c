/*
 * read_grp.c 鈥斺€?鍙锛氳В鏋?descriptor 鍖虹殑鍒嗙粍缁撴瀯锛堢粍澶?{base,count} + 鍗曞厓琛岋級
 * 鎵弿 anchor-0x2000 .. anchor+0x2000锛?6B 涓€琛岋紱鍙墦鍗?缁勫ご"琛?q1 灏忎笖闈?, q0 涓哄爢鎸囬拡)
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define DESC_719 0x48ABAC8ULL
#define WIN      0x4000
static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[300]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}
static int fd = -1;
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
static unsigned char buf[WIN];
int readgrp_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_grp start ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);
    unsigned long long a0 = base + DESC_719 - WIN / 2;
    if (pread(fd, buf, WIN, (off_t)a0) != WIN) { lg("read fail"); fclose(mf); if (g_out) fclose(g_out); return 1; }
    lg("window 0x%llx..0x%llx", a0, a0 + WIN);
    int n = 0;
    for (int i = 0; i + 16 <= WIN; i += 16) {
        uint64_t q0, q1;
        memcpy(&q0, buf + i, 8);
        memcpy(&q1, buf + i + 8, 8);
        if (q1 == 0 || q1 > 0x200) continue;
        if (q0 < 0x100000000ULL || q0 > 0x8000000000ULL) continue;
        long long row = ((long long)a0 + i - (long long)(base + DESC_719)) / 16;
        lg("HDR row=%+5lld @0x%llx base=0x%llx count=%llu", row, a0 + i,
           (unsigned long long)q0, (unsigned long long)q1);
        n++;
        if (n > 120) { lg("..."); break; }
    }
    lg("headers=%d", n);
    fclose(mf);
    lg("=== read_grp end ===");
    if (g_out) fclose(g_out);
    return 0;
}
__attribute__((constructor)) static void readgrp_ctor(void) { readgrp_entry(); }

