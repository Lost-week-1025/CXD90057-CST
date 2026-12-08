/* dump_vp.c -- READ-ONLY probe.
 *
 * Purpose (docs/30 section 5): dump the value-slot neighbourhood for the
 * descriptor rows of PID 707 / 718 / 719 / 720 / 721 / 722, plus the whole
 * descriptor row map, so the host can locate
 *     - item state byte
 *     - capability columns (product-class, 10 per node)
 *     - availability bytes
 *
 * Hard constraints from the handoff (violating them drops the camera off MSC):
 *   - static buffers <= 64 KB
 *   - no large pread (<= 1 MB total here, in 0x1000 chunks)
 *   - only read: fopen/pread on /proc/self/mem
 *   - output /tmp/jiritsu/tmmc.jit, first 4 bytes zero, fflush per line
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH    "/tmp/jiritsu/tmmc.jit"
#define DESC_ANCHOR 0x48ABAC8ULL   /* ELF va of the PID 719 descriptor row */
#define ANCHOR_PID  719
#define ROW_BYTES   16
#define SCAN_LO_PID 1
#define SCAN_HI_PID 1200
#define WIN         0x400          /* +/- 0x200 around a value slot */
#define CHUNK       0x40
#define PGBUF       0x1000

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

static int rd(void *dst, unsigned long long addr, size_t n)
{
    if (g_fd < 0) return -1;
    ssize_t r = pread(g_fd, dst, n, (off_t)addr);
    return (r == (ssize_t)n) ? 0 : -1;
}

static uint64_t rdq(unsigned long long addr)
{
    uint64_t v = 0;
    if (rd(&v, addr, 8)) return 0;
    return v;
}

static int heap_ok(uint64_t p)
{
    return p >= 0x100000000ULL && p <= 0x8000000000ULL;
}

/* hex + ascii dump of [addr, addr+len), 0x40 bytes per line */
static void hexwin(unsigned long long addr, int len)
{
    static unsigned char buf[CHUNK];
    for (int off = 0; off < len; off += CHUNK) {
        unsigned long long a = addr + (unsigned long long)off;
        if (rd(buf, a, CHUNK)) { lg("  %016llx  !READFAIL", a); continue; }
        char hex[CHUNK * 3 + 2];
        char asc[CHUNK + 2];
        int hp = 0;
        for (int i = 0; i < CHUNK; i++) {
            hp += sprintf(hex + hp, "%02x ", buf[i]);
            asc[i] = (buf[i] >= 0x20 && buf[i] < 0x7f) ? (char)buf[i] : '.';
        }
        hex[hp] = 0;
        asc[CHUNK] = 0;
        lg("  %016llx  %s|%s|", a, hex, asc);
    }
}

