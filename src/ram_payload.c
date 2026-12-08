/*
 * ram_payload.c —— 通过 USB 服务 SET_FILE(file_id=2) dlopen 执行的 RAM 补丁载荷
 *
 * 编译（任选其一）：
 *   aarch64-linux-gnu-gcc -shared -fPIC -O2 -o ram_payload.so ram_payload.c
 *   （相机有 glibc 2.25，普通动态链接即可，不需要 -nostdlib）
 *
 * 执行方式：
 *   1) 作为共享库被 dlopen → __attribute__((constructor)) 自动运行
 *   2) 同时导出 ram_payload_entry()，若加载方按符号调用也能工作
 *
 * 行为：
 *   · 自动在 /proc 里找到加载了 appFw.so 的进程（不需要手工给 PID）
 *   · 预检全部 → 写入 → 回读确认 → 任一失败则回滚已写部分
 *   · 结果同时写 stdout 和 /tmp/jiritsu/tmmc.jit
 *
 * 前提：进程内存可访问（root，或 YAMA ptrace_scope 放宽）
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>

#define LOG_PATH "/tmp/jiritsu/tmmc.jit"
#define MAX_ENTRIES 64
#define MAX_BYTES 8

/* ===== 补丁表：等 Ghidra 确认后填写 =====
 * 每项：地址、原值、新值（长度由 before_len 决定）
 * 当前为占位（dry=1 时只预检不写）
 */
struct patch {
    unsigned long long addr;
    unsigned char before[MAX_BYTES];
    unsigned char after[MAX_BYTES];
    unsigned len;
    int written;
};

static struct patch PATCHES[] = {
    /* ★ 门禁候选：0x053920B8 那张表的 flag 字段（+12 字节）
     *
     * 表项内容（文件值与运行时值实测完全一致）：
     *   +0  0x000012DC   PID        （像素位移多重拍摄）
     *   +4  0x00000002   node
     *   +8  0x00000001   counter
     *   +12 0x00000000   flag       ← 0 = 不可用，改成 1 = 可用
     *
     * 依据：FireHydrant 对 CineEI 的记载是 {PID, node, counter, flag, flag_slot}
     *       形状与本表一致；菜单不可见时"可用字节是关闭状态"。
     *
     * 风险：单字节、RAM 级、拔电池即复原；不选中任何菜单项。
     */
    
};
static const int N_PATCHES = (int)(sizeof(PATCHES) / sizeof(PATCHES[0]));

/* 只预检不写（第一次上机用这个） */
static int g_dry_run = 1;

/* ===== 只读勘察清单：运行时把这些地址的值读出来，与文件里的值对照 =====
 * 门禁是运行时算的，所以"运行时值 != 文件值"的地方就是引擎改写点
 * 地址为**文件地址**，运行时会被自动重定位
 */
struct dump_span { unsigned long long addr; unsigned len; const char *what; };
static const struct dump_span DUMPS[] = {
    { 0x039D8388ULL, 16, "门禁候选A (0x12DC,0,3,0x1DF8)" },
    { 0x03AE8138ULL, 16, "门禁候选B (0x12DC,0,3,0x43DF)" },
    { 0x03B32C40ULL, 16, "门禁候选C (0x12DC,0,0,0x2A14)" },
    { 0x053920B8ULL, 16, "标志位表   (0x12DC,2,1,0)" },
    { 0x04941690ULL, 16, "UI资源表   (0x12DC,0x27,ptr)" },
    { 0x047F1990ULL, 16, "处理函数表 (0x12DC,0,ptr)" },
    { 0x03676114ULL, 16, "顺序翻译表 (0x12DC,0x17,...)" },
    { 0x03957B4CULL, 16, "菜单映射   (0x12DC,0x12E6,3,...)" },
    { 0x0395E72CULL, 16, "菜单映射2  (0x12DC,0x12EB,3,...)" },
    { 0x039D8378ULL, 16, "候选A前置  (0xAEE,...)" },
    { 0x03957B8CULL, 16, "映射尾部   (0x12E6,1,0x80000000,...)" },
};
static const int N_DUMPS = (int)(sizeof(DUMPS) / sizeof(DUMPS[0]));

