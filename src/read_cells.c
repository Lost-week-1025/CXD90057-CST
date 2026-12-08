/* read_cells.c -- READ-ONLY.
 *
 * Decode, at runtime, each item's value row and the variable-length groups that
 * follow it, then read every 1-byte cell.  These cells are the prime candidate
 * for CineEI's per-item availability/capability bytes.
 *
 * Format: row = {u64 slot, u64 second}; then groups of
 *         header {u64 base, u64 count}, cells = base+1 .. base+count.
 *
 * No writes. Static buffers tiny.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH   "/tmp/jiritsu/tmmc.jit"
#define ORD_ARRAY  0x47EEBC8ULL
#define ORD_LO     0x2C0ULL
#define ORD_HI     0x2F0ULL
#define BSS_LO     0x54F6DA8ULL
#define BSS_HI     0x14955BC0ULL

static FILE *g_out = NULL;
static int   g_fd  = -1;

static void lg(const char *fmt, ...)
{
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}

static unsigned long long find_base(void)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512];
    unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *p = line;
        unsigned long long lo = 0;
        for (; p < line + 32 && *p && *p != '-'; p++) {
            char c = *p;
            int v;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        if (!strstr(line, " 00000000 ")) { if (!base) base = lo; continue; }
        base = lo;
        break;
    }
    fclose(m);
    return base;
}

static int rd(void *dst, unsigned long long a, size_t n)
{
    if (g_fd < 0) return -1;
    ssize_t r = pread(g_fd, dst, n, (off_t)a);
    return (r == (ssize_t)n) ? 0 : -1;
}

static uint64_t rdq(unsigned long long a)
{
    uint64_t v = 0;
    if (rd(&v, a, 8)) return 0;
    return v;
}

static int rdbyte(unsigned long long a, unsigned char *out)
{
    return rd(out, a, 1);
}

int cells_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== read_cells v1 start ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { fclose(g_out); return 1; }
    g_fd = fileno(mf);

    unsigned long long arr = base + ORD_ARRAY;
    for (unsigned long long o = ORD_LO; o < ORD_HI; o++) {
        unsigned long long rec = arr + o * 16;
        uint64_t rowptr = rdq(rec);
        uint64_t tag = rdq(rec + 8);
        if (tag != o) continue;
        unsigned long long rowaddr = (rowptr < 0x100000000ULL)
                                     ? base + rowptr : (unsigned long long)rowptr;
        uint64_t slot = rdq(rowaddr);
        uint64_t sec  = rdq(rowaddr + 8);
        unsigned long long slotva = ((slot < 0x100000000ULL) ? base + slot
                                                             : (unsigned long long)slot) - base;

        char grp[240];
        int gp = 0;
        unsigned long long p = rowaddr + 16;
        int ng = 0;
        for (int g = 0; g < 8; g++) {
            uint64_t graw = rdq(p);
            uint64_t gcnt = rdq(p + 8);
            /* group base is loader-relocated too: accept va or base+va */
            unsigned long long gaddr = (graw < 0x100000000ULL)
                                       ? base + graw : (unsigned long long)graw;
            unsigned long long gva = gaddr - base;
            if (gva < BSS_LO || gva >= BSS_HI || gcnt == 0 || gcnt > 0x40) break;
            gp += snprintf(grp + gp, sizeof grp - gp, " [g%d va=0x%08llX c=%llu:",
                           g, gva, (unsigned long long)gcnt);
            for (uint64_t i = 1; i <= gcnt && i <= 0x40; i++) {
                unsigned char v = 0xEE;
                if (rdbyte(base + gva + i, &v)) {
                    gp += snprintf(grp + gp, sizeof grp - gp, " !%llx",
                                   (unsigned long long)(gva + i));
                    continue;
                }
                gp += snprintf(grp + gp, sizeof grp - gp, " %llx=%02x",
                               (unsigned long long)(gva + i), v);
            }
            gp += snprintf(grp + gp, sizeof grp - gp, "]");
            if (gp > (int)sizeof grp - 40) break;
            p += 16 + ((gcnt + 1) / 2) * 16;
            ng++;
        }
        lg("o=0x%03X slot=0x%08llX sec=%llu groups=%d%s", o, slotva,
           (unsigned long long)sec, ng, grp);
    }

    fclose(mf);
    lg("=== read_cells v1 end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void cells_ctor(void) { cells_entry(); }
