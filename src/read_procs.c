/*
 * read_procs.c —— 只读：列出进程与其关键映射，判断「菜单 UI 是否在别的进程」
 * 输出：/proc/<pid>/{comm,cmdline} + maps 里是否含 appFw / libObj / .uxc / cons
 * 只读：仅读 /proc。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <dirent.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[400]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}

static void read_small(const char *path, char *out, int n) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    size_t r = fread(out, 1, (size_t)n - 1, f);
    out[r] = 0;
    for (int i = 0; i < (int)r; i++) if (out[i] == '\n' || out[i] == 0) out[i] = ' ';
    fclose(f);
}

int readprocs_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_procs start ===");

    DIR *dp = opendir("/proc");
    if (!dp) { lg("no /proc"); if (g_out) fclose(g_out); return 1; }
    struct dirent *de;
    int nproc = 0;
    static char buf[4096], path[128], cmd[256];

    while ((de = readdir(dp))) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        nproc++;
        snprintf(path, sizeof path, "/proc/%s/comm", de->d_name);
        read_small(path, cmd, sizeof cmd);
        snprintf(path, sizeof path, "/proc/%s/cmdline", de->d_name);
        read_small(path, buf, sizeof buf);
        lg("");
        lg("PID %s comm=%s", de->d_name, cmd);
        if (buf[0]) lg("   cmd: %.200s", buf);

        snprintf(path, sizeof path, "/proc/%s/maps", de->d_name);
        FILE *mf = fopen(path, "r");
        if (!mf) continue;
        int has_app = 0, has_obj = 0, has_uxc = 0, has_cons = 0, lines = 0;
        char line[512];
        while (fgets(line, sizeof line, mf)) {
            lines++;
            if (strstr(line, "appFw")) has_app++;
            if (strstr(line, "libObj")) has_obj++;
            if (strstr(line, ".uxc")) has_uxc++;
            if (strstr(line, "cons")) has_cons++;
        }
        fclose(mf);
        if (lines < 5) continue;                    /* 跳过内核线程 */
        lg("");
        snprintf(path, sizeof path, "/proc/%s/comm", de->d_name);
        read_small(path, cmd, sizeof cmd);
        snprintf(path, sizeof path, "/proc/%s/cmdline", de->d_name);
        read_small(path, buf, sizeof buf);
        lg("PID %-5s comm=%s", de->d_name, cmd);
        if (buf[0]) lg("   cmd: %.200s", buf);
        lg("   maps=%d appFw=%d libObj=%d uxc=%d cons=%d", lines, has_app, has_obj, has_uxc, has_cons);
        if (nproc > 400) break;
    }
    closedir(dp);
    lg("");
    lg("procs=%d", nproc);
    lg("=== read_procs end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readprocs_ctor(void) { readprocs_entry(); }
