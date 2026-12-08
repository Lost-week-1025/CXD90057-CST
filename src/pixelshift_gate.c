/* pixelshift_gate.c -- Route A experiment (docs/45 §五).
 *
 * Goal: flip the 3 appFw-side pixel-shift model-availability bytes and see whether
 * the menu item appears.  WBI2 side (9 bytes) is NOT touched.
 *
 * Rules honoured (docs/37 §一 + docs/42 §一):
 *   - old-value guard: controls must match, targets must be exactly 00, else abort
 *   - write only after guard passes
 *   - read-back verify
 *   - rollback record printed (original bytes)
 *   - cache maintenance + restore page protection
 *   - output only to /tmp/jiritsu/tmmc.jit (tmpfs)
 *   - NOTHING outside appFw's .rodata is touched; no flash, no CP
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/mman.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define PAGE     0x1000ULL

/* ---- targets (pixel-shift model availability, all .rodata, expect 00) ---- */
static const struct { unsigned long long va; const char *what; } TGT[] = {
    { 0x03F17324ULL, "0x4B5 static model availability" },
    { 0x03F177F4ULL, "0x730 static model availability" },
    { 0x03F177FCULL, "0x731 static model availability" },
};

/* ---- controls: must already be 1 because the user flashed the SHUTTER feature ----
 * NOTE: only .rodata controls are usable here.  .data.rel.ro is rewritten by the
 * dynamic loader (relocations), so its file bytes are NOT what you read at runtime
 * (learned the hard way: 0x04C1D8F2 read back "98 76").  See docs/46.
 */
static const struct { unsigned long long va; unsigned char exp; const char *what; } CTL_B[] = {
    { 0x03F17334ULL, 0x01, "shutter model availability initializer" },
    { 0x03F1773CULL, 0x01, "shutter model availability initializer" },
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

static int rd8(unsigned long long a, unsigned char *v)
{
    FILE *f = fopen("/proc/self/mem", "r");
    if (!f) return -1;
    int fd = fileno(f);
    int ok = (pread(fd, v, 1, (off_t)a) == 1) ? 0 : -1;
    fclose(f);
    return ok;
}
static int rd16(unsigned long long a, unsigned char v[2])
{
    FILE *f = fopen("/proc/self/mem", "r");
    if (!f) return -1;
    int fd = fileno(f);
    int ok = (pread(fd, v, 2, (off_t)a) == 2) ? 0 : -1;
    fclose(f);
    return ok;
}

int gate_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== pixelshift_gate v1 (Route A: 3 appFw bytes only) ===");
    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { lg("ABORT: no base"); fclose(g_out); return 1; }

    int bad = 0;

    lg("");
    lg("---- controls (user flashed SHUTTER, so these must be 1) ----");
    for (unsigned i = 0; i < sizeof CTL_B/sizeof CTL_B[0]; i++) {
        unsigned char v = 0xFF; int rc = rd8(base + CTL_B[i].va, &v);
        int ok = (rc == 0 && v == CTL_B[i].exp);
        if (!ok) bad++;
        lg("  %#010llx  got=%s%02X  want=%02X  %-8s  %s",
           CTL_B[i].va, rc ? "!" : "", v, CTL_B[i].exp, ok ? "OK" : "MISMATCH", CTL_B[i].what);
    }
    lg("");
    lg("---- targets (must be 00 before we touch them) ----");
    unsigned char orig[8]; int tbad = 0;
    for (unsigned i = 0; i < sizeof TGT/sizeof TGT[0]; i++) {
        unsigned char v = 0xFF; int rc = rd8(base + TGT[i].va, &v);
        orig[i] = v;
        lg("  %#010llx  got=%s%02X  want=00  %-8s  %s",
           TGT[i].va, rc ? "!" : "", v, (rc == 0 && v == 0) ? "OK" : "NOT-00", TGT[i].what);
        if (rc != 0 || v != 0) tbad++;
    }

    if (bad) { lg(""); lg("ABORT: %d control(s) mismatched -> base or image is not what we expect. NO WRITE.", bad); fclose(g_out); return 1; }
    if (tbad) { lg(""); lg("ABORT: %d target(s) not 00 -> already patched or wrong offset. NO WRITE.", tbad); fclose(g_out); return 1; }

    /* ---- guard passed: flip the 3 bytes ---- */
    lg("");
    lg("---- guard passed, applying (rollback payload recorded below) ----");
    lg("  ROLLBACK:");
    for (unsigned i = 0; i < sizeof TGT/sizeof TGT[0]; i++)
        lg("    %#010llx : %02X -> 01", TGT[i].va, orig[i]);

    int written = 0;
    for (unsigned i = 0; i < sizeof TGT/sizeof TGT[0]; i++) {
        unsigned long long a = base + TGT[i].va;
        unsigned long long pg = a & ~(PAGE - 1);
        size_t span = (size_t)(((a - pg) + 1 + PAGE - 1) & ~(PAGE - 1));
        if (mprotect((void *)pg, span, PROT_READ | PROT_WRITE) != 0) {
            lg("  mprotect(W) FAILED at %#llx", pg); break;
        }
        *(volatile unsigned char *)a = 0x01;
        __builtin___clear_cache((char *)a, (char *)a + 1);
        if (mprotect((void *)pg, span, PROT_READ) != 0)
            lg("  mprotect(R) restore FAILED at %#llx", pg);
        written++;
    }
    lg("  written=%d/%d", written, (int)(sizeof TGT/sizeof TGT[0]));

    lg("");
    lg("---- read-back ----");
    int vbad = 0;
    for (unsigned i = 0; i < sizeof TGT/sizeof TGT[0]; i++) {
        unsigned char v = 0xFF; int rc = rd8(base + TGT[i].va, &v);
        int ok = (rc == 0 && v == 0x01);
        if (!ok) vbad++;
        lg("  %#010llx  now=%s%02X  %s", TGT[i].va, rc ? "!" : "", v, ok ? "OK" : "FAIL");
    }

    lg("");
    lg("RESULT=%s  (menu appearance is what matters; this only proves the write)",
       (vbad == 0 && written == (int)(sizeof TGT/sizeof TGT[0])) ? "APPLY_OK" : "APPLY_FAIL");
    lg("=== end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void gate_ctor(void) { gate_entry(); }
