/*
 * read_flags12.c —— 只读：批量读 12 个 UI 项的 flag 字节
 *
 * FireHydrant 定义：descriptor+0x20 指向 flag 字节，1=可用 / 0=禁用。
 * 本载荷逐个读这些字节，并附带 -8..+8 上下文。
 *
 * 全部只读：只 pread，不写内存、不写 flash。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

static const struct { unsigned long long va; const char *name; } T[] = {
    {0x08D34318ULL, "px_shift_multi_shoot  [待测]"},
    {0x08D921B9ULL, "px_shift MR           [待测]"},
    {0x08D374B3ULL, "px_shift 4_images     [子项]"},
    {0x08D374D3ULL, "px_shift 16_images    [子项]"},
    {0x08D36D67ULL, "CineEI                [已知可用]"},
    {0x08D9B9C0ULL, "silent_mode           [可见]"},
    {0x08D608E8ULL, "still_file_format     [可见]"},
    {0x08D349F8ULL, "interval_mode         [可见]"},
    {0x08D814D8ULL, "still_quality         [可见]"},
    {0x08D28E25ULL, "grid_line_display     [可见]"},
    {0x08D28E57ULL, "airplane_mode         [可见]"},
    {0x08D9B673ULL, "still_shutter_type    [可见]"},
};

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

int readflags_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0, 0, 0, 0};
        fwrite(z4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== read_flags12 start ===");
    lg("build %s %s pid=%d", __DATE__, __TIME__, getpid());

    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }

    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("打不开 mem errno=%d", errno); if (g_out) fclose(g_out); return 1; }
    int fd = fileno(mf);

    int n = (int)(sizeof T / sizeof T[0]);
    for (int i = 0; i < n; i++) {
        unsigned long long rt = base + T[i].va;
        unsigned char ctx[17];
        ssize_t got = pread(fd, ctx, 17, (off_t)(rt - 8));
        if (got != 17) {
            lg("%-34s vaddr=0x%08llx  pread=%ld errno=%d  <不可读>",
               T[i].name, T[i].va, (long)got, errno);
            continue;
        }
        lg("%-34s vaddr=0x%08llx  FLAG=0x%02x   ctx[-8..+8]=%02x %02x %02x %02x %02x %02x %02x %02x [%02x] %02x %02x %02x %02x %02x %02x %02x %02x",
           T[i].name, T[i].va, ctx[8],
           ctx[0], ctx[1], ctx[2], ctx[3], ctx[4], ctx[5], ctx[6], ctx[7],
           ctx[8],
           ctx[9], ctx[10], ctx[11], ctx[12], ctx[13], ctx[14], ctx[15], ctx[16]);
    }

    fclose(mf);
    lg("=== read_flags12 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void rf_ctor(void) { readflags_entry(); }
