/*
 * probe_diff.so -- 差分位图探测原语（只读）。
 *
 * 一次投递可以核查最多 128 个扇区，用 16 字节回报一张位图：
 *   bit i = 0 → 第 i 个扇区的 CRC32 与预期一致
 *   bit i = 1 → 不一致（需要关注）
 *
 * 用途（用户提出的"比较式修改"的核心原语）
 *   ① 宿主从"怀疑区域"里挑一批扇区，算出参考 CRC32 嵌进来
 *   ② 投递本载荷
 *   ③ 看位图：哪一位是 1，就知道哪里变了
 *   ④ 在变了的那个扇区附近再挑一批更细的块，重复
 *   —— 这就是"不断投送只读载荷、逐步逼近"的循环
 *
 * 16 字节回报
 *   [0]      0xAF=正常 / 0xE1=打不开
 *   [1]      参与核查的扇区数
 *   [2]      不一致的扇区数
 *   [3]      首个不一致的下标（0xFF = 全部一致）
 *   [4..7]   首个不一致的扇区号（u32 LE）
 *   [8..15]  128 位位图（bit i，i<64 在 [8..15] 的低半，小端）
 *
 * 注意：位图 128 位但回报只有 8 字节，所以只回传前 64 位；
 *       若第一个不一致在下标 ≥64，[3] 仍会给出正确下标，宿主可据此换批。
 */
typedef unsigned char  u8;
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

#include "diff_assets.h"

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

/* CRC32（IEEE 802.3，poly 0xEDB88320，无表版；载荷只需要 64 KiB，速度够） */
static u32 crc32(const u8 *p, u32 n)
{
    u32 c = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        c ^= p[i];
        for (u32 k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (u32)(-(i64)(c & 1)));
    }
    return c ^ 0xFFFFFFFFu;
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
    summary[3] = 0xFF;

    i64 fd = opn("/dev/nflasha", O_RDONLY);
    if (fd < 0) { summary[0] = 0xE1; emit(); return; }

    u32 nmatch = 0, ndiff = 0;
    u64 bitmap = 0;

    for (u32 i = 0; i < DIFF_SECTOR_COUNT; i++) {
        i64 n = pread64(fd, buf, 512, (u64)diff_sectors[i] * 512ull);
        u32 got = (n == 512) ? crc32(buf, 512) : 0xDEADBEEFu;
        if (got == diff_crc[i]) {
            nmatch++;
        } else {
            ndiff++;
            if (i < 64) bitmap |= (1ull << i);
            if (summary[3] == 0xFF) {
                summary[3] = (u8)i;
                u32 s = diff_sectors[i];
                for (u32 k = 0; k < 4; k++) summary[4 + k] = (u8)(s >> (8 * k));
            }
        }
    }

    summary[1] = (u8)DIFF_SECTOR_COUNT;
    summary[2] = (u8)(ndiff > 255 ? 255 : ndiff);
    for (u32 k = 0; k < 8; k++) summary[8 + k] = (u8)(bitmap >> (8 * k));
    summary[0] = 0xAF;

    cls(fd);
    emit();
}
