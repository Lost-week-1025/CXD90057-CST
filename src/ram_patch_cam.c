/*
 * ram_patch_cam.c —— 相机端 RAM 补丁工具（独立、无依赖）
 *
 * 语义与 Powerful 的 fl23_commit_words 一致：
 *   预检(全部) → 写入 → 回读确认 → 失败则回滚已确认部分
 *
 * 通道：/proc/<pid>/mem（pread/pwrite），需要 root 或同用户 + 放宽的 YAMA
 *
 * 编译（任一 aarch64 工具链）：
 *   aarch64-linux-gnu-gcc -O2 -static -o ram_patch_cam ram_patch_cam.c
 *
 * 用法（在相机上）：
 *   ./ram_patch_cam <pid> <table.txt> --check     只预检
 *   ./ram_patch_cam <pid> <table.txt> --apply     预检+写入+回读
 *   ./ram_patch_cam <pid> <table.txt> --rollback  回滚
 *
 * 表格式（文本，每行一条，等长十六进制）：
 *   # addr        before    after
 *   0x039D8391    00        01
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_ENTRIES 512
#define MAX_BYTES   16

struct entry {
    unsigned long long addr;
    unsigned char before[MAX_BYTES];
    unsigned char after[MAX_BYTES];
    unsigned len;
    int written;
};

static struct entry ents[MAX_ENTRIES];
static int n_ents = 0;
static int mem_fd = -1;

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex(const char *s, unsigned char *out, int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        int hi = hexval(s[0]);
        int lo = s[1] ? hexval(s[1]) : -1;
        if (hi < 0 || lo < 0) return -1;
        out[n++] = (unsigned char)((hi << 4) | lo);
        s += 2;
    }
    return n;
}

static int load_table(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "打不开表: %s\n", path); return -1; }
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || !*p) continue;
        char addr_s[64] = {0}, before_s[128] = {0}, after_s[128] = {0};
        if (sscanf(p, "%63s %127s %127s", addr_s, before_s, after_s) != 3) continue;
        if (n_ents >= MAX_ENTRIES) { fprintf(stderr, "条目过多\n"); fclose(f); return -1; }
        struct entry *e = &ents[n_ents];
        memset(e, 0, sizeof *e);
        e->addr = strtoull(addr_s, NULL, 16);
        int nb = parse_hex(before_s, e->before, MAX_BYTES);
        int na = parse_hex(after_s, e->after, MAX_BYTES);
        if (nb <= 0 || nb != na) {
            fprintf(stderr, "第 %d 条格式错误或长度不符\n", n_ents + 1);
            fclose(f);
            return -1;
        }
        e->len = (unsigned)nb;
        n_ents++;
    }
    fclose(f);
    if (!n_ents) { fprintf(stderr, "表为空\n"); return -1; }
    /* 按地址升序（写入顺序必须确定） */
    for (int i = 1; i < n_ents; i++) {
        struct entry k = ents[i];
        int j = i - 1;
        while (j >= 0 && ents[j].addr > k.addr) { ents[j + 1] = ents[j]; j--; }
        ents[j + 1] = k;
    }
    return 0;
}

static int rd(unsigned long long addr, unsigned char *buf, unsigned len) {
    ssize_t n = pread(mem_fd, buf, len, (off_t)addr);
    if (n != (ssize_t)len) {
        fprintf(stderr, "读失败 @0x%llx (%zd/%u, errno=%d)\n", addr, n, len, errno);
        return -1;
    }
    return 0;
}

static int wr(unsigned long long addr, const unsigned char *buf, unsigned len) {
    ssize_t n = pwrite(mem_fd, buf, len, (off_t)addr);
    if (n != (ssize_t)len) {
        fprintf(stderr, "写失败 @0x%llx (%zd/%u, errno=%d)\n", addr, n, len, errno);
        return -1;
    }
    return 0;
}

