/*
 * read_ui.c —— 只读：找 view 对象实例（vtable = appFw+0x4AFAC98），并尝试反推 manager
 * 只在 appFw 的 .bss 里扫（base+0x54F6DA8，长度 0xF3F1E18），上限 160MB，1MB 分块。
 * 只读：仅 pread(/proc/self/mem)。唯一写入 /tmp/jiritsu/tmmc.jit（tmpfs），前 4 字节 0。
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define BSS_OFF  0x54F6DA8ULL
#define BSS_LEN  0xF3F1E18ULL
#define MAX_SCAN (160ULL << 20)
#define CHUNK    (1u << 20)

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
static void dump(unsigned long long a, int bytes, const char *tag) {
    lg("");
    lg("---- %s @0x%llx ----", tag, a);
    for (int o = 0; o < bytes; o += 8) {
        uint64_t v = 0;
        if (rd(a + o, &v, 8)) { lg("  +%03X <fail>", o); break; }
        lg("  +%03X: %016llx", o, (unsigned long long)v);
    }
}

static unsigned char buf[CHUNK];

int readui_entry(void) {
    g_out = fopen(OUT_PATH, "w");
    if (g_out) { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }
    lg("=== read_ui start ===");
    unsigned long long base = find_base();
    lg("appFw base=0x%llx", base);
    if (!base) { if (g_out) fclose(g_out); return 1; }
    FILE *mf = fopen("/proc/self/mem", "r");
    if (!mf) { lg("no mem"); if (g_out) fclose(g_out); return 1; }
    fd = fileno(mf);

    unsigned long long view_vt = base + 0x4AFAC98ULL;
    unsigned long long bss = base + BSS_OFF;
    lg("target view vtable=0x%llx  bss=0x%llx len=0x%llx", view_vt, bss, (unsigned long long)BSS_LEN);

    unsigned long long found[8];
    int nf = 0;
    unsigned long long scanned = 0;
    for (unsigned long long off = 0; off < BSS_LEN && nf < 8; off += CHUNK) {
        if (scanned > MAX_SCAN) { lg("cap reached at off=0x%llx", off); break; }
        size_t n = CHUNK;
        if (off + n > BSS_LEN) n = (size_t)(BSS_LEN - off);
        if (rd(bss + off, buf, n)) { lg("read fail at off=0x%llx", off); break; }
        scanned += n;
        for (size_t k = 0; k + 8 <= n; k += 8) {
            uint64_t v;
            memcpy(&v, buf + k, 8);
            if (v == view_vt) {
                if (nf < 8) found[nf] = bss + off + k;
                nf++;
            }
        }
    }
    lg("scanned=%lluMB  view_vt matches=%d", scanned >> 20, nf);
    for (int i = 0; i < nf && i < 4; i++) {
        unsigned long long obj = found[i] - 0;   /* 该地址存着 vtable 指针 → 对象起点 */
        lg("");
        lg("candidate view object @0x%llx", obj);
        dump(obj, 0x120, "view");
    }

    /* 反推 manager：bss 里某处 qword == view 对象地址，该处 -0x28 即 manager */
    if (nf > 0) {
        unsigned long long target = found[0];
        lg("");
        lg("scanning bss for qword==0x%llx (manager+0x28)", target);
        unsigned long long scanned2 = 0;
        int hit = 0;
        for (unsigned long long off = 0; off < BSS_LEN && hit < 4; off += CHUNK) {
            if (scanned2 > MAX_SCAN) { lg("cap2 reached"); break; }
            size_t n = CHUNK;
            if (off + n > BSS_LEN) n = (size_t)(BSS_LEN - off);
            if (rd(bss + off, buf, n)) break;
            scanned2 += n;
            for (size_t k = 0; k + 8 <= n; k += 8) {
                uint64_t v;
                memcpy(&v, buf + k, 8);
                if (v == target) {
                    unsigned long long mgr = bss + off + k - 0x28;
                    lg("  hit @0x%llx -> manager 0x%llx", bss + off + k, mgr);
                    dump(mgr, 0x200, "manager");
                    hit++;
                    if (hit >= 2) break;
                }
            }
        }
        lg("manager candidates=%d scanned=%lluMB", hit, scanned2 >> 20);
    }

    fclose(mf);
    lg("=== read_ui end ===");
    if (g_out) fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void readui_ctor(void) { readui_entry(); }
