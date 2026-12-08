/*
 * read_view.c —— 只读：dump appFw base+0x54F85D0 处的 UI 对象(0x200B) 及其 vtable(0x60B)
 * 该对象的 vptr = base+0x49FAC98（appFw .data.rel.ro 内的 view 类虚表）
 * 只读：仅 pread。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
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

int readview_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_view start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long obj = base + 0x54F85D0ULL;
    lg("object @0x%llx", obj);
    for (int o = 0; o < 0x200; o += 8) {
        uint64_t v = 0;
        if (rd(obj + o, &v, 8)) { lg("  +%03X <fail>", o); break; }
        lg("  +%03X: %016llx", o, (unsigned long long)v);
    }
    lg("");
    lg("vtable @0x%llx (+0x00..+0x58)", base + 0x49FAC98ULL);
    for (int o = 0; o < 0x60; o += 8) {
        uint64_t v = 0;
        if (rd(base + 0x49FAC98ULL + o, &v, 8)) break;
        lg("  +%02X: 0x%llx", o, (unsigned long long)v);
    }
    fclose(mf);
    lg("=== read_view end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readview_ctor(void) { readview_entry(); }