/* ---------- 日志 ---------- */
static FILE *g_log = NULL;
static void lg(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fputs(buf, stdout);
    fputc('\n', stdout);
    if (g_log) { fputs(buf, g_log); fputc('\n', g_log); fflush(g_log); }
}

/* ---------- 安全锁：只允许改 appFw.so 映射范围内的地址 ---------- */
struct mrange { unsigned long long lo, hi; };
static struct mrange g_appfw[8];
static int g_n_appfw = 0;
/* 镜像基址：运行时地址 = 基址 + 文件地址（ASLR 必须重定位） */
static unsigned long long g_image_base = 0;

static int inside_appfw(unsigned long long addr, unsigned len) {
    for (int i = 0; i < g_n_appfw; i++)
        if (addr >= g_appfw[i].lo && addr + len <= g_appfw[i].hi) return 1;
    return 0;
}

/* 文件偏移 → ELF vaddr（appFw 有两个段，段1 相对段0 有 +0x10000 的偏移） */
#define SEG0_FILE_END   0x4488EEDULL
#define SEG1_FILE_START 0x4489AA0ULL
#define SEG1_VADDR_DELTA 0x10000ULL

static unsigned long long file_to_vaddr(unsigned long long file_addr) {
    if (file_addr >= SEG1_FILE_START) return file_addr + SEG1_VADDR_DELTA;
    return file_addr;
}

static unsigned long long to_runtime(unsigned long long file_addr) {
    unsigned long long va = file_to_vaddr(file_addr);
    return g_image_base ? (g_image_base + va) : va;
}

/* ---------- 十进制解析（不用 atoi，避免引入 glibc 2.38 的 __isoc23_strtol） ---------- */
static int dec_parse(const char *s) {
    int v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return v;
}

static unsigned long long hex_parse(const char *s) {
    unsigned long long v = 0;
    while (*s) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        else break;
        v = v * 16 + (unsigned)d;
        s++;
    }
    return v;
}

/* 从一行 maps 里取 [lo, hi) 与文件偏移：格式 "lo-hi perms offset dev inode path" */
static void parse_map_line(const char *line, unsigned long long *lo,
                           unsigned long long *hi, unsigned long long *foff,
                           int *is_appfw) {
    *lo = hex_parse(line);
    const char *dash = strchr(line, '-');
    *hi = dash ? hex_parse(dash + 1) : 0;
    *foff = 0;
    *is_appfw = (strcasestr(line, "appfw") != NULL);
    if (!*is_appfw || !dash) return;
    /* 跳过 "hi perms " 后是 offset */
    const char *p = dash + 1;
    while (*p && *p != ' ') p++;          /* perms */
    while (*p == ' ') p++;
    *foff = hex_parse(p);
}

