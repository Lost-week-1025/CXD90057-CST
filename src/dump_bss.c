/* dump_bss.c -- READ-ONLY probe, self-labelling.
 *
 * Computes ord -> value slot from the static tables, then dumps
 *   (a) each item's payload  [slot, next_slot)
 *   (b) the raw .bss page 0x8D34000..0x8D35000
 *
 * Read-only. Static buffers <= 0x1000, total pread ~8 KB.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH   "/tmp/jiritsu/tmmc.jit"
#define ORD_ARRAY  0x47EEBC8ULL   /* {u64 value_row_ptr, u64 ord} */
#define ORD_LO     0x2A0ULL
#define ORD_HI     0x340ULL
#define BSS_LO     0x54F6DA8ULL
#define BSS_HI     0x14955BC0ULL
#define RAW_LO     0x8D34000ULL
#define RAW_LEN    0x1000
#define MAXPAY     0x20
#define PGBUF      0x1000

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

static uint64_t rdq(unsigned long long a)
{
    uint64_t v = 0;
    if (rd(&v, a, 8)) return 0;
    return v;
}

struct ent { int ord; unsigned long long slot; uint64_t second; };

int dumpbss_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0, 0, 0, 0}; fwrite(z4, 1, 4, g_out); fflush(g_out); }

    lg("=== dump_bss v1 start ===");
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no mem"); fclose(g_out); return 1; }
    g_fd = fileno(mf);

    /* ---- build ord -> slot ---- */
    static struct ent ents[256];
    int n = 0;
    unsigned long long arr = base + ORD_ARRAY;
    for (unsigned long long o = ORD_LO; o < ORD_HI && n < 256; o++) {
        unsigned long long rec = arr + o * 16;
        uint64_t row = rdq(rec);
        uint64_t tag = rdq(rec + 8);
        if (o < ORD_LO + 2)
            lg("dbg ord=0x%llx row=0x%llx tag=0x%llx (want tag=0x%llx)",
               o, (unsigned long long)row, (unsigned long long)tag, o);
        if (tag != o) continue;                       /* array index == ord */
        /* pointers are loader-relocated: accept both va and base+va */
        unsigned long long rowaddr = (row < 0x100000000ULL) ? base + row : (unsigned long long)row;
        uint64_t slot = rdq(rowaddr);
        uint64_t sec  = rdq(rowaddr + 8);
        unsigned long long slotaddr = (slot < 0x100000000ULL) ? base + slot : (unsigned long long)slot;
        unsigned long long slotva = slotaddr - base;
        if (slotva < BSS_LO || slotva >= BSS_HI) continue;
        ents[n].ord = (int)o;
        ents[n].slot = slotva;
        ents[n].second = sec;
        n++;
    }
    lg("resolved_ords=%d", n);

    /* sort by slot (insertion sort, n <= 256) */
    for (int i = 1; i < n; i++) {
        struct ent key = ents[i];
        int j = i - 1;
        while (j >= 0 && ents[j].slot > key.slot) { ents[j + 1] = ents[j]; j--; }
        ents[j + 1] = key;
    }

    lg("");
    lg("--- per-ord payload: [slot, next_slot) as u32, cap 0x%X ---", MAXPAY);
    for (int i = 0; i < n; i++) {
        unsigned long long next = (i + 1 < n) ? ents[i + 1].slot : ents[i].slot + MAXPAY;
        long long span = (long long)next - (long long)ents[i].slot;
        if (span <= 0) span = 4;
        int len = (int)(span > MAXPAY ? MAXPAY : span);
        unsigned char buf[MAXPAY];
        memset(buf, 0, sizeof buf);
        if (rd(buf, base + ents[i].slot, (size_t)len)) {
            lg("o=0x%03X slot=0x%llX !READFAIL", ents[i].ord,
               (unsigned long long)ents[i].slot);
            continue;
        }
        char hex[128];
        int hp = 0;
        for (int k = 0; k < len && hp < (int)sizeof hex - 4; k++)
            hp += sprintf(hex + hp, "%02x ", buf[k]);
        char u32s[160];
        int up = 0;
        for (int k = 0; k + 4 <= len && up < (int)sizeof u32s - 12; k += 4) {
            uint32_t w;
            memcpy(&w, buf + k, 4);
            up += sprintf(u32s + up, "%08x ", w);
        }
        lg("o=0x%03X slot=0x%llX sz=0x%02X sec=%llu | %-*s| %s",
           ents[i].ord, (unsigned long long)ents[i].slot, len,
           (unsigned long long)ents[i].second, up, u32s, hex);
    }

    /* ---- raw page dump ---- */
    lg("");
    lg("--- raw .bss 0x%llX .. 0x%llX ---", (unsigned long long)RAW_LO,
       (unsigned long long)(RAW_LO + RAW_LEN));
    static unsigned char pg[MAXPAY * 2];
    for (int off = 0; off < RAW_LEN; off += 0x40) {
        unsigned long long va = RAW_LO + (unsigned long long)off;
        if (rd(pg, base + va, 0x40)) { lg("  %08llX !READFAIL", va); continue; }
        char hex[0x40 * 3 + 2];
        char asc[0x42];
        int hp = 0;
        for (int k = 0; k < 0x40; k++) {
            hp += sprintf(hex + hp, "%02x ", pg[k]);
            asc[k] = (pg[k] >= 0x20 && pg[k] < 0x7f) ? (char)pg[k] : '.';
        }
        hex[hp] = 0;
        asc[0x40] = 0;
        lg("  %08llX %s|%s|", va, hex, asc);
    }

    fclose(mf);
    lg("=== dump_bss v1 end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void dumpbss_ctor(void) { dumpbss_entry(); }
