/*
 * probe_diag.so -- 靶向诊断：单个扇区到底哪几个字节变了。
 *
 * 为什么需要
 *   probe_state 只告诉我们"这个扇区不一样"，但 16 字节通道装不下 512 字节。
 *   这里利用 AES-XTS 的性质：**一个明文块（16 B）的变化只影响对应的密文块**。
 *   所以只要报告"哪几个 16 字节块不同"，就能精确定位改动点。
 *
 * 16 字节回报
 *   [0]      0xAF=正常 / 0xE1=打不开
 *   [1]      不同的 16 字节块数量（0..32）
 *   [2..5]   块位图（32 bit，小端；bit k = 第 k 个 16 B 块不同）
 *   [6..7]   第一个不同字节在扇区内的偏移（u16 LE）
 *   [8]      该字节实测值
 *   [9]      该字节期望值
 *   [10]     不同的字节总数
 *   [11..15] 保留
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

#include "diag_assets.h"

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

    i64 n = pread64(fd, buf, 512, (u64)DIAG_SECTOR * 512ull);
    if (n != 512) { summary[0] = 0xE2; cls(fd); emit(); return; }

    u32 mask = 0, nblk = 0, nbyte = 0;
    u16 first_off = 0xFFFF;
    u8 first_act = 0, first_exp = 0;

    for (u32 b = 0; b < 32; b++) {
        u8 blk_diff = 0;
        for (u32 k = 0; k < 16; k++) {
            u32 idx = b * 16 + k;
            if (buf[idx] != diag_expect[idx]) {
                blk_diff = 1;
                nbyte++;
                if (first_off == 0xFFFF) {
                    first_off = (u16)idx;
                    first_act = buf[idx];
                    first_exp = diag_expect[idx];
                }
            }
        }
        if (blk_diff) { mask |= (1u << b); nblk++; }
    }

    summary[0] = 0xAF;
    summary[1] = (u8)nblk;
    summary[2] = (u8)(mask & 0xFF);
    summary[3] = (u8)((mask >> 8) & 0xFF);
    summary[4] = (u8)((mask >> 16) & 0xFF);
    summary[5] = (u8)((mask >> 24) & 0xFF);
    summary[6] = (u8)(first_off & 0xFF);
    summary[7] = (u8)((first_off >> 8) & 0xFF);
    summary[8] = first_act;
    summary[9] = first_exp;
    summary[10] = (u8)(nbyte > 255 ? 255 : nbyte);

    cls(fd);
    emit();
}
