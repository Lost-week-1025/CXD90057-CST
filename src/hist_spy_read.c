/* hist_spy_read.c -- READ-ONLY: dump what hist_spy recorded, and interpret it.
 *
 * hist_spy left an island that records, on every draw:
 *      SPY[0x00] = x1  (the data pointer the draw itself uses)
 *      SPY[0x08] = x0  (the inner view_histogram_data object)
 *
 * This payload reads those two words and works out:
 *      - is the data pointer inside appFw, on the heap, or elsewhere
 *      - inner-0x660  would be the outer view_histogram (buf lives at +0x204)
 *      - so is the data pointer == outer+0x204 (its own buffer) or something else
 *      - and it prints the first 128 bytes *at the data pointer*, which is
 *        exactly what the draw reads, so this cannot fault
 *
 * No writes at all.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define PAGE     0x1000ULL

static FILE *g_out;
static void lg(const char *fmt, ...)
{
    char b[256];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (g_out) { fputs(b, g_out); fputc('\n', g_out); fflush(g_out); }
}

static const char *parse_hex(const char *p, unsigned long long *out)
{
    unsigned long long v = 0; int any = 0;
    for (;;) {
        char c = *p; int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = v * 16 + (unsigned)d; any = 1; p++;
    }
    if (!any) return 0;
    *out = v; return p;
}

static unsigned long long find_base(void)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        unsigned long long lo = 0;
        if (!parse_hex(line, &lo)) continue;
        if (!strstr(line, " 00000000 ")) { if (!base) base = lo; continue; }
        base = lo; break;
    }
    fclose(m); return base;
}

static int find_appfw_gap(unsigned long long *lo, unsigned long long *hi)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512]; int found = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        unsigned long long a = 0, b = 0;
        const char *p = parse_hex(line, &a);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &b);
        if (!p || *p != ' ') continue;
        p++;
        if (p[0] == '-' && p[1] == '-' && p[2] == '-') { *lo = a; *hi = b; found = 1; break; }
    }
    fclose(m);
    return found;
}

/* which mapping contains a? prints perms + label */
static void where(unsigned long long a, const char *label)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) { lg("  %-10s %#llx  (maps unreadable)", label, a); return; }
    char line[512];
    while (fgets(line, sizeof line, m)) {
        unsigned long long lo = 0, hi = 0;
        const char *p = parse_hex(line, &lo);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &hi);
        if (!p || *p != ' ') continue;
        if (!(a >= lo && a < hi)) continue;
        p++;
        char perms[5] = {0};
        for (int i = 0; i < 4 && p[i]; i++) perms[i] = p[i];
        const char *path = strchr(p, '/');
        lg("  %-10s %#llx  in [%#llx,%#llx) %s %s  (+%#llx)",
           label, a, lo, hi, perms, path ? path : "-", a - lo);
        fclose(m);
        return;
    }
    fclose(m);
    lg("  %-10s %#llx  *** NOT MAPPED ***", label, a);
}

/* Is [a, a+len) covered by a single readable mapping?  Without this the payload
 * segfaults: the widget is destroyed when USB comes up, so the recorded pointer
 * can point at memory that is already gone. */
static int range_readable(unsigned long long a, unsigned long long len)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512];
    int ok = 0;
    while (fgets(line, sizeof line, m)) {
        unsigned long long lo = 0, hi = 0;
        const char *p = parse_hex(line, &lo);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &hi);
        if (!p || *p != ' ') continue;
        p++;
        if (p[0] != 'r') continue;
        if (a >= lo && a + len <= hi) { ok = 1; break; }
    }
    fclose(m);
    return ok;
}

int spyread_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== hist_spy_read v1 (READ-ONLY) ===");
    unsigned long long base = find_base();
    lg("base=%#llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    unsigned long long gap_lo = 0, gap_hi = 0;
    if (!find_appfw_gap(&gap_lo, &gap_hi)) { lg("no gap -> spy was never installed"); fclose(g_out); return 1; }
    unsigned long long spy = gap_lo;
    lg("spy area va=%#llx", spy - base);

    unsigned long long ptr = 0, inner = 0;
    memcpy(&ptr, (const void *)spy, 8);
    memcpy(&inner, (const void *)(spy + 8), 8);

    lg("");
    if (!ptr && !inner) {
        lg("SPY EMPTY -- the draw function never ran since the spy was installed.");
        lg("  (did you open the histogram screen with USB unplugged?)");
        fclose(g_out);
        return 0;
    }
    lg("recorded data ptr  = %#llx   (rel %+#llx)", ptr, (long long)(ptr - base));
    lg("recorded inner obj = %#llx   (rel %+#llx)", inner, (long long)(inner - base));

    lg("");
    lg("--- interpretation ---");
    if (ptr) where(ptr, "data ptr");
    if (inner) {
        where(inner, "inner obj");
        unsigned long long outer = inner - 0x660ULL;
        lg("  outer view_histogram = %#llx  (rel %+#llx)", outer, (long long)(outer - base));
        lg("  its own buf at +0x204 = %#llx", outer + 0x204ULL);
        if (ptr == outer + 0x204ULL)
            lg("  ==> data ptr IS the widget's own buf (nothing external)");
        else if (ptr > outer && ptr < outer + 0x968ULL)
            lg("  ==> data ptr points INSIDE the widget, at +%#llx", ptr - outer);
        else
            lg("  ==> data ptr is OUTSIDE the widget -> external source (engine buffer?)");
    }

    /* what the draw actually reads: 64 bars x 4 bytes = 256 B */
    if (ptr) {
        lg("");
        if (!range_readable(ptr, 256)) {
            lg("--- the 256 bytes at that pointer are NOT readable now ---");
            lg("    (expected: the widget is destroyed while USB is up,");
            lg("     so the recorded pointer names memory that is already gone)");
            lg("    the pointer value itself is still the answer we needed.");
        } else {
            lg("--- the 256 bytes the draw reads at that pointer ---");
            const unsigned short *d = (const unsigned short *)ptr;
            unsigned sum = 0;
            int nz = 0;
            for (int i = 0; i < 128; i++) {
                if (d[i]) nz++;
                sum += d[i];
            }
            lg("  nonzero u16 = %d / 128, sum = %u", nz, sum);
            for (int i = 0; i < 64; i += 8) {
                char line[128] = {0}; int hn = 0;
                for (int k = 0; k < 8 && i + k < 64; k++)
                    hn += snprintf(line + hn, sizeof line - hn, "%5u/%5u ",
                                   (unsigned)d[(i + k) * 2], (unsigned)d[(i + k) * 2 + 1]);
                lg("  bar[%2d..%2d] A/B: %s", i, i + 7, line);
            }
        }
    }
    lg("");
    lg("=== end (nothing written) ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void spyread_ctor(void) { spyread_entry(); }
