/* english_menu.c -- RAM test of the "native English menu" predicate.
 *
 * Coordinates came from Powerful 0.5.4's catalog (data/a6700-2.00.json):
 *
 *   id       native-english-menu-predicate
 *   image    app
 *   offset   36733176 = 0x23080F8        (a .text address, so also the file offset)
 *   disabled f4179f1a -> cset w20, eq
 *   enabled  34008052 -> mov  w20, #1
 *   purpose  "Enable only the native English choice predicate; no region or Backup writes"
 *
 * Their catalog marks this `offline-verified-live-acceptance-pending`, i.e. nobody
 * has confirmed it on a real body yet. This payload does exactly that confirmation
 * in RAM: nothing is written to flash, a power cycle restores the stock instruction.
 *
 * Surrounding code (stock):
 *   0x23080EC  ldr  w0, [x0]
 *   0x23080F0  cmp  w0, #0x1
 *   0x23080F4  mov  x0, x19
 *   0x23080F8  cset w20, eq      <-- patched to "always true"
 *   0x23080FC  bl   0x313759C
 *   0x2308100  mov  w0, w20      <-- returns the predicate
 *
 * Guarded per RULESET: old-value check, readback, rollback value printed.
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
#define SITE_VA    0x23080F8ULL
#define EXPECT_W   0x1A9F17F4u    /* cset w20, eq   */
#define PATCH_W    0x52800034u    /* mov  w20, #1   */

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

int english_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== english_menu v1 (RAM only) ===");
    unsigned long long base = find_base();
    lg("base=%#llx", base);
    if (!base) { lg("no base"); fclose(g_out); return 1; }

    unsigned long long site = base + SITE_VA;
    unsigned cur = ldw(site);
    lg("site  va=%#llx  runtime=%#llx", SITE_VA, site);
    lg("word  now=%#010x  stock=%#010x  patch=%#010x", cur, EXPECT_W, PATCH_W);

    if (cur == PATCH_W) {
        lg("RESULT=ALREADY_PATCHED  (nothing to do)");
        fclose(g_out); return 0;
    }
    if (cur != EXPECT_W) {
        lg("RESULT=ABORT_GUARD  unexpected stock word, NO WRITE");
        fclose(g_out); return 1;
    }

    unsigned long long hp = site & ~(PAGE - 1);
    if (mprotect((void *)hp, PAGE, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        lg("RESULT=ABORT_MPROTECT errno=%d", errno);
        fclose(g_out); return 1;
    }
    stw(site, PATCH_W);
    __builtin___clear_cache((char *)site, (char *)site + 4);
    (void)mprotect((void *)hp, PAGE, PROT_READ | PROT_EXEC);

    unsigned rb = ldw(site);
    lg("wrote=%#010x  readback=%#010x  %s", PATCH_W, rb, rb == PATCH_W ? "OK" : "FAIL");
    lg("ROLLBACK: word@%#llx = %#010x   (power cycle also restores it)", SITE_VA, EXPECT_W);
    lg("");
    if (rb == PATCH_W) {
        lg("RESULT=APPLY_OK");
        lg("NEXT: open the menu -> language list. Expect English to become selectable.");
        lg("WARN: if you switch the language to English, switch BACK to 简体中文");
        lg("      before power-cycling: the language choice itself may persist in");
        lg("      /setting while this predicate is RAM-only.");
    } else {
        lg("RESULT=READBACK_FAIL");
    }
    lg("=== end ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void english_ctor(void) { english_entry(); }
