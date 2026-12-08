/*
 * read_layers2.c —— 只读：不做地址过滤，直接 dump 根图层对象头
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[400];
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

static int rd(int fd, unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}

int readlayers2_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_layers2 start ===");

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no mem"); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    unsigned long long stem = base + 0x54F85A0ULL;
    lg("root layer slots @ rt=0x%llx", stem);

    for (int i = 0; i < 4; i++) {
        uint64_t p = 0;
        if (rd(fd, stem + i * 8, &p, 8)) { lg("layer%d read fail", i + 1); continue; }
        lg("");
        lg("---- layer%d ptr = 0x%llx ----", i + 1, (unsigned long long)p);
        if (!p) { lg("   null"); continue; }

        for (int q = 0; q < 20; q++) {
            uint64_t v = 0;
            if (rd(fd, p + q * 8, &v, 8)) { lg("   read stop at +%02X", q * 8); break; }
            lg("   +%03X: %016llx", q * 8, (unsigned long long)v);
        }
    }

    fclose(mf);
    lg("=== read_layers2 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readlayers2_ctor(void) { readlayers2_entry(); }
