/*
 * ls_setting.c —— 只读：列出 /setting 等配置目录
 *
 * 目的：找"机型能力清单/功能开关"这类配置文件。
 *       像素位移与波形图在 A6700 上都是隐藏的，但两者都有实现 ——
 *       门禁很可能是某个按机型生成的能力清单。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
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

static void sh(const char *cmd, int maxlines) {
    lg("$ %s", cmd);
    FILE *p = popen(cmd, "r");
    if (!p) { lg("  (popen 失败)"); return; }
    char line[512]; int n = 0;
    while (fgets(line, sizeof line, p) && n < maxlines) {
        size_t l = strlen(line);
        while (l && (line[l-1] == '\n' || line[l-1] == '\r')) line[--l] = 0;
        lg("  %s", line);
        n++;
    }
    pclose(p);
}

int ls_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4]={0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== ls_setting start ===");
    lg("build: %s %s pid=%d", __DATE__, __TIME__, getpid());

    sh("ls -la /setting 2>&1", 40);
    sh("ls -la /setting/* 2>/dev/null | head -60", 70);
    sh("find /setting -maxdepth 2 -type f 2>/dev/null | head -80", 90);
    sh("find / -maxdepth 3 -iname '*model*' -o -maxdepth 3 -iname '*capab*' -o -maxdepth 3 -iname '*feature*' 2>/dev/null | head -40", 45);
    sh("ls /proc/device-tree 2>&1 | head -30", 35);
    sh("cat /proc/device-tree/model 2>/dev/null; echo", 5);

    lg("=== ls_setting end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void ls_ctor(void) { ls_entry(); }
