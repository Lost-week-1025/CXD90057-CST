/* read_val.c — 只读: 以 descriptor 行里的值指针为锚，dump 其前后 0x80 字节，对比 719/720/721/722 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define DESC_719 0x48ABAC8ULL
static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[240]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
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
static uint64_t q(unsigned long long a) { uint64_t v = 0; pread(fd, &v, 8, (off_t)a); return v; }
int readval_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_val start ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);
    for (int r = 0; r < 4; r++) {
        unsigned long long row = base + DESC_719 + (unsigned long long)r * 16;
        uint64_t p0 = q(row), p1 = q(row + 8);
        lg("");
        lg("== row %+.0d  pid=%d  p0=0x%llx p1=0x%llx ==", r, 719 + r, (unsigned long long)p0, (unsigned long long)p1);
        if (p0 < 0x100000000ULL || p0 > 0x8000000000ULL) { lg("   p0 not heap"); continue; }
        for (int o = -0x20; o < 0x60; o += 8) {
            uint64_t v = q(p0 + o);
            lg("   %+03X: 0x%016llx", o, (unsigned long long)v);
        }
    }
    fclose(mf);
    lg("=== read_val end ===");
    if (g_out) fclose(g_out);
    return 0;
}
__attribute__((constructor)) static void readval_ctor(void) { readval_entry(); }
