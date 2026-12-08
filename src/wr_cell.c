/* wr_cell.c -- RUNTIME RAM write, single byte, guarded + reverified.
 *
 * Target: .bss cell of PID 719 (px shift multi shooting), va 0x8D38255.
 * Default build: write 1 (experiment).  -DRESTORE build: write back 0.
 *
 * Safety rules:
 *   - only /proc/self/mem, only a .bss (RW) byte
 *   - refuse to write unless the old value equals EXPECT_OLD
 *   - log old value, written value, read-back value
 *   - no mprotect / no pwrite / no system; stdio only
 *   - RAM only: a power cycle restores everything
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH   "/tmp/jiritsu/tmmc.jit"
#define TARGET_VA  0x8D38255ULL     /* PID 719 availability/capability cell */
#define BSS_LO     0x54F6DA8ULL
#define BSS_HI     0x14955BC0ULL

#ifdef RESTORE
#define NEWVAL     0x00
#define MODE       "RESTORE"
#else
#define NEWVAL     0x01
#define MODE       "EXPERIMENT"
#endif
#define EXPECT_OLD 0x00

static FILE *g_out = NULL;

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

/* read one byte at an absolute runtime address */
static int peek(unsigned long long abs, unsigned char *out)
{
    FILE *f = fopen("/proc/self/mem", "rb");
    if (!f) return -1;
    int rc = -1;
    if (fseek(f, (long)abs, SEEK_SET) == 0) {
        if (fread(out, 1, 1, f) == 1) rc = 0;
    }
    fclose(f);
    return rc;
}

int wrcell_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== wr_cell [%s] start ===", MODE);
    unsigned long long base = find_base();
    lg("base=0x%llx", base);
    if (!base) { lg("no base, abort"); fclose(g_out); return 1; }

    if (TARGET_VA < BSS_LO || TARGET_VA >= BSS_HI) {
        lg("target not in .bss, abort");
        fclose(g_out);
        return 1;
    }
    unsigned long long abs = base + TARGET_VA;
    lg("target va=0x%llx abs=0x%llx", (unsigned long long)TARGET_VA,
       (unsigned long long)abs);

    /* context: 719 slot pair + 721 cells, before */
    unsigned char b;
    if (peek(base + 0x8D343C4ULL, &b) == 0) lg("before: 719 slot+0 = %02x", b);
    if (peek(base + 0x8D343C8ULL, &b) == 0) lg("before: 719 slot+4 = %02x", b);
    if (peek(base + 0x8D921B9ULL, &b) == 0) lg("before: 721 cell0 = %02x", b);

    /* read old value with a guard */
    unsigned char old = 0xFF;
    if (peek(abs, &old) != 0) { lg("cannot read target, abort"); fclose(g_out); return 1; }
    lg("old value = 0x%02x (expect 0x%02x)", old, EXPECT_OLD);
    if (old != EXPECT_OLD) {
        lg("GUARD FAILED: old value is not what was recorded; refusing to write");
        lg("=== wr_cell end (aborted) ===");
        fclose(g_out);
        return 1;
    }

    /* write */
    FILE *f = fopen("/proc/self/mem", "r+b");
    if (!f) { lg("cannot open mem rw, abort"); fclose(g_out); return 1; }
    unsigned char nv = NEWVAL;
    int ok = 0;
    if (fseek(f, (long)abs, SEEK_SET) == 0) {
        if (fwrite(&nv, 1, 1, f) == 1 && fflush(f) == 0) ok = 1;
    }
    fclose(f);
    lg("write %s: value 0x%02x -> 0x%02x", ok ? "issued" : "FAILED", old, nv);
    if (!ok) { lg("=== wr_cell end (write failed) ==="); fclose(g_out); return 1; }

    /* reverify */
    unsigned char now = 0xEE;
    if (peek(abs, &now) == 0)
        lg("readback = 0x%02x  %s", now, now == nv ? "OK" : "MISMATCH");
    else
        lg("readback failed");

    if (peek(base + 0x8D343C4ULL, &b) == 0) lg("after: 719 slot+0 = %02x", b);
    if (peek(base + 0x8D343C8ULL, &b) == 0) lg("after: 719 slot+4 = %02x", b);
    if (peek(base + 0x8D921B9ULL, &b) == 0) lg("after: 721 cell0 = %02x", b);

    lg("=== wr_cell [%s] end ===", MODE);
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void wrcell_ctor(void) { wrcell_entry(); }
