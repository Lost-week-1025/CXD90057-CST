/* hist_rgb.c -- FIRST STEP of the histogram RGB experiment.
 *
 * Runs inside the appFw process, so it touches memory directly (no pwrite /
 * /proc/self/mem at all -- keeps the import list inside RULESET P3).
 *
 *   1. guard   : verify the draw prologue at 0x1971584 is stock code
 *   2. carve   : find two all-zero pages in appFw's rw segment
 *                page A = fake histogram (64 bars, rising ramp)
 *                page B = code island
 *   3. build   : make page B executable, page A read-only
 *   4. hook    : replace ONE instruction at 0x1971584 with B -> island
 *   5. verify  : read back, print rollback value
 *
 * The island (runs every draw):
 *        movz/movk x9, <page A>
 *        str  x9, [x0, #0x208]     ; point the widget at our data
 *        ldr  x1, [x0, #0x208]     ; original first instruction
 *        b    0x1971588
 *
 * Bars turning into a clean rising ramp == the whole chain works.
 * Power cycle undoes everything.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>
#include <sys/mman.h>

#define OUT_PATH   "/tmp/jiritsu/tmmc.jit"
#define PAGE       0x1000ULL

#define DRAW_VA    0x1971584ULL
#define DRAW_CONT  0x1971588ULL
#define EXPECT_W0  0xF9410401u

#define RW_LO      0x4F1F000ULL
#define RW_HI      0x54F7000ULL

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

static unsigned ldw(unsigned long long a) { unsigned v; memcpy(&v, (const void *)a, 4); return v; }
static void stw(unsigned long long a, unsigned v) { memcpy((void *)a, &v, 4); }

/* Locate the PROT_NONE gap inside appFw's mapping (measured 0x4489000..0x4499000,
 * 64 KiB).  The rw data segment turned out to have no all-zero page at all, and
 * this gap is a linker hole that nothing can currently touch -- ideal for an
 * island, and only ~43 MiB from the hook (well inside B's +/-128 MiB). */
static int find_appfw_gap(unsigned long long base, unsigned long long *lo, unsigned long long *hi)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        unsigned long long a = 0, b = 0;
        const char *p = parse_hex(line, &a);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &b);
        if (!p || *p != ' ') continue;
        p++;
        if (p[0] == '-' && p[1] == '-' && p[2] == '-') {     /* ---p */
            *lo = a; *hi = b; found = 1; break;
        }
    }
    fclose(m);
    (void)base;
    return found;
}

