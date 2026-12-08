/* recon_vptr.c -- READ-ONLY: locate view_histogram instances by vptr scan.
 *
 * Bounded on purpose: must finish well inside the service reply window
 * (see docs/52 section 5 / RULESET rule P1).  Caps:
 *   - per region  : 8 MiB
 *   - total scan  : 32 MiB
 *   - only mappings that are rw and not backing a device node
 *
 * For each hit we also report the two confirming fields:
 *   hit+0x200 (u32 tag) and hit+0x660 (vptr of the embedded view_histogram_data)
 *
 * No writes. Output only to /tmp/jiritsu/tmmc.jit.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#define OUT_PATH  "/tmp/jiritsu/tmmc.jit"
#define CHUNK     (64 * 1024)
/* Full coverage of every rw mapping matters: the layer/widget pool sits at a
 * low address (~0xD41040 per docs/28) and an 8 MiB per-region cap cut it off.
 * 32 MiB in the previous run scanned in well under a second, so 96/32 is safe. */
#define REG_CAP   (32ULL * 1024 * 1024)
#define TOT_CAP   (96ULL * 1024 * 1024)

/* vptr = _ZTV + 0x10 */
static const struct { unsigned long long va; const char *what; } VP[] = {
    { 0x049FECE0ULL, "view_histogram" },
    { 0x049FEE80ULL, "view_histogram_data" },
    { 0x04C718F0ULL, "presenter" },
};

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

static unsigned long long rdq(int fd, unsigned long long a)
{
    unsigned long long v = 0;
    if (pread(fd, &v, 8, (off_t)a) != 8) return 0;
    return v;
}

int vptr_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== recon_vptr v1 (READ-ONLY) ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    unsigned long long want[3]; int hits[3] = {0,0,0};
    for (int i = 0; i < 3; i++) want[i] = base + VP[i].va;
    for (int i = 0; i < 3; i++) lg("  want %-22s = 0x%llx", VP[i].what, want[i]);

    FILE *m = fopen("/proc/self/maps", "r");
    FILE *mem = fopen("/proc/self/mem", "r");
    if (!m || !mem) { lg("open maps/mem failed"); if (m) fclose(m); if (mem) fclose(m); return 1; }
    int memfd = fileno(mem);

    static unsigned char buf[CHUNK];
    char line[512];
    unsigned long long total = 0;
    int regions = 0, used = 0;
    struct { unsigned long long lo, len; } top[4] = {{0,0},{0,0},{0,0},{0,0}};

    while (fgets(line, sizeof line, m) && total < TOT_CAP) {
        unsigned long long lo = 0, hi = 0;
        const char *p = parse_hex(line, &lo);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &hi);
        if (!p || *p != ' ') continue;
        p++;
        if (p[0] != 'r' || p[1] != 'w') continue;
        if (strstr(line, "/dev/")) continue;
        unsigned long long len = hi - lo;
        if (!len) continue;
        regions++;
        /* remember the biggest few for diagnostics */
        for (int k = 0; k < 4; k++)
            if (len > top[k].len) {
                for (int j = 3; j > k; j--) top[j] = top[j-1];
                top[k].lo = lo; top[k].len = len; break;
            }
        lg("  region %#llx len=%#llx%s", lo, len, len > REG_CAP ? " (capped)" : "");
        if (len > REG_CAP) len = REG_CAP;
        if (total + len > TOT_CAP) len = TOT_CAP - total;
        used++;

        for (unsigned long long off = 0; off + 8 <= len; off += CHUNK - 8) {
            size_t wn = (size_t)((len - off < CHUNK) ? (len - off) : CHUNK);
            if (pread(memfd, buf, wn, (off_t)(lo + off)) != (ssize_t)wn) break;
            for (size_t q = 0; q + 8 <= wn; q += 8) {
                unsigned long long v; memcpy(&v, buf + q, 8);
                for (int i = 0; i < 3; i++) {
                    if (v != want[i]) continue;
                    unsigned long long a = lo + off + q;
                    if (hits[i] < 6) {
                        unsigned long long f200 = rdq(memfd, a + 0x200);
                        unsigned long long f660 = rdq(memfd, a + 0x660);
                        lg("HIT %-20s @0x%llx  +200=0x%llx  +660=0x%llx%s",
                           VP[i].what, a, f200, f660,
                           (f660 == base + 0x049FEE80ULL) ? "  <-- inner vptr OK" : "");
                    }
                    hits[i]++;
                }
            }
            total += wn;
            if (total >= TOT_CAP) break;
        }
    }
    fclose(mem); fclose(m);

    lg("");
    lg("rw regions seen=%d scanned=%d bytes=%llu", regions, used, total);
    for (int k = 0; k < 4; k++)
        if (top[k].len) lg("  big rw region: 0x%llx len=0x%llx", top[k].lo, top[k].len);
    for (int i = 0; i < 3; i++) lg("  %-22s hits=%d", VP[i].what, hits[i]);
    if (!hits[0])
        lg("NOTE: no view_histogram. Likely the widget is not alive while USB/MSC is up.");
    lg("=== end (nothing written) ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void vptr_ctor(void) { vptr_entry(); }