/* ---------- 找持有 appFw.so 的进程，并记录其映射范围与镜像基址 ---------- */
static int find_target_pid(void) {
    DIR *d = opendir("/proc");
    if (!d) { lg("  [扫描] 打不开 /proc（errno=%d）", errno); return -1; }
    struct dirent *e;
    int found = -1, self = getpid(), scanned = 0;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        int pid = dec_parse(e->d_name);
        (void)self;
        scanned++;
        char path[64];
        snprintf(path, sizeof path, "/proc/%d/maps", pid);
        FILE *m = fopen(path, "r");
        if (!m) {
            lg("  [扫描] pid=%d maps 打不开（errno=%d）", pid, errno);
            continue;
        }
        char line[512];
        int hit = 0, n = 0;
        unsigned long long best_base = 0;
        while (fgets(line, sizeof line, m)) {
            unsigned long long lo, hi, foff; int is_app = 0;
            parse_map_line(line, &lo, &hi, &foff, &is_app);
            if (is_app && hi > lo) {
                hit = 1;
                if (n < 8) { g_appfw[n].lo = lo; g_appfw[n].hi = hi; n++; }
                /* 第一个可执行映射的 lo-foff 就是镜像基址 */
                if (!best_base && (lo - foff) > 0x10000ULL) best_base = lo - foff;
            }
        }
        fclose(m);
        if (hit) {
            found = pid; g_n_appfw = n; g_image_base = best_base;
            lg("  [扫描] pid=%d 含 appFw，映射 %d 段，基址=0x%llx", pid, n, best_base);
            break;
        }
    }
    closedir(d);
    if (found <= 0) {
        /* 找不到就列出所有进程的 cmdline，供人工判断哪个持有 appFw */
        lg("  [清单] 以下是扫描到的进程（最多 40 个）：");
        DIR *d2 = opendir("/proc");
        if (d2) {
            struct dirent *e2; int shown = 0;
            while ((e2 = readdir(d2)) != NULL && shown < 40) {
                if (e2->d_name[0] < '1' || e2->d_name[0] > '9') continue;
                char cp[64]; snprintf(cp, sizeof cp, "/proc/%s/cmdline", e2->d_name);
                FILE *cf = fopen(cp, "r");
                if (!cf) continue;
                char cb[128]; size_t cn = fread(cb, 1, sizeof cb - 1, cf); fclose(cf);
                if (cn == 0) continue;
                for (size_t i = 0; i < cn; i++) if (cb[i] == '\0') cb[i] = ' ';
                cb[cn] = '\0';
                lg("    pid=%-6s %s", e2->d_name, cb);
                shown++;
            }
            closedir(d2);
        }
    }
    lg("  [扫描] 共检查 %d 个进程，找到 appFw 的: %s", scanned, found > 0 ? "是" : "否");
    return found;
}

/* ---------- 内存读写 ---------- */
static int rd(int fd, unsigned long long addr, unsigned char *buf, unsigned len) {
    ssize_t n = pread(fd, buf, len, (off_t)addr);
    return n == (ssize_t)len ? 0 : -1;
}
static int wr(int fd, unsigned long long addr, const unsigned char *buf, unsigned len) {
    ssize_t n = pwrite(fd, buf, len, (off_t)addr);
    return n == (ssize_t)len ? 0 : -1;
}
static void hex(char *out, const unsigned char *b, unsigned n) {
    static const char *H = "0123456789abcdef";
    for (unsigned i = 0; i < n; i++) { out[i*2] = H[b[i] >> 4]; out[i*2+1] = H[b[i] & 15]; }
    out[n*2] = 0;
}

