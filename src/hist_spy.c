/* hist_spy.c -- replace the ramp island with a BEHAVIOUR-PRESERVING spy.
 *
 * The ramp experiment proved the chain works. Before touching real channel data
 * we need one fact: what does the draw function's data pointer actually point
 * at, and where does the widget live?
 *
 * The spy island records, on every draw:
 *      SPY[0x00] = x1  (the data pointer, exactly the one the draw itself reads)
 *      SPY[0x08] = x0  (the inner view_histogram_data object)
 * and then continues the original code path unchanged.  It never alters a
 * register the draw uses and never reads beyond what the draw reads, so it
 * cannot change behaviour or fault.
 *
 * Later, with USB reconnected, hist_spy_read.so dumps those values and restores
 * the stock instruction.  RAM only; power cycle clears it.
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
#define RAMP_HOOK  0x14AC629Fu          /* B installed by hist_rgb v1 (island page) */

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

static unsigned ldw(unsigned long long a) { unsigned v; memcpy(&v, (const void *)a, 4); return v; }
static void stw(unsigned long long a, unsigned v) { memcpy((void *)a, &v, 4); }

int spy_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== hist_spy v1 ===");
    unsigned long long base = find_base();
    lg("base=%#llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    unsigned long long hookaddr = base + DRAW_VA;
    unsigned cur = ldw(hookaddr);
    lg("current word@%#llx = %#010x %s", DRAW_VA, cur,
       cur == EXPECT_W0 ? "(stock)" : (cur == RAMP_HOOK ? "(ramp hook from v1)" : "(unknown)"));

    unsigned long long hp = hookaddr & ~(PAGE - 1);
    if (mprotect((void *)hp, PAGE, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        lg("mprotect(hook) FAILED errno=%d", errno); fclose(g_out); return 1;
    }
    /* 1) always restore stock first: makes this idempotent whatever v1 left */
    stw(hookaddr, EXPECT_W0);
    __builtin___clear_cache((char *)hookaddr, (char *)hookaddr + 4);
    lg("restored stock at hook (idempotent)");

    /* 2) locate the gap and (re)claim two pages */
    unsigned long long gap_lo = 0, gap_hi = 0;
    if (!find_appfw_gap(&gap_lo, &gap_hi) || gap_hi - gap_lo < 2 * PAGE) {
        lg("ABORT: gap not found"); (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC);
        fclose(g_out); return 1;
    }
    unsigned long long spy = gap_lo;
    unsigned long long isle = gap_lo + PAGE;
    if (mprotect((void *)spy, PAGE, PROT_READ | PROT_WRITE) != 0) {
        lg("mprotect(spy,RW) FAILED errno=%d", errno); (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC);
        fclose(g_out); return 1;
    }
    if (mprotect((void *)isle, PAGE, PROT_READ | PROT_WRITE) != 0) {
        lg("mprotect(island,RW) FAILED errno=%d", errno); (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC);
        fclose(g_out); return 1;
    }
    lg("spy area va=%#llx   island va=%#llx", spy - base, isle - base);

    /* 3) clear the spy area */
    memset((void *)spy, 0, PAGE);

    /* 4) island: record x1 (data ptr) and x0 (inner object), then continue */
    unsigned w[16]; int nw = 0;
    unsigned long long p = spy;
    w[nw++] = 0xD2800000u | (unsigned)((p & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF2800000u | (1u << 21) | (unsigned)(((p >> 16) & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF2800000u | (2u << 21) | (unsigned)(((p >> 32) & 0xFFFF) << 5) | 9;
    w[nw++] = 0xF2800000u | (3u << 21) | (unsigned)(((p >> 48) & 0xFFFF) << 5) | 9;
    w[nw++] = EXPECT_W0;                                        /* ldr x1,[x0,#0x208] */
    w[nw++] = 0xF9000121u;                                      /* str x1,[x9]        */
    w[nw++] = 0xF9000520u;                                      /* str x0,[x9,#8]     */
    {
        long long off = (long long)(base + DRAW_CONT) - (long long)(isle + (unsigned long long)nw * 4);
        w[nw++] = 0x14000000u | (unsigned)(((off / 4) & 0x03FFFFFF));
    }
    for (int i = 0; i < nw; i++) stw(isle + (unsigned long long)i * 4, w[i]);
    __builtin___clear_cache((char *)isle, (char *)isle + (unsigned long long)nw * 4);

    char hex[200] = {0}; int hn = 0;
    for (int i = 0; i < nw; i++) hn += snprintf(hex + hn, sizeof hex - hn, "%08x ", w[i]);
    lg("island (%d words): %s", nw, hex);

    if (mprotect((void *)isle, PAGE, PROT_READ | PROT_EXEC) != 0) {
        lg("mprotect(island,RX) FAILED errno=%d", errno);
        (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC); fclose(g_out); return 1;
    }

    /* 5) install the hook */
    unsigned bword = 0x14000000u | (unsigned)((((long long)(isle - hookaddr)) / 4) & 0x03FFFFFF);
    stw(hookaddr, bword);
    __builtin___clear_cache((char *)hookaddr, (char *)hookaddr + 4);
    (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC);
    unsigned rb = ldw(hookaddr);
    lg("");
    lg("HOOK va=%#llx wrote=%#010x readback=%#010x %s",
       DRAW_VA, bword, rb, rb == bword ? "OK" : "FAIL");
    lg("SPY  va=%#llx  (will hold: +0 = data ptr, +8 = inner object)", spy - base);
    lg("");
    lg("NEXT: unplug USB -> open the histogram for a few seconds -> plug USB back");
    lg("      then send hist_spy_read.so to dump the recorded values.");
    lg("=== end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void spy_ctor(void) { spy_entry(); }
