/*
 * probe_cfg.c —— 只读：在配置类文件里搜功能名
 *
 * 目标文件（都在 /setting 或 /etc）：
 *   .hasp        88 B      疑似许可/能力
 *   DmmCfg.bin   66 KB     配置
 *   psd.bin      2.9 MB    数据
 *   defdet.bin   5 MB      默认表
 *   kemco.txt    1.7 KB    内核 cmdline
 *
 * 搜的关键词：px_shift / signal_monitor / pixel_shift 等
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[512]; va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static void hexdump(const char *path, size_t max) {
    FILE *f = fopen(path, "rb");
    if (!f) { lg("[%s] 打不开", path); return; }
    unsigned char b[512];
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n > max) n = max;
    lg("[%s] 头 %zu 字节:", path, n);
    for (size_t i = 0; i < n; i += 16) {
        char h[80] = {0}, a[20] = {0};
        size_t m = (n - i < 16) ? (n - i) : 16;
        for (size_t k = 0; k < m; k++) {
            char t[4]; snprintf(t, sizeof t, "%02x", b[i+k]); strcat(h, t);
            a[k] = (b[i+k] >= 32 && b[i+k] < 127) ? (char)b[i+k] : '.';
        }
        lg("  %04zx %-32s %s", i, h, a);
    }
}

/* 在大文件里搜关键词，报告偏移 */
static void search(const char *path, const char *kw, long limit_mb) {
    FILE *f = fopen(path, "rb");
    if (!f) { lg("[%s] 打不开", path); return; }
    long total = 0;
    int hits = 0;
    size_t klen = strlen(kw);
    unsigned char *buf = malloc(1 << 20);
    size_t keep = 0;
    if (!buf) { fclose(f); return; }
    while (total < limit_mb * 1024L * 1024L && hits < 20) {
        size_t got = fread(buf + keep, 1, (1u << 20) - keep, f);
        if (got == 0) break;
        size_t len = keep + got;
        for (size_t i = 0; i + klen <= len; i++) {
            if (memcmp(buf + i, kw, klen) == 0) {
                long off = total - (long)keep + (long)i;
                lg("  [%s] 命中 \"%s\" @0x%lX", path, kw, off);
                if (++hits >= 20) break;
            }
        }
        /* 保留尾部 klen-1 字节，避免跨块漏检 */
        keep = klen > 1 ? klen - 1 : 0;
        if (len >= keep) memmove(buf, buf + len - keep, keep);
        total += (long)got;
    }
    fclose(f);
    free(buf);
    if (!hits) lg("  [%s] 未命中 \"%s\"（搜了 %ld MB）", path, kw, total >> 20);
}

int probe_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4]={0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== probe_cfg start ===");
    lg("build: %s %s", __DATE__, __TIME__);

    hexdump("/setting/.hasp", 88);
    hexdump("/setting/DmmCfg.bin", 128);
    hexdump("/setting/kemco.txt", 256);

    lg("\n--- 在配置里搜功能名 ---");
    const char *files[] = {
        "/setting/DmmCfg.bin", "/setting/psd.bin", "/setting/defdet.bin",
        "/setting/Backup.bin", "/setting/appfw_infra/*"
    };
    const char *kws[] = { "px_shift", "pixel_shift", "signal_monitor", "PIXEL_SHIFT" };
    for (int fi = 0; fi < 4; fi++)
        for (int ki = 0; ki < 4; ki++)
            search(files[fi], kws[ki], 6);

    lg("\n--- appfw_infra 目录 ---");
    {
        FILE *p = popen("ls -la /setting/appfw_infra /setting/mode 2>&1", "r");
        if (p) { char l[256]; int n=0; while (fgets(l,sizeof l,p) && n<40) { size_t x=strlen(l); while(x&&(l[x-1]=='\n'||l[x-1]=='\r'))l[--x]=0; lg("  %s",l); n++; } pclose(p); }
    }

    lg("=== probe_cfg end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void probe_ctor(void) { probe_entry(); }