/* ---------- 主流程 ---------- */
int ram_payload_entry(void) {
    g_log = fopen(LOG_PATH, "w");
    if (g_log) {
        /* 结果文件格式：前 4 字节必须为 0，其后是 UTF-8 文本 */
        static const unsigned char zero4[4] = {0, 0, 0, 0};
        fwrite(zero4, 1, 4, g_log);
        fflush(g_log);
    }
    lg("=== ram_payload start (dry_run=%d) ===", g_dry_run);
    lg("build: %s %s", __DATE__, __TIME__);


    /* ---- 环境勘察：任何时候都先输出，便于诊断 ---- */
    {
        char line[256];
        FILE *st = fopen("/proc/self/status", "r");
        if (st) {
            while (fgets(line, sizeof line, st)) {
                if (!strncmp(line, "Uid:", 4) || !strncmp(line, "Gid:", 4) ||
                    !strncmp(line, "Name:", 5))
                    lg("  [环境] %s", line);
            }
            fclose(st);
        } else {
            lg("  [环境] 读不到 /proc/self/status");
        }
        FILE *cl = fopen("/proc/self/cmdline", "r");
        if (cl) {
            size_t n = fread(line, 1, sizeof line - 1, cl);
            fclose(cl);
            for (size_t i = 0; i < n; i++) if (line[i] == '\0') line[i] = ' ';
            line[n] = '\0';
            lg("  [环境] cmdline: %s", line);
        }
        lg("  [环境] 本进程 pid=%d", getpid());
    }

    if (N_PATCHES == 0) {
        lg("补丁表为空 —— 本次只做环境验证 + 只读勘察");
    }

    int pid = find_target_pid();
    if (pid <= 0) { lg("没找到加载 appFw.so 的进程 ✗"); if (g_log) fclose(g_log); return 1; }
    lg("目标进程 pid=%d", pid);

    /* 优先用 self：若载荷本身就运行在持有 appFw.so 的进程里，
     * 则直接访问自己的内存，绕开跨进程权限限制 */
    int use_self = (pid == getpid());
    char mem[64];
    if (use_self) {
        snprintf(mem, sizeof mem, "/proc/self/mem");
        lg("载荷运行在目标进程内 → 使用 /proc/self/mem（无需跨进程权限）");
    } else {
        snprintf(mem, sizeof mem, "/proc/%d/mem", pid);
        lg("载荷在其他进程 → 使用 %s（需要权限）", mem);
    }
    int fd = open(mem, O_RDWR);
    if (fd < 0 && !use_self) {
        /* 退一步：试试 self，万一 appFw 其实在本进程里 */
        int fd2 = open("/proc/self/mem", O_RDWR);
        if (fd2 >= 0) { lg("回退到 /proc/self/mem 成功 ✓"); fd = fd2; }
    }
    if (fd < 0) { lg("打不开 %s: %s ✗（需要 root？）", mem, strerror(errno)); if (g_log) fclose(g_log); return 1; }
    lg("通道已打开 ✓");

    lg("镜像基址 = 0x%llx（运行时地址 = 基址 + 文件地址）", g_image_base);
    lg("appFw 映射段数 = %d", g_n_appfw);
    for (int i = 0; i < g_n_appfw; i++)
        lg("  映射[%d] 0x%llx - 0x%llx", i, g_appfw[i].lo, g_appfw[i].hi);

    /* ===== 只读勘察：把候选地址的运行时值全读出来 ===== */
    lg("\n===== 只读勘察（不改任何字节）=====");

    for (int i = 0; i < N_DUMPS; i++) {
        unsigned long long va = to_runtime(DUMPS[i].addr);
        unsigned char buf[16];
        if (!inside_appfw(va, DUMPS[i].len)) {
            lg("[%2d] 0x%llx → 运行时 0x%llx 不在映射内，跳过", i + 1, DUMPS[i].addr, va);
            continue;
        }
        if (rd(fd, va, buf, DUMPS[i].len)) {
            lg("[%2d] 0x%llx 读取失败", i + 1, va);
            continue;
        }
        char h[40];
        hex(h, buf, DUMPS[i].len);
        /* 同时按 4 字节小端解释，便于对照表项 */
        unsigned long long w0 = 0, w1 = 0, w2 = 0, w3 = 0;
        if (DUMPS[i].len >= 16) {
            const unsigned char *b = buf;
            w0 = b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned long long)b[3] << 24);
            w1 = b[4] | (b[5] << 8) | (b[6] << 16) | ((unsigned long long)b[7] << 24);
            w2 = b[8] | (b[9] << 8) | (b[10] << 16) | ((unsigned long long)b[11] << 24);
            w3 = b[12] | (b[13] << 8) | (b[14] << 16) | ((unsigned long long)b[15] << 24);
        }
        lg("[%2d] 文件 0x%-8llx → 运行时 0x%-10llx  %s", i + 1, DUMPS[i].addr, va, h);
        lg("     %-38s  词: 0x%llx, 0x%llx, 0x%llx, 0x%llx",
           DUMPS[i].what, w0, w1, w2, w3);
    }
    lg("===== 勘察结束 =====\n");

    /* 空表 → 勘察完就结束 */
    if (N_PATCHES == 0) {
        lg("补丁表为空 —— 本次仅完成环境验证与只读勘察 ✓");
        close(fd);
        if (g_log) fclose(g_log);
        return 0;
    }

    /* 预检（地址一律先重定位） */
    int bad = 0;
    unsigned char cur[MAX_BYTES]; char hb[32], ha[32];
    for (int i = 0; i < N_PATCHES; i++) {
        unsigned long long va = to_runtime(PATCHES[i].addr);
        /* 安全锁：地址必须落在 appFw.so 映射范围内，否则一律拒绝 */
        if (!inside_appfw(va, PATCHES[i].len)) {
            lg("[%d] 0x%llx → 0x%llx 不在 appFw.so 映射范围内 —— 拒绝修改 ✗",
               i+1, PATCHES[i].addr, va);
            bad++;
            continue;
        }
        if (rd(fd, va, cur, PATCHES[i].len)) { lg("[%d] 读失败 @0x%llx", i+1, va); bad++; continue; }
        hex(hb, PATCHES[i].before, PATCHES[i].len); hex(ha, cur, PATCHES[i].len);
        if (memcmp(cur, PATCHES[i].before, PATCHES[i].len) == 0) {
            lg("[%d] 0x%llx OK（%s）", i+1, va, ha);
        } else {
            lg("[%d] 0x%llx 不符 期望=%s 实际=%s", i+1, va, hb, ha);
            bad++;
        }
    }
    lg("预检: %d/%d 通过", N_PATCHES - bad, N_PATCHES);
    if (bad) { lg("预检未通过，不写入 ✗"); close(fd); if (g_log) fclose(g_log); return 2; }
    if (g_dry_run) { lg("dry_run=1 —— 只预检，未写入 ✓"); close(fd); if (g_log) fclose(g_log); return 0; }

    /* 写入（地址一律先重定位） */
    for (int i = 0; i < N_PATCHES; i++) {
        unsigned long long va = to_runtime(PATCHES[i].addr);
        if (wr(fd, va, PATCHES[i].after, PATCHES[i].len)) {
            lg("[%d] 写失败 @0x%llx ✗ 开始回滚", i+1, va);
            goto rollback;
        }
        PATCHES[i].written = 1;
        if (rd(fd, va, cur, PATCHES[i].len) ||
            memcmp(cur, PATCHES[i].after, PATCHES[i].len) != 0) {
            hex(ha, cur, PATCHES[i].len);
            lg("[%d] 回读不符（%s）✗ 开始回滚", i+1, ha);
            goto rollback;
        }
        hex(ha, cur, PATCHES[i].len);
        lg("[%d] 0x%llx 写入并确认 %s ✓", i+1, va, ha);
    }
    lg("全部写入成功 ✓  共 %d 条", N_PATCHES);
    close(fd);
    if (g_log) fclose(g_log);
    return 0;

rollback:
    for (int i = N_PATCHES - 1; i >= 0; i--) {
        if (!PATCHES[i].written) continue;
        unsigned long long va = to_runtime(PATCHES[i].addr);
        wr(fd, va, PATCHES[i].before, PATCHES[i].len);
        if (rd(fd, va, cur, PATCHES[i].len) == 0 &&
            memcmp(cur, PATCHES[i].before, PATCHES[i].len) == 0)
            lg("  回滚 [%d] 0x%llx OK", i+1, va);
        else
            lg("  回滚 [%d] 0x%llx 失败 ⚠", i+1, va);
    }
    lg("已回滚 ✓");
    close(fd);
    if (g_log) fclose(g_log);
    return 3;
}

/* dlopen 时自动执行 */
__attribute__((constructor)) static void ram_payload_ctor(void) {
    ram_payload_entry();
}
