/*
 * read_page.c —— 只读：运行时 pid->code 表 / descriptor / 候选页列表
 * 输出写 /tmp/jiritsu/tmmc.jit（tmpfs），由 GET_FILE(0x4008) 回读。
 * 不写任何目标内存、不写 flash。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512];
    unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *dash = strchr(line, '-');
        if (!dash) continue;
        unsigned long long lo = 0;
        for (const char *p = line; p < dash; p++) {
            int v;
            if (*p >= '0' && *p <= '9') v = *p - '0';
            else if (*p >= 'a' && *p <= 'f') v = *p - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        const char *off = strstr(line, " 00000000 ");
        if (off) { base = lo; break; }
        if (!base) base = lo;
    }
    fclose(m);
    return base;
}

static int rd(int fd, unsigned long long addr, void *buf, size_t n) {
    ssize_t r = pread(fd, buf, n, (off_t)addr);
    return r == (ssize_t)n ? 0 : -1;
}

int readpage_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_page start ===");
    lg("pid=%d", getpid());

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no /proc/self/mem"); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    /* 1) pid->code 表 @0x36346FC */
    unsigned long long t = base + 0x36346FCULL;
    lg("");
    lg("==== pid->code @ +0x36346FC  rt=0x%llx ====", t);
    for (int k = 0; k < 200; k++) {
        uint32_t pid = 0, code = 0;
        if (rd(fd, t + k * 8, &pid, 4)) break;
        if (rd(fd, t + k * 8 + 4, &code, 4)) break;
        if (pid < 600 || pid > 900) continue;
        lg("  pid %4u  group 0x%02X  idx %6u  code 0x%08X",
           pid, code >> 24, code & 0xFFFFFFu, code);
    }

    /* 2) descriptor 表 @0x47EEBC0 */
    unsigned long long dt = base + 0x47EEBC0ULL;
    lg("");
    lg("==== descriptor @ +0x47EEBC0  rt=0x%llx ====", dt);
    uint32_t ids[6] = {701, 707, 718, 719, 720, 721};
    for (int i = 0; i < 6; i++) {
        uint64_t a = 0, b = 0;
        if (rd(fd, dt + (unsigned long long)ids[i] * 16, &a, 8)) { lg(" pid %u read fail", ids[i]); continue; }
        if (rd(fd, dt + (unsigned long long)ids[i] * 16 + 8, &b, 8)) { lg(" pid %u read fail", ids[i]); continue; }
        lg("  pid %3u : %016llx %016llx", ids[i],
           (unsigned long long)a, (unsigned long long)b);
        if (a > 0x1000000ULL && a < 0x800000000ULL) {
            uint64_t db = 0; uint32_t cnt = 0;
            if (rd(fd, a, &db, 8) == 0 && rd(fd, a + 8, &cnt, 4) == 0)
                lg("        desc@%llx base=%llx count=%u",
                   (unsigned long long)a, (unsigned long long)db, cnt);
        }
    }

    /* 3) 候选页列表 */
    unsigned long long cands[6] = {0x3634700ULL, 0x36369C0ULL, 0x3636A40ULL,
                                   0x3723F80ULL, 0x37240A0ULL, 0x54EDBC0ULL};
    for (int c = 0; c < 6; c++) {
        unsigned long long a = base + cands[c];
        lg("");
        lg("==== cand +0x%llx rt=0x%llx ====", (unsigned long long)cands[c], a);
        for (int k = 0; k < 32; k++) {
            uint32_t v = 0;
            if (rd(fd, a + k * 4, &v, 4)) { lg("  read stop at %d", k); break; }
            lg("  +%03X: %08X (%u)", k * 4, v, v);
        }
    }

    fclose(mf);
    lg("=== read_page end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readpage_ctor(void) { readpage_entry(); }
