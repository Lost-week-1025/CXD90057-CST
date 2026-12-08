/* read_item_cells.c -- READ-ONLY runtime probe, prepared for the next camera session.
 *
 * Follows the CineEI field model (docs/36-37):
 *   value node = repeated { u64 base, u64 count, u64 cell[count] }
 *   CineEI's documented pairs {counter, flag, flag_slot} are the group-0 cells:
 *     PID 0x467: descriptor 0x48B4950, group0 = {0x8D36D64, 4}
 *                cells 0x8D36D65/66/67/68 ; doc flags = D67, D68
 *
 * For the target key 0x2CF two candidate descriptors exist (ambiguity found
 * offline), so both are read.  PID 0x467 is included as a control that must
 * reproduce the documented values.
 *
 * No writes. Small static buffers.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

typedef struct { unsigned int key; unsigned long long desc; } Ent;

static const Ent TBL[] = {
    /* target key -- both candidates */
    { 0x2CF, 0x048AB568ULL },
    { 0x2CF, 0x048ABAC8ULL },
    /* neighbours / controls */
    { 0x2CE, 0x048AB6E0ULL },
    { 0x2D0, 0x048D3D80ULL },
    { 0x2D1, 0x048D7E68ULL },
    { 0x2C8, 0x048F30C8ULL },
    /* CineEI documented anchors (must match docs) */
    { 0x467, 0x048B4950ULL },
    { 0x506, 0x048ADD80ULL },
    { 0x507, 0x048C2190ULL },
};

static FILE *g_out;

static void lg(const char *fmt, ...)
{
    char b[512];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (g_out) { fputs(b, g_out); fputc('\n', g_out); fflush(g_out); }
}

static unsigned long long find_base(void)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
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

static int memfd = -1;
static int rd(void *d, unsigned long long a, size_t n)
{
    if (memfd < 0) return -1;
    return pread(memfd, d, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}
static unsigned long long rdq(unsigned long long a)
{ unsigned long long v = 0; rd(&v, a, 8); return v; }
static unsigned char rdb(unsigned long long a, int *ok)
{ unsigned char v = 0; *ok = (rd(&v, a, 1) == 0); return v; }

int cells_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== read_item_cells v1 ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { fclose(g_out); return 1; }
    memfd = fileno(mf);

    for (unsigned i = 0; i < sizeof TBL / sizeof TBL[0]; i++) {
        unsigned long long d = base + TBL[i].desc;
        lg("");
        lg("---- key 0x%03X  desc 0x%09llX ----", TBL[i].key, TBL[i].desc);

        unsigned long long p = d;
        int gi, total = 0;
        for (gi = 0; gi < 24; gi++) {
            unsigned long long gbase = rdq(p);
            unsigned long long gcnt  = rdq(p + 8);
            if (gcnt > 0x40) break;                 /* end of node */
            if (gbase < 0x54F6DA8ULL || gbase >= 0x14955BC0ULL) {
                if (gcnt == 0 && gbase == 0) break;
            }
            char line[300]; int n = 0;
            n += snprintf(line + n, sizeof line - n,
                          "  g%-2d base=0x%09llX count=%-3llu", gi, gbase, gcnt);
            for (unsigned long long c = 0; c < gcnt && c < 0x40; c++) {
                unsigned long long cell = rdq(p + 16 + c * 8);
                int ok; unsigned char v = rdb(base + cell, &ok);
                /* print cell + the 4 bytes around it (persist_unit窗口) */
                n += snprintf(line + n, sizeof line - n,
                              " [0x%llX=%s%02X]", cell,
                              ok ? "" : "!", ok ? v : 0);
                total++;
                if (n > (int)sizeof line - 40) break;
            }
            lg("%s", line);
            p += 16 + gcnt * 8;
        }
        lg("  groups=%d cells=%d", gi, total);

        /* EI-style persist window: 0x20 bytes before group0 base */
        unsigned long long g0 = rdq(d);
        if (g0 >= 0x54F6DA8ULL && g0 < 0x14955BC0ULL) {
            char w[400]; int n = 0;
            n += snprintf(w + n, sizeof w - n, "  persist window (g0-0x10 .. g0+0x0F):");
            for (long off = -0x10; off < 0x10; off++) {
                int ok; unsigned char v = rdb(base + g0 + off, &ok);
                n += snprintf(w + n, sizeof w - n, " %+ld:%s%02X",
                              off, ok ? "" : "!", ok ? v : 0);
                if (n > (int)sizeof w - 20) break;
            }
            lg("%s", w);
        }
    }

    lg("");
    lg("=== end ===");
    fclose(mf);
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void cells_ctor(void) { cells_entry(); }
