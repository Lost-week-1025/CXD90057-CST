/*
 * read_globals.c —— 只读：dump appFw UI 全局结构 base+0x54F8000 起 0x2000 字节
 * （图层创建函数曾用 x21 = base+0x54F8000，图层存在 +0x5A0..；manager/view 可能也在这里）
 * 只读：仅 pread。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define GLOB_OFF 0x54F8000ULL
#define GLOB_LEN 0x2000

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

int readglob_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_globals start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long a0 = base + GLOB_OFF;
    for (int o = 0; o < GLOB_LEN; o += 8) {
        uint64_t v = 0;
        if (rd(a0 + o, &v, 8)) { lg("+%04X <fail>", o); break; }
        if (v == 0) continue;
        const char *tag = "";
        unsigned long long abs = v;
        if (base <= v && v < base + 0x54F6DA8ULL) tag = "appFw-data";
        else if (v < 0x20000000ULL) tag = "lowptr";
        else if (0x7f0000000000ULL <= v) tag = "hiptr";
        lg("+%04X: %016llx  %s", o, (unsigned long long)v, tag);
    }
    /* 顺带看 0x54F85A0 的 4 个图层指针是否仍在 */
    lg("");
    for (int i = 0; i < 4; i++) {
        uint64_t v = 0;
        rd(base + 0x54F85A0ULL + i * 8, &v, 8);
        lg("layer[%d] = 0x%llx", i, (unsigned long long)v);
    }
    fclose(mf);
    lg("=== read_globals end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readglob_ctor(void) { readglob_entry(); }