/* u32 array view, 8 words per line */
static void u32view(unsigned long long addr, int len)
{
    static uint32_t w[8];
    for (int off = 0; off < len; off += 32) {
        unsigned long long a = addr + (unsigned long long)off;
        if (rd(w, a, 32)) { lg("  %016llx  !READFAIL", a); continue; }
        lg("  %016llx  %08x %08x %08x %08x %08x %08x %08x %08x",
           a, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
    }
}

int dumpvp_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0, 0, 0, 0}; fwrite(z4, 1, 4, g_out); fflush(g_out); }

    lg("=== dump_vp v1 start ===");

    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no /proc/self/mem"); fclose(g_out); return 1; }
    g_fd = fileno(mf);

    unsigned long long anchor = base + DESC_ANCHOR;
    lg("anchor=0x%llx (pid %d row)", anchor, ANCHOR_PID);

    /* ---------- PART A: neighbouring descriptor rows ---------- */
    lg("");
    lg("--- A: descriptor rows pid 700..724 ---");
    for (int pid = 700; pid <= 724; pid++) {
        unsigned long long row = anchor + (unsigned long long)((long long)pid - ANCHOR_PID) * ROW_BYTES;
        uint64_t q0 = rdq(row), q1 = rdq(row + 8);
        lg("A pid=%4d row=0x%016llx q0=0x%016llx q1=0x%016llx", pid, row,
           (unsigned long long)q0, (unsigned long long)q1);
    }

    /* ---------- PART B: whole-table map, filtered to 719's pool ---------- */
    lg("");
    lg("--- B: rows whose q0 sits within +/-0x10000 of pid719's q0 ---");
    static unsigned char pg[PGBUF];
    uint64_t ref_q0 = rdq(anchor);
    lg("B ref_q0(pid719)=0x%llx", (unsigned long long)ref_q0);
    long long tab_lo = (long long)anchor + (long long)((SCAN_LO_PID - ANCHOR_PID) * ROW_BYTES);
    long long tab_hi = (long long)anchor + (long long)((SCAN_HI_PID - ANCHOR_PID + 1) * ROW_BYTES);
    int nz = 0, near = 0;
    for (long long a = tab_lo; a < tab_hi; a += PGBUF) {
        long long end = a + PGBUF;
        if (end > tab_hi) end = tab_hi;
        int len = (int)(end - a);
        if (rd(pg, (unsigned long long)a, (size_t)len)) { lg("B !READFAIL 0x%llx", (unsigned long long)a); continue; }
        for (int i = 0; i + ROW_BYTES <= len; i += ROW_BYTES) {
            uint64_t q0, q1;
            memcpy(&q0, pg + i, 8);
            memcpy(&q1, pg + i + 8, 8);
            if (!q0) continue;
            nz++;
            if (!heap_ok(q0)) continue;
            long long d = (long long)q0 - (long long)ref_q0;
            if (d < 0) d = -d;
            if (d <= 0x10000) {
                int pid = (int)(((a + i) - (long long)anchor) / ROW_BYTES) + ANCHOR_PID;
                lg("B pid=%4d q0=0x%llx q1=0x%llx dq0=%+lld",
                   pid, (unsigned long long)q0, (unsigned long long)q1,
                   (long long)((long long)q0 - (long long)ref_q0));
                near++;
            }
        }
    }
    lg("B nonzero_rows=%d near=%d", nz, near);

    /* ---------- PART C: value-slot windows ---------- */
    lg("");
    lg("--- C: +/-0x200 around each value slot ---");
    static const int tgt[] = { 707, 718, 719, 720, 721, 722 };
    for (unsigned k = 0; k < sizeof tgt / sizeof tgt[0]; k++) {
        int pid = tgt[k];
        unsigned long long row = anchor + (unsigned long long)((long long)pid - ANCHOR_PID) * ROW_BYTES;
        uint64_t q0 = rdq(row);
        uint64_t q1 = rdq(row + 8);
        lg("");
        lg("C pid=%d q0=0x%llx q1=0x%llx", pid, (unsigned long long)q0, (unsigned long long)q1);
        if (!heap_ok(q0)) { lg("C pid=%d q0 not heap, skip", pid); continue; }
        hexwin((unsigned long long)q0 - WIN / 2, WIN);
    }

    /* ---------- PART D: u32 view of 719 slot ---------- */
    lg("");
    lg("--- D: u32 view 719 slot -0x40..+0x140 ---");
    {
        uint64_t q0 = rdq(anchor);
        if (heap_ok(q0)) u32view((unsigned long long)q0 - 0x40, 0x180);
    }

    /* ---------- PART E: descriptor table itself, 16B rows ---------- */
    lg("");
    lg("--- E: descriptor table anchor-0x400 .. anchor+0x400 ---");
    {
        long long lo = (long long)anchor - 0x400;
        int len = 0x800;
        static unsigned char tb[PGBUF];
        for (int off = 0; off < len; off += PGBUF) {
            int n = (len - off) < PGBUF ? (len - off) : PGBUF;
            if (rd(tb, (unsigned long long)(lo + off), (size_t)n)) { lg("E !READFAIL"); continue; }
            for (int i = 0; i + 16 <= n; i += 16) {
                uint64_t q0, q1;
                memcpy(&q0, tb + i, 8);
                memcpy(&q1, tb + i + 8, 8);
                long long rowaddr = (long long)anchor + (long long)(off + i);
                long long rel = (rowaddr - (long long)anchor) / 16;
                if (!q0 && !q1) continue;
                lg("E rel=%+4lld addr=0x%llx q0=0x%llx q1=0x%llx  pid=%lld",
                   rel, (unsigned long long)rowaddr,
                   (unsigned long long)q0, (unsigned long long)q1,
                   (long long)ANCHOR_PID + rel);
            }
        }
    }

    fclose(mf);
    lg("=== dump_vp v1 end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void dumpvp_ctor(void) { dumpvp_entry(); }
