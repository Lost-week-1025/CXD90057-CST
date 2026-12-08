/*
 * read_layer2.c —— 只读：dump 4 个根图层对象 0x200 字节 + 其内部指针指向的窗口
 * 只读：不写任何目标内存。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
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
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r"); if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *dash = strchr(line, '-'); if (!dash) continue;
        unsigned long long lo = 0;
        for (const char *p = line; p < dash; p++) {
            int v; char c = *p;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        const char *off = strstr(line, " 00000000 ");
        if (off) { base = lo; break; }
        if (!base) base = lo;
    }
    fclose(m); return base;
}

static int fd = -1;
static int rd(unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}

static void dump_region(const char *tag, unsigned long long a, int bytes) {
    lg("");
    lg("---- %s @0x%llx (%d bytes) ----", tag, a, bytes);
    for (int o = 0; o < bytes; o += 8) {
        uint64_t v = 0;
        if (rd(a + o, &v, 8)) { lg("  +%03X: <read fail>", o); break; }
        lg("  +%03X: %016llx", o, (unsigned long long)v);
    }
}

int readlayer2_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_layer2 start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no /proc/self/mem"); if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long stem = base + 0x54F85A0ULL;
    unsigned long long lay[4] = {0,0,0,0};
    for (int i = 0; i < 4; i++) {
        if (rd(stem + i * 8, &lay[i], 8)) lay[i] = 0;
        lg("layer%d = 0x%llx", i + 1, lay[i]);
    }

    for (int i = 0; i < 4; i++) {
        if (!lay[i]) continue;
        lg("");
        lg("########## layer%d ##########", i + 1);
        dump_region("layer", lay[i], 0x200);
        uint64_t p60 = 0, p68 = 0, p18 = 0, p20 = 0, p28 = 0, p38 = 0, p58 = 0;
        rd(lay[i] + 0x18, &p18, 8); rd(lay[i] + 0x20, &p20, 8);
        rd(lay[i] + 0x28, &p28, 8); rd(lay[i] + 0x38, &p38, 8);
        rd(lay[i] + 0x58, &p58, 8); rd(lay[i] + 0x60, &p60, 8);
        rd(lay[i] + 0x68, &p68, 8);
        /* 只跟随低地址池指针（< 0x20000000），避免把 0x7f.. 库地址当对象 */
        if (p60 && p60 < 0x20000000ULL) dump_region("+0x60", p60, 0x200);
        if (p68 && p68 < 0x20000000ULL) dump_region("+0x68", p68, 0x200);
        if (p18 && p18 < 0x20000000ULL) dump_region("+0x18", p18, 0x100);
        if (p20 && p20 < 0x20000000ULL) dump_region("+0x20", p20 - 0x10, 0x100);
        if (p28 && p28 < 0x20000000ULL) dump_region("+0x28", p28 - 0x10, 0x100);
        if (p58 && p58 > 0x10000000ULL) lg("(+0x58 指向高地址 0x%llx，跳过)", p58);
    }
    fclose(mf);
    lg("=== read_layer2 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readlayer2_ctor(void) { readlayer2_entry(); }
