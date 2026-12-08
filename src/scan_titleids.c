/*
 * scan_titleids.c 鈥斺€?鍙锛氫紭鍏堟壂銆?19 鍊艰妭鐐规墍鍦ㄥ尯鍩熴€嶏紝鍐嶆壂鍏堕偦杩戝爢鍖? *   鐩爣锛氳彍鍗曟爣棰樻枃瀛?ID 0x1E1C6386(bracket) / 0x1E1C6C60(interval) / 0x1E008239(px)
 * 鍙锛氫粎 pread(/proc/self/mem)銆傚敮涓€鍐欏叆 /tmp/jiritsu/tmmc.jit锛坱mpfs锛夛紝鍓?4 瀛楄妭 0銆? * 绾︽潫锛氶潤鎬佺紦鍐?64KB锛涙渶澶?8 涓尯鍩熴€佹€婚噺 <= 64MB锛屼繚璇?dlopen 蹇€熻繑鍥炪€? */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define BUFSZ (64 * 1024)
#define MAXREG 24
#define MAX_SCAN (512ULL << 20)

static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[400]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}
static int fd = -1;
static int rd(unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}
static unsigned long long hexval(const char **pp) {
    unsigned long long v = 0; const char *p = *pp;
    for (;;) {
        int d = -1; char c = *p;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = v * 16 + (unsigned long long)d; p++;
    }
    *pp = p; return v;
}
static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r"); if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *p = line; unsigned long long lo = hexval(&p);
        if (!strstr(line, " 00000000 ")) { if (!base) base = lo; continue; }
        base = lo; break;
    }
    fclose(m); return base;
}

static const uint32_t KEYS[3] = { 0x1E1C6386u, 0x1E1C6C60u, 0x1E008239u };
static const char *KNAME[3] = { "bracket", "interval", "px_title" };
static int g_hits[3] = {0, 0, 0};
static unsigned char g_buf[BUFSZ];

static void dump_window(unsigned long long a) {
    for (int k = 0; k < 0x30; k += 16) {
        uint32_t w[4];
        if (rd(a + k, w, 16)) return;
        lg("        +%02X: %08X %08X %08X %08X", k, w[0], w[1], w[2], w[3]);
    }
}

static int scan_region(unsigned long long lo, unsigned long long hi, unsigned long long *scanned) {
    for (unsigned long long a = lo; a < hi; a += BUFSZ) {
        if (*scanned > MAX_SCAN) return 1;
        size_t n = BUFSZ;
        if (a + n > hi) n = (size_t)(hi - a);
        if (n < 8) break;
        if (rd(a, g_buf, n)) break;
        *scanned += n;
        for (size_t off = 0; off + 4 <= n; off += 4) {
            uint32_t v;
            memcpy(&v, g_buf + off, 4);
            for (int k = 0; k < 3; k++) {
                if (v != KEYS[k]) continue;
                if (g_hits[k] < 6) {
                    lg("HIT %s key=0x%08X at 0x%llx", KNAME[k], v, a + off);
                    dump_window((a + off) & ~0xFULL);
                }
                g_hits[k]++;
            }
        }
    }
    return 0;
}

int scantitle_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== scan_titleids start ===");

    unsigned long long base = find_base();
    unsigned long long arena = 0;
    FILE *memf = fopen("/proc/self/mem", "r");
    if (!memf) { lg("no mem"); if (g_out) fclose(g_out); return 1; }
    fd = fileno(memf);
    if (base) {
        uint64_t q0 = 0;
        if (pread(fd, &q0, 8, (off_t)(base + 0x048ABAC8ULL)) == 8) arena = q0;
    }
    lg("appFw base=0x%llx pid719value=0x%llx", base, arena);

    /* 鏀堕泦鍊欓€夊尯鍩?*/
    static unsigned long long rlo[MAXREG], rhi[MAXREG];
    static int rarena[MAXREG];
    int nr = 0, arena_idx = -1;
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) { lg("no maps"); if (g_out) fclose(g_out); return 1; }
    char line[512];
    while (fgets(line, sizeof line, m) && nr < MAXREG) {
        const char *p = line;
        unsigned long long lo = hexval(&p);
        if (*p != '-') continue;
        p++;
        unsigned long long hi = hexval(&p);
        if (hi <= lo) continue;
        if (*p == ' ') p++;
        if (!(p[0] == 'r' && p[3] == 'p')) continue;
        if (strchr(line, '/')) continue;
        int is_arena = (arena && arena >= lo && arena < hi);
        if (!is_arena) {
            unsigned long long d = (lo > arena) ? (lo - arena) : (arena - lo);
            if (!arena || d > (64ULL << 20)) continue;      /* 鍙 arena 闄勮繎 卤64MB */
        }
        rlo[nr] = lo; rhi[nr] = hi; rarena[nr] = is_arena;
        if (is_arena) arena_idx = nr;
        nr++;
    }
    fclose(m);
    lg("candidates=%d arena_idx=%d", nr, arena_idx);

    unsigned long long scanned = 0;
    /* 鍏堟壂 arena */
    if (arena_idx >= 0) {
        lg("scan ARENA 0x%llx..0x%llx size=0x%llx", rlo[arena_idx], rhi[arena_idx], rhi[arena_idx] - rlo[arena_idx]);
        scan_region(rlo[arena_idx], rhi[arena_idx], &scanned);
    }
    for (int i = 0; i < nr; i++) {
        if (i == arena_idx) continue;
        if (scanned > MAX_SCAN) break;
        lg("scan 0x%llx..0x%llx size=0x%llx", rlo[i], rhi[i], rhi[i] - rlo[i]);
        scan_region(rlo[i], rhi[i], &scanned);
    }

    lg("scanned=%lluKB hits bracket=%d interval=%d px_title=%d",
       scanned >> 10, g_hits[0], g_hits[1], g_hits[2]);
    lg("=== scan_titleids end ===");
    if (g_out) fclose(g_out);
    fclose(memf);
    return 0;
}

__attribute__((constructor)) static void scantitle_ctor(void) { scantitle_entry(); }

