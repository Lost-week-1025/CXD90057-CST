/*
 * scan_menuid.c —— 只读内存扫描：找指定 32 位值在进程里的所有出现
 *
 * 用途：找菜单 ID 0x12DC 的运行时出现点。
 *       文件里有 12 处（静态表），如果内存里更多，多出来的就是
 *       运行时构造的结构 —— 很可能包含门禁判定结果。
 *
 * 纯只读：只 fopen("/proc/self/maps","r") 与内存遍历，
 *         唯一写入是结果文件 /tmp/jiritsu/tmmc.jit（tmpfs）
 *
 * 编译：
 *   aarch64-none-linux-gnu-gcc -shared -fPIC -O2 -o scan_menuid.so scan_menuid.c
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define MAX_HITS 400
#define SCAN_MAX_MB 40          /* 扫描上限，防止跑太久 */

static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); }
}

static unsigned long long hexp(const char *s) {
    unsigned long long v = 0;
    while (*s) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        else break;
        v = v * 16 + (unsigned)d; s++;
    }
    return v;
}

/* 要搜的值（小端 32 位） */
static const unsigned int TARGETS[] = {
    0x12DC,   /* 像素位移主项 */
    0x12DD,   /* 子项 */
    0x12E6,   /* 分组 ID */
};
static const char *TNAMES[] = { "px_shift主项", "px_shift子项", "分组ID" };
static const int N_T = 3;

int scan_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char z4[4] = {0,0,0,0};
        fwrite(z4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== scan_menuid start ===");
    lg("build: %s %s  pid=%d", __DATE__, __TIME__, getpid());

    /* 读 maps，收集可读区域 */
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) { lg("打不开 maps"); if (g_out) fclose(g_out); return 1; }

    char line[512];
    unsigned long long total = 0, scanned = 0;
    int regions = 0, hits = 0;
    const unsigned long long limit = (unsigned long long)SCAN_MAX_MB * 1024ULL * 1024ULL;

    while (fgets(line, sizeof line, m) && scanned < limit) {
        unsigned long long lo = hexp(line);
        const char *dash = strchr(line, '-');
        if (!dash) continue;
        unsigned long long hi = hexp(dash + 1);
        /* 权限在第 3 段：rwxp */
        const char *sp = strchr(dash, ' ');
        if (!sp) continue;
        sp++;
        int readable = (*sp == 'r');
        int is_appfw = (strstr(line, "appFw") != NULL);
        if (!readable || hi <= lo) continue;
        {
            /* 只扫 appFw 的非执行段（.data/.bss/.got）——菜单模型在这里。
             * 必须够快，否则 Jiritsu 响应超时。 */
            const char *p4 = sp + 4;      /* 权限字段后是空格，再后是 offset */
            int is_exec = (sp[2] == 'x');
            unsigned long long szz = hi - lo;
            if (!is_appfw) continue;
            if (is_exec) continue;
            if (szz > (32ULL << 20)) continue;
        }
        regions++;
        unsigned long long sz = hi - lo;
        total += sz;

        FILE *mf = fopen("/proc/self/mem", "r");
        if (!mf) { lg("打不开 /proc/self/mem（errno=%d）", errno); break; }
        unsigned char *buf = (unsigned char *)malloc(1 << 20);
        if (!buf) { fclose(mf); break; }
        unsigned long long cur = lo;
        while (cur < hi && scanned < limit) {
            size_t want = (size_t)((hi - cur < (1u << 20)) ? (hi - cur) : (1u << 20));
            if (fseek(mf, (long)cur, SEEK_SET) != 0) break;
            size_t got = fread(buf, 1, want, mf);
            if (got < 4) break;
            for (size_t i = 0; i + 4 <= got; i += 4) {
                unsigned int v;
                memcpy(&v, buf + i, 4);
                for (int t = 0; t < N_T; t++) {
                    if (v == TARGETS[t]) {
                        if (hits < MAX_HITS) {
                            lg("[命中] %s 值=0x%X @0x%llx %s",
                               TNAMES[t], TARGETS[t], cur + i,
                               is_appfw ? "(appFw段)" : "");
                            hits++;
                        }
                    }
                }
            }
            scanned += got;
            cur += got;
        }
        free(buf);
        fclose(mf);
    }
    fclose(m);

    lg("--- 统计 ---");
    lg("可读区域 %d 个，总 %llu MB；实际扫描 %llu MB",
       regions, total >> 20, scanned >> 20);
    lg("命中 %d 处", hits);

    lg("=== scan_menuid end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void scan_ctor(void) {
    scan_entry();
}
