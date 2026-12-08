/*
 * file_dump.c —— 只读文件转储载荷（dlopen 执行）
 *
 * 用途：读出相机侧的版本/机型/区域文件，回答"版本号怎么确定"
 *       纯只读：只 fopen(..., "r")，唯一写入是结果文件 tmmc.jit（tmpfs）
 *
 * 编译：
 *   aarch64-none-linux-gnu-gcc -shared -fPIC -O2 -o file_dump.so file_dump.c
 *
 * 结果写 /tmp/jiritsu/tmmc.jit（前 4 字节 0，其后文本），
 * 用 senser.legacy send-file ... --read-result 读回
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"

static FILE *g_out = NULL;

static void lg(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}

/* 十六进制转储 + 可打印字符 */
static void dump_file(const char *path, int maxbytes) {
    FILE *f = fopen(path, "r");
    if (!f) { lg("[文件] %-28s 打不开（errno=%d: %s）", path, errno, strerror(errno)); return; }
    unsigned char buf[256];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    lg("[文件] %-28s %zu 字节", path, n);
    if (n == 0) return;
    if ((int)n > maxbytes) n = (size_t)maxbytes;
    char hex[3 * 256 + 1]; char asc[257];
    size_t h = 0, a = 0;
    for (size_t i = 0; i < n; i++) {
        h += (size_t)snprintf(hex + h, sizeof hex - h, "%02x", buf[i]);
        asc[a++] = (buf[i] >= 32 && buf[i] < 127) ? (char)buf[i] : '.';
    }
    hex[h] = 0; asc[a] = 0;
    lg("        hex: %s", hex);
    lg("        asc: %s", asc);
}

static const char *FILES[] = {
    "/setting/updater/dat4",   /* 版本（编码） */
    "/setting/updater/dat3",   /* 区域 */
    "/setting/updater/dat2",   /* 机型 */
    "/setting/updater/dat1",
    "/version.txt",
    "/etc/version.txt",
    "/usr/version.txt",
};
static const int N_FILES = (int)(sizeof(FILES) / sizeof(FILES[0]));

int file_dump_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) {
        static const unsigned char zero4[4] = {0, 0, 0, 0};
        fwrite(zero4, 1, 4, g_out);
        fflush(g_out);
    }
    lg("=== file_dump start ===");
    lg("build: %s %s", __DATE__, __TIME__);
    lg("pid=%d", getpid());

    for (int i = 0; i < N_FILES; i++) dump_file(FILES[i], 128);

    /* 顺便列一下 /setting/updater 目录 */
    lg("--- /setting/updater 目录 ---");
    {
        FILE *p = popen("ls -la /setting/updater 2>&1", "r");
        if (p) {
            char line[256]; int cnt = 0;
            while (fgets(line, sizeof line, p) && cnt < 30) {
                size_t l = strlen(line);
                while (l && (line[l-1] == '\n' || line[l-1] == '\r')) line[--l] = 0;
                lg("  %s", line);
                cnt++;
            }
            pclose(p);
        } else {
            lg("  ls 不可用");
        }
    }
    lg("=== file_dump end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void file_dump_ctor(void) {
    file_dump_entry();
}
