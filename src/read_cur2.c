/*
 * read_cur2.c —— 只读：按 create_screen 的语义，读 view 对象（假设 view = base+0x54F8000）
 *   view+0x5dd0 = 当前屏幕项数
 *   view+0xa05e00 = 项数组（每项 8 字节）
 * 只读：<12 次有界 pread。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs）。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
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

int readcur2_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_cur2 start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long view = base + 0x54F8000ULL;
    uint64_t n = 0, off = 0;
    rd(view + 0x5DD0ULL, &n, 8);
    rd(view + 0x5DD8ULL, &off, 8);
    lg("view=0x%llx  +0x5dd0(n)=%llu  +0x5dd8(arena off)=0x%llx",
       view, (unsigned long long)n, (unsigned long long)off);

    unsigned long long arr = view + 0xA05E00ULL;
    lg("item array @0x%llx (read 8 entries):", arr);
    for (int i = 0; i < 8; i++) {
        uint64_t p = 0;
        if (rd(arr + i * 8, &p, 8)) { lg("  [%d] <fail>", i); break; }
        lg("  [%d] 0x%016llx", i, (unsigned long long)p);
        if (p && p > base && p < base + 0x54F6DA8ULL) {
            /* 跟随：打印该对象前 0x40 字节 */
            for (int o = 0; o < 0x40; o += 8) {
                uint64_t v = 0;
                if (rd(p + o, &v, 8)) break;
                lg("       +%02X: 0x%016llx", o, (unsigned long long)v);
            }
        }
    }
    fclose(mf);
    lg("=== read_cur2 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readcur2_ctor(void) { readcur2_entry(); }
