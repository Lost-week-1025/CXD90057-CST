/*
 * probe_baseline.so -- 只读诊断：把 22 个扇区逐个分类成 BEFORE / AFTER / OTHER。
 *
 * 零风险：只 open(O_RDONLY) + pread64。
 *
 * 用途
 *   * 写之前：确认全部是 BEFORE（= 12-03 状态），才允许写
 *   * 写之后：确认全部是 AFTER（= 基线）
 *   * 写到一半掉线后：看哪些已 AFTER、哪些还 BEFORE（直接续写即可）
 *
 * 16 字节回报
 *   [0]  0xAF=正常 / 0xE1=打不开
 *   [1]  BEFORE 数量
 *   [2]  AFTER  数量
 *   [3]  OTHER  数量
 *   [4..6]   BEFORE 位图（24 bit，小端；bit i = 第 i 个扇区是 BEFORE）
 *   [7..9]   AFTER  位图
 *   [10..12] OTHER  位图
 *   [13..15] 保留
 */
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef unsigned long long u64;
typedef long long      i64;

static i64 sc(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f)
{
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory");
    return x0;
}

#define SYS_OPENAT   56
#define SYS_CLOSE    57
#define SYS_WRITE    64
#define SYS_PREAD64  67
#define SYS_FSYNC    82

#define AT_FDCWD   (-100)
#define O_RDONLY   0
#define O_WRONLY   1
#define O_CREAT    64
#define O_TRUNC    512

#include "probe_assets.h"

static i64 opn(const char *p, i64 flags)
{
    return sc(SYS_OPENAT, AT_FDCWD, (i64)p, flags, 0600, 0, 0);
}
static i64 pread64(i64 fd, void *p, u64 n, u64 off) { return sc(SYS_PREAD64, fd, (i64)p, (i64)n, (i64)off, 0, 0); }
static i64 wri(i64 fd, const void *p, u64 n) { return sc(SYS_WRITE, fd, (i64)p, (i64)n, 0, 0, 0); }
static void cls(i64 fd) { if (fd >= 0) sc(SYS_CLOSE, fd, 0, 0, 0, 0, 0); }
static void fsy(i64 fd) { if (fd >= 0) sc(SYS_FSYNC, fd, 0, 0, 0, 0, 0); }

__attribute__((visibility("hidden"))) void *memcpy(void *d, const void *s, unsigned long n)
{
    volatile u8 *to = d; const volatile u8 *from = s;
    for (unsigned long i = 0; i < n; i++) to[i] = from[i];
    return d;
}
__attribute__((visibility("hidden"))) void *memset(void *d, int v, unsigned long n)
{
    volatile u8 *to = d;
    for (unsigned long i = 0; i < n; i++) to[i] = (u8)v;
    return d;
}

static u8 summary[16];
static u8 buf[512];

static u8 same_as(const u8 *a, const u8 *b)
{
    for (u32 k = 0; k < 512; k++) if (a[k] != b[k]) return 0;
    return 1;
}

static void emit(void)
{
    i64 res = opn("/tmp/jiritsu/tmmc.jit", O_WRONLY | O_CREAT | O_TRUNC);
    if (res < 0) return;
    u8 record[8 + 16];
    for (u32 i = 0; i < 8; i++) record[i] = 0;
    for (u32 i = 0; i < 16; i++) record[8 + i] = summary[i];
    u32 at = 0;
    while (at < sizeof(record)) {
        i64 w = wri(res, record + at, sizeof(record) - at);
        if (w <= 0) break;
        at += (u32)w;
    }
    fsy(res);
    cls(res);
}

__attribute__((visibility("default"))) void _init(void)
{
    for (u32 i = 0; i < 16; i++) summary[i] = 0;

    i64 fd = opn("/dev/nflasha", O_RDONLY);
    if (fd < 0) { summary[0] = 0xE1; emit(); return; }

    u32 before = 0, after = 0, other = 0;
    u32 mb_before = 0, mb_after = 0, mb_other = 0;

    for (u32 i = 0; i < PATCH_SECTOR_COUNT; i++) {
        i64 n = pread64(fd, buf, 512, (u64)patch_sectors[i] * 512ull);
        if (n == 512 && same_as(buf, patch_before[i])) {
            before++; mb_before |= (1u << i);
        } else if (n == 512 && same_as(buf, patch_after[i])) {
            after++;  mb_after  |= (1u << i);
        } else {
            other++;  mb_other  |= (1u << i);
        }
    }

    summary[1] = (u8)before;
    summary[2] = (u8)after;
    summary[3] = (u8)other;
    summary[4] = (u8)(mb_before & 0xFF);
    summary[5] = (u8)((mb_before >> 8) & 0xFF);
    summary[6] = (u8)((mb_before >> 16) & 0xFF);
    summary[7] = (u8)(mb_after & 0xFF);
    summary[8] = (u8)((mb_after >> 8) & 0xFF);
    summary[9] = (u8)((mb_after >> 16) & 0xFF);
    summary[10] = (u8)(mb_other & 0xFF);
    summary[11] = (u8)((mb_other >> 8) & 0xFF);
    summary[12] = (u8)((mb_other >> 16) & 0xFF);
    summary[0] = 0xAF;
    cls(fd);
    emit();
}
