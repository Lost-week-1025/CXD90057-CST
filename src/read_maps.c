/*
 * read_maps.c —— 只读载荷：dump /proc/self/maps 中已加载的共享库/设备映射
 * 只读：不写内存，不 mprotect/msync，不 system/exec。
 * 唯一写入：/tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节为 0。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define MAXP 256

static FILE *g_out = NULL;
static void lg(const char *s) { if (g_out) { fputs(s, g_out); fputc('\n', g_out); } }

int readmaps_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_maps start ===");

    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) { lg("no maps"); if (g_out) fclose(g_out); return 1; }

    static char paths[MAXP][256];
    static unsigned long long lo[MAXP], sz[MAXP];
    int np = 0, total = 0;
    char line[1024];
    while (fgets(line, sizeof line, m)) {
        total++;
        char *p = strchr(line, '/');
        if (!p) continue;
        char *nl = strchr(p, '\n'); if (nl) *nl = 0;
        /* 只保留最后一段文件名，避免路径过长 */
        char *base = strrchr(p, '/'); if (!base) base = p; else base++;
        unsigned long long start = 0;
        for (char *q = line; q < line + 16 && *q && *q != '-'; q++) {
            int v; char c = *q;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else break;
            start = start * 16 + (unsigned long long)v;
        }
        int found = -1;
        for (int i = 0; i < np; i++) if (strcmp(paths[i], base) == 0) { found = i; break; }
        if (found >= 0) { sz[found] += 0x1000; continue; }
        if (np < MAXP) {
            strncpy(paths[np], base, 255); paths[np][255] = 0;
            lo[np] = start; sz[np] = 0x1000; np++;
        }
    }
    fclose(m);

    char buf[400];
    snprintf(buf, sizeof buf, "maps_lines=%d uniq_paths=%d", total, np); lg(buf);
    for (int i = 0; i < np; i++) {
        snprintf(buf, sizeof buf, "%-32s base=0x%llx n=0x%llx", paths[i], lo[i], sz[i]);
        lg(buf);
    }
    lg("=== read_maps end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readmaps_ctor(void) { readmaps_entry(); }
