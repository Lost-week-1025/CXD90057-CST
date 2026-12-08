/*
 * read_nodes.c —— 只读：dump 运行时 descriptor 表（pid 690..730）及其指针指向的堆节点
 * 只读：不写目标内存。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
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
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r"); if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *dash = strchr(line, '-'); if (!dash) continue;
        unsigned long long lo = 0;
        for (const char *p = line; p < dash; p++) {
            int v; char c = *p;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        const char *off = strstr(line, " 00000000 ");
        if (off) { base = lo; break; }
        if (!base) base = lo;
    }
    fclose(m); return base;
}

static int fd = -1;
static int rd(unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}

int readnodes_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_nodes start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    /* A. descriptor 表：静态 719 -> 0x048ABAC8 */
    unsigned long long desc = base + 0x048ABAC8ULL;
    lg("");
    lg("== descriptor table @0x%llx (static 719 anchor) ==", desc);
    for (int pid = 690; pid <= 730; pid++) {
        uint64_t q0 = 0, q1 = 0;
        unsigned long long row = desc + (unsigned long long)(pid - 719) * 16ULL;
        if (rd(row, &q0, 8) || rd(row + 8, &q1, 8)) { lg("pid=%d <fail>", pid); continue; }
        lg("pid=%3d row=0x%llx  q0=%016llx q1=%016llx", pid, row,
           (unsigned long long)q0, (unsigned long long)q1);
    }

    /* B. 跟随 q0（堆指针）dump 0x40 字节 */
    lg("");
    lg("== follow q0 nodes (0x40 bytes) ==");
    for (int pid = 700; pid <= 726; pid++) {
        uint64_t q0 = 0;
        unsigned long long row = desc + (unsigned long long)(pid - 719) * 16ULL;
        if (rd(row, &q0, 8)) continue;
        if (q0 < 0x1000000ULL || q0 > 0x8000000000ULL) {
            lg("pid=%3d q0=0x%llx (not heap)", pid, (unsigned long long)q0);
            continue;
        }
        lg("pid=%3d node=0x%llx", pid, (unsigned long long)q0);
        for (int k = 0; k < 0x40; k += 8) {
            uint64_t v = 0;
            if (rd(q0 + k, &v, 8)) { lg("   +%02X <fail>", k); break; }
            lg("   +%02X: %016llx", k, (unsigned long long)v);
        }
    }

    /* C. pid->code 表（每项 8 字节 {u32 code, u32 pid}），690..730 */
    unsigned long long tbl = base + 0x036346FCULL;
    lg("");
    lg("== pid->code table @0x%llx ==", tbl);
    for (int pid = 690; pid <= 730; pid++) {
        uint32_t code = 0, p = 0;
        unsigned long long row = tbl + (unsigned long long)(pid - 690) * 8ULL;
        if (rd(row, &code, 4) || rd(row + 4, &p, 4)) { lg("pid=%d <fail>", pid); continue; }
        lg("row=0x%llx code=0x%08X pid=%u", row, code, p);
    }

    fclose(mf);
    lg("=== read_nodes end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readnodes_ctor(void) { readnodes_entry(); }