static int do_check(void) {
    int bad = 0;
    printf("预检: %d 条\n", n_ents);
    for (int i = 0; i < n_ents; i++) {
        unsigned char cur[MAX_BYTES];
        if (rd(ents[i].addr, cur, ents[i].len)) return -1;
        int ok = memcmp(cur, ents[i].before, ents[i].len) == 0;
        if (!ok) bad++;
        printf("  [%3d] 0x%llx  %s  期望 ", i + 1, ents[i].addr, ok ? "OK  " : "不符");
        for (unsigned k = 0; k < ents[i].len; k++) printf("%02x", ents[i].before[k]);
        printf("  实际 ");
        for (unsigned k = 0; k < ents[i].len; k++) printf("%02x", cur[k]);
        printf("\n");
    }
    printf("\n结果: %d/%d 通过\n", n_ents - bad, n_ents);
    return bad == 0 ? 0 : 2;
}

static int do_rollback(void) {
    int restored = 0;
    for (int i = n_ents - 1; i >= 0; i--) {
        unsigned char cur[MAX_BYTES];
        if (rd(ents[i].addr, cur, ents[i].len)) return -1;
        if (memcmp(cur, ents[i].after, ents[i].len) == 0) {
            if (wr(ents[i].addr, ents[i].before, ents[i].len)) return -1;
            unsigned char back[MAX_BYTES];
            if (rd(ents[i].addr, back, ents[i].len)) return -1;
            int ok = memcmp(back, ents[i].before, ents[i].len) == 0;
            printf("  [%3d] 0x%llx  已还原 %s\n", i + 1, ents[i].addr, ok ? "OK" : "✗");
            if (ok) restored++;
        } else if (memcmp(cur, ents[i].before, ents[i].len) == 0) {
            printf("  [%3d] 0x%llx  本来就是原值\n", i + 1, ents[i].addr);
        } else {
            printf("  [%3d] 0x%llx  ⚠ 内容异常，跳过\n", i + 1, ents[i].addr);
        }
    }
    printf("\n回滚完成，已还原 %d 条\n", restored);
    return 0;
}

static int do_apply(void) {
    if (do_check() != 0) { printf("\n预检未通过，未写入任何字节\n"); return 2; }
    printf("\n写入:\n");
    for (int i = 0; i < n_ents; i++) {
        if (wr(ents[i].addr, ents[i].after, ents[i].len)) goto rollback;
        ents[i].written = 1;
        unsigned char back[MAX_BYTES];
        if (rd(ents[i].addr, back, ents[i].len)) goto rollback;
        if (memcmp(back, ents[i].after, ents[i].len) != 0) {
            printf("  [%3d] 0x%llx  回读不符\n", i + 1, ents[i].addr);
            goto rollback;
        }
        printf("  [%3d] 0x%llx  写入并确认 OK\n", i + 1, ents[i].addr);
    }
    printf("\n全部写入并校验通过 ✓ （%d 条）\n", n_ents);
    return 0;
rollback:
    printf("\n写入失败，开始回滚…\n");
    do_rollback();
    return 3;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "用法: %s <pid> <table.txt> --check|--apply|--rollback\n", argv[0]);
        return 1;
    }
    long pid = atol(argv[1]);
    if (pid <= 0) { fprintf(stderr, "pid 无效\n"); return 1; }
    if (load_table(argv[2])) return 1;

    char path[64];
    snprintf(path, sizeof path, "/proc/%ld/mem", pid);
    mem_fd = open(path, O_RDWR);
    if (mem_fd < 0) { fprintf(stderr, "打不开 %s: %s\n", path, strerror(errno)); return 1; }

    /* 快速自检：读目标进程的第一条地址，验证通道可用 */
    unsigned char probe[1];
    if (rd(ents[0].addr, probe, 1)) {
        fprintf(stderr, "通道不可用（需要 root 或放宽 ptrace_scope）\n");
        return 1;
    }

    int rc;
    if (!strcmp(argv[3], "--check"))         rc = do_check();
    else if (!strcmp(argv[3], "--apply"))    rc = do_apply();
    else if (!strcmp(argv[3], "--rollback")) rc = do_rollback();
    else { fprintf(stderr, "未知动作: %s\n", argv[3]); rc = 1; }

    close(mem_fd);
    return rc;
}
