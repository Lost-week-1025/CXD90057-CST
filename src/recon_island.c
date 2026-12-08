/* recon_island.c -- READ-ONLY: where can a code island live, and what is at the
 * hook site?
 *
 * Answers three questions (docs/57 section 6):
 *   1. Is the CineEI island area (base + 0x4488EF0) mapped, and with what perms?
 *   2. Where does the .bss mapping end (usable room for an island)?
 *   3. What are the first 4 instructions at view_histogram's ctor (0x1971698)?
 *
 * Extra (free): the draw site 0x1971584, the frame-update site 0x1971A30, and the
 * runtime address of the widget allocator slot, so the island design can be
 * finalised without another round trip.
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

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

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

struct region { unsigned long long lo, hi; char perms[5]; char path[64]; };

/* Streaming lookup: never stores the whole map table, so no entry cap. */
static int find_region(unsigned long long a, struct region *out)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof line, m)) {
        unsigned long long lo = 0, hi = 0;
        const char *p = parse_hex(line, &lo);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &hi);
        if (!p || *p != ' ') continue;
        if (!(a >= lo && a < hi)) continue;
        p++;
        out->lo = lo; out->hi = hi;
        for (int i = 0; i < 4 && p[i]; i++) out->perms[i] = p[i];
        out->perms[4] = 0;
        { const char *path = strchr(p, '/');
          if (path) { strncpy(out->path, path, sizeof out->path - 1); out->path[sizeof out->path - 1] = 0; }
          else out->path[0] = 0; }
        found = 1;
        break;
    }
    fclose(m);
    return found;
}

static unsigned long long find_appfw_base(void)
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

static int count_maps(void)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512]; int n = 0;
    while (fgets(line, sizeof line, m)) n++;
    fclose(m); return n;
}

static void show_region(unsigned long long a, const char *label, unsigned long long base)
{
    struct region r;
    if (find_region(a, &r)) {
        lg("  %-14s va=%#llx  in [%#llx,%#llx) perms=%s  %s  (+%#llx into region)",
           label, a - base, r.lo, r.hi, r.perms, r.path[0] ? r.path : "-", a - r.lo);
    } else {
        lg("  %-14s va=%#llx  *** NOT MAPPED ***", label, a - base);
    }
}

static void hexdump(int fd, unsigned long long base, unsigned long long va, int n, const char *what)
{
    unsigned char buf[64];
    if (n > 64) n = 64;
    unsigned long long a = base + va;
    ssize_t got = pread(fd, buf, n, (off_t)a);
    lg("");
    lg("--- %s  va=%#llx  (runtime %#llx) ---", what, va, a);
    if (got != n) { lg("  pread short: %d errno=%d", (int)got, errno); return; }
    for (int i = 0; i < n; i += 16) {
        char hex[64] = {0}, asc[20] = {0};
        int hn = 0;
        for (int k = 0; k < 16; k++) {
            hn += snprintf(hex + hn, sizeof hex - hn, "%02x ", buf[i + k]);
            asc[k] = (buf[i + k] >= 32 && buf[i + k] < 127) ? (char)buf[i + k] : '.';
        }
        asc[16] = 0;
        lg("  +%02x: %s %s", i, hex, asc);
    }
    /* word view, little endian, to spot a B / BL quickly */
    for (int i = 0; i < n; i += 4) {
        unsigned w = (unsigned)buf[i] | ((unsigned)buf[i+1] << 8) |
                     ((unsigned)buf[i+2] << 16) | ((unsigned)buf[i+3] << 24);
        unsigned op = w >> 26;
        const char *kind = "?";
        if (op == 0x05) kind = "B";
        else if (op == 0x25) kind = "BL";
        lg("    w%d @+%02x = %#010x  %s", i / 4, i, w, kind);
    }
}

int island_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== recon_island v1 (READ-ONLY) ===");
    lg("total maps lines = %d", count_maps());

    unsigned long long base = find_appfw_base();
    lg("appFw base = %#llx", base);
    if (!base) { lg("no appFw mapping"); fclose(g_out); return 1; }

    /* appFw mapping table: stream once, print the regions that matter */
    lg("");
    lg("=== appFw mappings (streamed) ===");
    {
        FILE *m = fopen("/proc/self/maps", "r");
        char line[512]; int shown = 0;
        unsigned long long losest = ~0ULL, hiest = 0;
        while (m && fgets(line, sizeof line, m)) {
            if (!strstr(line, "appFw")) continue;
            unsigned long long lo = 0, hi = 0;
            const char *p = parse_hex(line, &lo);
            if (!p || *p != '-') continue;
            p = parse_hex(p + 1, &hi);
            if (!p || *p != ' ') continue;
            p++;
            char perms[5] = {0};
            for (int i = 0; i < 4 && p[i]; i++) perms[i] = p[i];
            if (lo < losest) losest = lo;
            if (hi > hiest) hiest = hi;
            lg("  rel=[%#010llx,%#010llx) %s size=%#llx",
               lo - base, hi - base, perms, hi - lo);
            if (++shown > 40) { lg("  ... truncated"); break; }
        }
        if (m) fclose(m);
        if (losest != ~0ULL)
            lg("  span rel = [%#llx, %#llx)  total %#llx",
               losest - base, hiest - base, hiest - losest);
    }

    lg("");
    lg("=== island candidate sites ===");
    show_region(base + 0x4488EF0ULL, "EI island area", base);   /* CineEI's island base */
    show_region(base + 0x4488EEDULL, "p_filesz end", base);
    show_region(base + 0x449A430ULL, ".data.rel.ro", base);
    show_region(base + 0x54F6DA8ULL, ".bss start", base);
    show_region(base + 0x5580000ULL, ".bss + 8MB?", base);

    int fd = open("/proc/self/mem", O_RDONLY);
    if (fd < 0) { lg("open /proc/self/mem failed errno=%d", errno); fclose(g_out); return 1; }

    hexdump(fd, base, 0x1971698ULL, 32, "view_histogram ctor (hook site)");
    hexdump(fd, base, 0x1971584ULL, 32, "draw (reads +0x204)");
    hexdump(fd, base, 0x1971A30ULL, 16, "frame update (vtable slot 42)");

    close(fd);
    lg("");
    lg("=== end (nothing written) ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void island_ctor(void) { island_entry(); }
