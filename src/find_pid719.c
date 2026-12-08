/*
 * find_pid719.c 鈥斺€?鍙锛氬湪 UI 鍏ㄥ眬鍖?base+0x54F8000 璧?4MB 鍐咃紝鎵惧紩鐢?pid719 鐨勫湴鏂? *   鐩爣鍊硷細descriptor 琛屽湴鍧€ base+0x48AE7B8銆?19 鐨勫€兼Ы鎸囬拡銆乽32 0x2CF
 * 鍙锛氫粎 pread銆傚敮涓€鍐欏叆 /tmp/jiritsu/tmmc.jit锛坱mpfs锛夛紝鍓?4 瀛楄妭 0銆? */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define WIN_OFF 0x54F8000ULL
#define WIN_LEN 0x800000ULL

static FILE *g_out = NULL;
static void lg(const char *fmt, ...) {
    char buf[400]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (g_out) { fputs(buf, g_out); fputc('\n', g_out); fflush(g_out); }
}
static int fd = -1;
static int rd(unsigned long long a, void *b, size_t n) {
    return pread(fd, b, n, (off_t)a) == (ssize_t)n ? 0 : -1;
}
static unsigned long long find_base(void) {
    FILE *m = fopen("/proc/self/maps", "r"); if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        const char *p = line; unsigned long long lo = 0;
        for (; p < line + 32 && *p && *p != '-'; p++) {
            int v; char c = *p;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else break;
            lo = lo * 16 + (unsigned long long)v;
        }
        if (!strstr(line, " 00000000 ")) { if (!base) base = lo; continue; }
        base = lo; break;
    }
    fclose(m); return base;
}

static unsigned char buf[0x100000];

int find719_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== find_pid719 start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long row = base + 0x48ABAC8ULL;   /* 719 行锚点 */
    uint64_t slot0 = 0, slot1 = 0;
    rd(row, &slot0, 8); rd(row + 8, &slot1, 8);
    lg("desc row(719) @0x%llx : slot0=0x%llx slot1=0x%llx", row, (unsigned long long)slot0, (unsigned long long)slot1);

    unsigned long long win = base + WIN_OFF;
    int n = 0;
    for (unsigned long long off = 0; off < WIN_LEN; off += sizeof buf) {
        size_t len = sizeof buf;
        if (off + len > WIN_LEN) len = (size_t)(WIN_LEN - off);
        if (rd(win + off, buf, len)) { lg("read fail off=0x%llx", off); break; }
        for (size_t k = 0; k + 8 <= len; k += 8) {
            uint64_t v;
            memcpy(&v, buf + k, 8);
            int hit = 0;
            const char *what = "";
            if (v == row) { hit = 1; what = "desc_row"; }
            else if (slot0 && v == slot0) { hit = 1; what = "slot0_ptr"; }
            else if ((v & 0xFFFFFFFFu) == 0x2CF) { hit = 1; what = "u32_719"; }
            else if ((v >> 32) == 0x2CF) { hit = 1; what = "u32_719_hi"; }
            if (hit) {
                unsigned long long a = win + off + k;
                lg("");
                lg("HIT %s at 0x%llx (base+0x%llx)", what, a, a - base);
                for (int j = -2; j <= 3; j++) {
                    uint64_t w = 0;
                    if (rd(a + j * 8, &w, 8) == 0)
                        lg("    %+d: 0x%016llx", j, (unsigned long long)w);
                }
                n++;
                if (n >= 24) { lg("... stop"); goto done; }
            }
        }
    }
done:
    lg("hits=%d", n);
    fclose(mf);
    lg("=== find_pid719 end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void find719_ctor(void) { find719_entry(); }

