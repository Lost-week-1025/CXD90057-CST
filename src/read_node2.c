/*
 * read_node2.c —— 只读：在 pid->code 表里找 719/720/707 的 ordinal，
 * 再用 ordinal 差值定位它们在 descriptor 表(0x48ABAC8 锚点)里的行，并 dump 对比
 * 只读：有界 pread（<40 次）。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs）。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define PCT_OFF  0x36346FCULL
#define PCT_LEN  0x6000
#define DESC_719 0x48ABAC8ULL

static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[400]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}
static int fd = -1;
static int rd(unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}
static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r"); if (!m) return 0;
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
static uint64_t q(unsigned long long a) { uint64_t v = 0; rd(a, &v, 8); return v; }

int readnode2_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_node2 start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    static unsigned char buf[PCT_LEN];
    unsigned long long pct = base + PCT_OFF;
    if (rd(pct, buf, PCT_LEN)) { lg("pct read fail"); fclose(mf); if (g_out) fclose(g_out); return 1; }
    lg("pid->code window @0x%llx len=0x%X", pct, PCT_LEN);

    const uint32_t want[3] = { 0x0F000003u, 0x0F000004u, 0x0E00000Du };
    const char *nm[3] = { "719", "720", "707" };
    unsigned long long ord719 = 0; int have719 = 0;
    for (int k = 0; k < 3; k++) {
        int found = 0;
        for (int i = 0; i + 8 <= PCT_LEN; i += 8) {
            uint32_t ord, code;
            memcpy(&ord, buf + i, 4);
            memcpy(&code, buf + i + 4, 4);
            if (code == want[k]) {
                lg("  %s: code=0x%X ord=0x%X row@0x%llx", nm[k], code, ord, pct + i);
                if (k == 0) { ord719 = ord; have719 = 1; }
                found = 1;
                break;
            }
        }
        if (!found) lg("  %s: code=0x%X NOT FOUND in window", nm[k], want[k]);
    }
    if (!have719) { lg("no 719 ord; abort"); fclose(mf); if (g_out) fclose(g_out); return 1; }

    /* 用 ord 差值定位 descriptor 行 */
    lg("");
    lg("descriptor anchor(719) @0x%llx ord719=0x%llx", base + DESC_719, ord719);
    for (int k = 0; k < 3; k++) {
        /* 重新取 ord */
        uint64_t ordk = 0; int got = 0;
        for (int i = 0; i + 8 <= PCT_LEN; i += 8) {
            uint32_t ord, code;
            memcpy(&ord, buf + i, 4);
            memcpy(&code, buf + i + 4, 4);
            if (code == want[k]) { ordk = ord; got = 1; break; }
        }
        if (!got) continue;
        long long d = (long long)ordk - (long long)ord719;
        unsigned long long row = base + DESC_719 + d * 16;
        lg("");
        lg("-- %s ord=0x%llx d=%lld row=0x%llx (stride16) --", nm[k], ordk, d, row);
        for (int r = -1; r <= 1; r++) {
            uint64_t q0 = q(row + (long long)r * 16), q1 = q(row + (long long)r * 16 + 8);
            lg("   [%+d] q0=0x%016llx q1=0x%016llx", r, (unsigned long long)q0, (unsigned long long)q1);
        }
    }
    fclose(mf);
    lg("=== read_node2 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readnode2_ctor(void) { readnode2_entry(); }
