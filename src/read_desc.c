/*
 * read_desc.c —— 只读：用自适应索引定位 descriptor，并解引用
 * 输出 /tmp/jiritsu/tmmc.jit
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

int readdesc_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_desc start ===");

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no mem"); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    unsigned long long tbl = base + 0x47EEBC0ULL;
    uint32_t ids[6] = {701, 707, 718, 719, 720, 721};

    for (int i = 0; i < 6; i++) {
        uint32_t want = ids[i];
        lg("");
        lg("---- pid %u : search rows %u..%u ----", want, want - 2, want + 2);
        int found = 0;
        for (int k = -2; k <= 2 && !found; k++) {
            long idx = (long)want + k;
            if (idx < 0) continue;
            uint32_t v = 0; uint64_t p = 0;
            if (rd(fd, tbl + (unsigned long long)idx * 16, &v, 4)) continue;
            if (rd(fd, tbl + (unsigned long long)idx * 16 + 8, &p, 8)) continue;
            lg("   row %ld : val=%u ptr=0x%llx %s", idx, v,
               (unsigned long long)p, (v == want ? "<== MATCH" : ""));
            if (v == want) {
                found = 1;
                uint64_t db = 0; uint32_t cnt = 0;
                if (rd(fd, p, &db, 8) == 0 && rd(fd, p + 8, &cnt, 4) == 0)
                    lg("        base=0x%llx count=%u", (unsigned long long)db, cnt);
                lg("        raw:");
                for (int q = 0; q < 16; q++) {
                    uint32_t x = 0;
                    if (rd(fd, p + q * 4, &x, 4)) break;
                    lg("          +%02X: %08X (%u)", q * 4, x, x);
                }
            }
        }
        if (!found) lg("   (no row with val==%u in +-2)", want);
    }

    fclose(mf);
    lg("=== read_desc end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readdesc_ctor(void) { readdesc_entry(); }
