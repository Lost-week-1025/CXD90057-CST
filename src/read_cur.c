/*
 * read_cur.c —— 只读：极少量读，读「当前屏幕」相关字段
 *   1) obj = base+0x54F85D0；读 obj+0x1c0..0x200（close_screen_i 用 +0x1d0 存当前 screen id）
 *   2) 读 obj+0x28（疑似 view 指针）；若在 appFw 数据区，读 view+0x5dd0(项数) 与 view+0xa05e00(项数组)
 * 只读：全部是有界 pread（<16 次）。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs）。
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

int readcur_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_cur start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long obj = base + 0x54F85D0ULL;
    lg("obj=0x%llx (+0x1c0..0x200):", obj);
    for (int o = 0x1c0; o < 0x200; o += 8) {
        uint64_t v = 0;
        if (rd(obj + o, &v, 8)) { lg("  +%03X <fail>", o); break; }
        lg("  +%03X: 0x%016llx", o, (unsigned long long)v);
    }

    uint64_t view = 0;
    rd(obj + 0x28, &view, 8);
    lg("");
    lg("obj+0x28 = 0x%llx", (unsigned long long)view);
    unsigned long long lo = base + 0x4F20950ULL, hi = base + 0x54F6DA8ULL;
    if (view >= base && view < base + 0x54F6DA8ULL) {
        lg("view candidate inside appFw data; dumping:");
        for (int o = 0; o < 0x40; o += 8) {
            uint64_t v = 0;
            if (rd((unsigned long long)view + o, &v, 8)) break;
            lg("   view+%02X: 0x%016llx", o, (unsigned long long)v);
        }
        uint64_t n = 0, p0 = 0;
        if (rd((unsigned long long)view + 0x5DD0ULL, &n, 8) == 0)
            lg("   view+0x5dd0 (count) = %llu", (unsigned long long)n);
        if (rd((unsigned long long)view + 0xA05E00ULL, &p0, 8) == 0)
            lg("   view+0xa05e00[0] = 0x%llx", (unsigned long long)p0);
    } else {
        lg("obj+0x28 not in .data (lo=0x%llx hi=0x%llx)", lo, hi);
    }
    fclose(mf);
    lg("=== read_cur end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readcur_ctor(void) { readcur_entry(); }