int hist_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== hist_rgb v1 (island + pointer redirect) ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    /* ---- 1. guard ---- */
    unsigned hook = ldw(base + DRAW_VA);
    lg("");
    lg("guard: word@%#llx = %#010x (expect %#010x) -> %s",
       DRAW_VA, hook, EXPECT_W0, hook == EXPECT_W0 ? "OK" : "MISMATCH");
    if (hook != EXPECT_W0) { lg("ABORT: already patched / different build. NO WRITE."); fclose(g_out); return 1; }

    /* ---- 2. carve two pages out of the PROT_NONE gap ---- */
    unsigned long long gap_lo = 0, gap_hi = 0;
    if (!find_appfw_gap(base, &gap_lo, &gap_hi)) {
        lg("ABORT: no PROT_NONE gap found in appFw mapping"); fclose(g_out); return 1;
    }
    lg("");
    lg("gap = [%#llx, %#llx)  size=%#llx",
       gap_lo - base, gap_hi - base, gap_hi - gap_lo);
    if (gap_hi - gap_lo < 2 * PAGE) {
        lg("ABORT: gap too small"); fclose(g_out); return 1;
    }
    unsigned long long data_page = gap_lo;
    unsigned long long isle_page = gap_lo + PAGE;
    /* needs write access first: the gap is PROT_NONE today */
    if (mprotect((void *)data_page, PAGE, PROT_READ | PROT_WRITE) != 0) {
        lg("mprotect(data,RW) FAILED errno=%d", errno); fclose(g_out); return 1;
    }
    if (mprotect((void *)isle_page, PAGE, PROT_READ | PROT_WRITE) != 0) {
        lg("mprotect(island,RW) FAILED errno=%d", errno);
        (void)mprotect((void *)data_page, PAGE, PROT_NONE); fclose(g_out); return 1;
    }
    lg("data page   va=%#llx", data_page - base);
    lg("island page va=%#llx", isle_page - base);

    unsigned long long hookaddr = base + DRAW_VA;
    long long dist = (long long)(isle_page - hookaddr);
    lg("island->hook distance = %+lld (%s)", dist,
       (dist > -(128LL << 20) && dist < (128LL << 20)) ? "ok" : "OUT OF RANGE");
    if (!(dist > -(128LL << 20) && dist < (128LL << 20))) { lg("ABORT: B out of range"); fclose(g_out); return 1; }

    /* ---- 3. fake histogram: rising ramp ---- */
    {
        unsigned short *d = (unsigned short *)data_page;
        for (int i = 0; i < 128; i++) d[i] = 0;
        for (int i = 0; i < 64; i++) d[i * 2] = (unsigned short)(i * 100);   /* bar height source */
    }
    __builtin___clear_cache((char *)data_page, (char *)data_page + PAGE);

    /* ---- 4. island ---- */
    unsigned w[8]; int nw = 0;
    unsigned long long p = data_page;
    w[nw++] = 0xD2800000u | (unsigned)((p & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF2800000u | (1u << 21) | (unsigned)(((p >> 16) & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF2800000u | (2u << 21) | (unsigned)(((p >> 32) & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF2800000u | (3u << 21) | (unsigned)(((p >> 48) & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF9000000u | (0x41u << 10) | 9;          /* str x9,[x0,#0x208] */
    w[nw++] = EXPECT_W0;                                 /* ldr x1,[x0,#0x208] */
    {
        long long off = (long long)(base + DRAW_CONT) - (long long)(isle_page + 6 * 4);
        w[nw++] = 0x14000000u | (unsigned)(((off / 4) & 0x03FFFFFF));
    }
    for (int i = 0; i < nw; i++) stw(isle_page + (unsigned long long)i * 4, w[i]);
    __builtin___clear_cache((char *)isle_page, (char *)isle_page + (unsigned long long)nw * 4);

    char hex[160] = {0}; int hn = 0;
    for (int i = 0; i < nw; i++) hn += snprintf(hex + hn, sizeof hex - hn, "%08x ", w[i]);
    lg("");
    lg("island (%d words) @%#llx: %s", nw, isle_page - base, hex);

    /* ---- 5. permissions ---- */
    if (mprotect((void *)data_page, PAGE, PROT_READ) != 0)
        lg("mprotect(data,R) failed errno=%d", errno);
    if (mprotect((void *)isle_page, PAGE, PROT_READ | PROT_EXEC) != 0) {
        lg("mprotect(island,RX) FAILED errno=%d -> abort before hook", errno);
        fclose(g_out); return 1;
    }

    /* ---- 6. hook ---- */
    unsigned long long hp = hookaddr & ~(PAGE - 1);
    if (mprotect((void *)hp, PAGE, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        lg("mprotect(hook,RWX) FAILED errno=%d", errno); fclose(g_out); return 1;
    }
    unsigned bword = 0x14000000u | (unsigned)((((long long)(isle_page - hookaddr)) / 4) & 0x03FFFFFF);
    stw(hookaddr, bword);
    __builtin___clear_cache((char *)hookaddr, (char *)hookaddr + 4);
    (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC);

    unsigned rb = ldw(hookaddr);
    lg("");
    lg("HOOK  va=%#llx  wrote=%#010x  readback=%#010x  %s",
       DRAW_VA, bword, rb, rb == bword ? "OK" : "FAIL");
    lg("ROLLBACK: word@%#llx = %#010x", DRAW_VA, EXPECT_W0);
    lg("");
    lg("NEXT: unplug USB, open the histogram screen -> bars should become a ramp.");
    lg("=== end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void hist_ctor(void) { hist_entry(); }
