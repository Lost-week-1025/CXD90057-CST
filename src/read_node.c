/*
 * read_node.c —— 只读：dump 描述符块 + pid->code 表 + 跟随若干运行期指针
 * 锚点：descriptor 0x48ABAC8（719）、pid->code 0x36346FC
 * 只读：全部有界 pread（<40 次）。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs）。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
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
static uint64_t q(unsigned long long a) {
    uint64_t v = 0; rd(a, &v, 8); return v;
}

int readnode_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_node start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    /* 1) 描述符块：anchor 前后各 0x200，按 16 字节一行 */
    unsigned long long anchor = base + 0x48ABAC8ULL;
    lg("");
    lg("== descriptor block around 0x%llx (16B rows, from anchor-0x200) ==", anchor);
    for (int r = -0x20; r < 0x20; r++) {
        unsigned long long a = anchor + (long long)r * 16;
        uint64_t q0 = q(a), q1 = q(a + 8);
        lg("  [%+03d] @0x%llx  q0=0x%016llx q1=0x%016llx", r, a, (unsigned long long)q0, (unsigned long long)q1);
    }

    /* 2) pid->code 表 */
    unsigned long long pc = base + 0x36346FCULL;
    lg("");
    lg("== pid->code table around 0x%llx (8B rows) ==", pc);
    for (int r = -4; r < 12; r++) {
        unsigned long long a = pc + (long long)r * 8;
        uint64_t v = q(a);
        lg("  [%+03d] @0x%llx  ord=0x%x code=0x%x", r, a, (unsigned)(v & 0xFFFFFFFF), (unsigned)(v >> 32));
    }

    /* 3) 跟随 anchor 及其前后各 2 行的两个指针 */
    lg("");
    lg("== follow pointers of rows anchor-2..anchor+2 ==");
    for (int r = -2; r <= 2; r++) {
        unsigned long long a = anchor + (long long)r * 16;
        uint64_t p0 = q(a), p1 = q(a + 8);
        lg("  row[%+d] @0x%llx p0=0x%llx p1=0x%llx", r, a, (unsigned long long)p0, (unsigned long long)p1);
        unsigned long long cands[2] = { p0, p1 };
        for (int k = 0; k < 2; k++) {
            unsigned long long p = cands[k];
            if (p < 0x7f0000000000ULL) continue;
            lg("    follow p%d -> 0x%llx", k, p);
            for (int o = 0; o < 0x80; o += 8) {
                uint64_t v = q(p + o);
                lg("      +%02X: 0x%016llx", o, (unsigned long long)v);
            }
        }
    }

    fclose(mf);
    lg("=== read_node end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readnode_ctor(void) { readnode_entry(); }
