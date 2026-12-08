/* recon_storage.c -- READ-ONLY storage / crypto / widget-instance probe.
 *
 * Questions answered in one shot:
 *   1. Which partition backs /setting ?            (/proc/mounts device + statvfs)
 *   2. Is there a kernel crypto layer ?            (/proc/crypto)
 *   3. Does the OS see nflasha4 / nflasha5 plain ? (ext2 magic, "WBI2")
 *   4. Where is view_histogram in memory ?         (vptr scan)
 *
 * glibc budget: the camera runs a 2.17-era libc, so this file deliberately
 * avoids stat()/fstat()/sscanf() (they pull GLIBC_2.33 / __isoc23_*).
 *
 * No writes of any kind.  Output only to /tmp/jiritsu/tmmc.jit (tmpfs).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/statvfs.h>

#define OUT_PATH "/tmp/jiritsu/tmmc.jit"
#define CHUNK    (64 * 1024)
#define SCAN_CAP (384ULL * 1024 * 1024)

/* The vptr scan walks up to 384 MB and is too slow for the service's reply
 * window: the SET_FILE reply then never arrives in time and the host sees a
 * bogus sequence.  Keep the code, but off by default; run it from a separate
 * bounded payload instead. */
#define ENABLE_VPTR_SCAN 0

static const struct { unsigned long long va; const char *what; } VP[] = {
    { 0x049FECE0ULL, "view_histogram" },
    { 0x049FEE80ULL, "view_histogram_data" },
    { 0x04C718F0ULL, "scr7146_0002_histogram_presenter" },
};

static FILE *g_out;
static void lg(const char *fmt, ...)
{
    char b[512];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (g_out) { fputs(b, g_out); fputc('\n', g_out); fflush(g_out); }
}

/* manual hex parse: no sscanf (glibc 2.38 __isoc23_sscanf) */
static const char *parse_hex(const char *p, unsigned long long *out)
{
    unsigned long long v = 0; int any = 0;
    for (;;) {
        char c = *p; int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = v * 16 + (unsigned)d; any = 1; p++;
    }
    if (!any) return 0;
    *out = v; return p;
}

static unsigned long long find_base(void)
{
    FILE *m = fopen("/proc/self/maps", "r");
    if (!m) return 0;
    char line[512]; unsigned long long base = 0;
    while (fgets(line, sizeof line, m)) {
        if (!strstr(line, "appFw")) continue;
        unsigned long long lo = 0;
        if (!parse_hex(line, &lo)) continue;
        if (!strstr(line, " 00000000 ")) { if (!base) base = lo; continue; }
        base = lo; break;
    }
    fclose(m); return base;
}

/* split on spaces in-place; returns field count, fills up to max */
static int split_fields(char *s, char **out, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ') s++;
        if (!*s) break;
        out[n++] = s;
        while (*s && *s != ' ') s++;
        if (*s) *s++ = 0;
    }
    return n;
}

/* ---------- 1. /setting backing device (via /proc/mounts, no stat) ---------- */
static void probe_setting(void)
{
    lg("");
    lg("=== 1. /setting ===");

    FILE *f = fopen("/proc/mounts", "r");
    if (!f) { lg("  open /proc/mounts FAILED errno=%d", errno); return; }

    char line[512]; char *fd_[8];
    char dev[128] = {0}, mp[128] = {0}, fst[64] = {0}, bestdev[128] = {0}, bestmp[128] = {0}, bestfst[64] = {0};
    size_t bestlen = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        char tmp[512]; strncpy(tmp, line, sizeof tmp - 1); tmp[sizeof tmp - 1] = 0;
        int n = split_fields(tmp, fd_, 8);
        if (n < 3) continue;
        strncpy(dev, fd_[0], sizeof dev - 1);  dev[sizeof dev - 1] = 0;
        strncpy(mp,  fd_[1], sizeof mp - 1);   mp[sizeof mp - 1] = 0;
        strncpy(fst, fd_[2], sizeof fst - 1);  fst[sizeof fst - 1] = 0;
        /* longest mountpoint that prefixes /setting */
        if (!strncmp("/setting", mp, strlen(mp)) && strlen(mp) >= bestlen) {
            bestlen = strlen(mp);
            strncpy(bestdev, dev, sizeof bestdev - 1); bestdev[sizeof bestdev - 1] = 0;
            strncpy(bestmp,  mp,  sizeof bestmp - 1);  bestmp[sizeof bestmp - 1] = 0;
            strncpy(bestfst, fst, sizeof bestfst - 1); bestfst[sizeof bestfst - 1] = 0;
        }
    }
    fclose(f);

    if (bestlen)
        lg("  mounted at %s  dev=%s  fstype=%s", bestmp, bestdev, bestfst);
    else
        lg("  no mount point prefixes /setting (may live on the fs mounted at /)");

    struct statvfs vfs;
    if (statvfs("/setting", &vfs) == 0) {
        unsigned long long fr = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
        unsigned long long tot = (unsigned long long)vfs.f_blocks * vfs.f_frsize;
        lg("  statvfs total=%llu B  free=%llu B (%.2f MB)", tot, fr, fr / 1048576.0);
        lg("  FL23 carrier 952,468 B -> %s", fr > 952468ULL * 2 ? "FITS" : "DOES NOT FIT");
    } else {
        lg("  statvfs FAILED errno=%d", errno);
    }

    int fd = open("/setting/fl23", O_RDONLY);
    if (fd < 0) lg("  /setting/fl23 absent (errno=%d)", errno);
    else { lg("  /setting/fl23 EXISTS"); close(fd); }
}

/* ---------- 2. mounts ---------- */
static void probe_mounts(void)
{
    lg("");
    lg("=== 2. /proc/mounts (relevant) ===");
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) { lg("  open FAILED errno=%d", errno); return; }
    char line[512]; int n = 0, shown = 0;
    while (fgets(line, sizeof line, f)) {
        n++;
        if (strstr(line, "setting") || strstr(line, "nflasha") ||
            strstr(line, "appli") || strstr(line, "share") ||
            strstr(line, "cp\b") || strstr(line, "tmpfs") || strstr(line, "/ ")) {
            line[strcspn(line, "\n")] = 0;
            lg("  %s", line);
            if (++shown > 30) { lg("  ... truncated"); break; }
        }
    }
    fclose(f);
    lg("  total lines = %d, shown = %d", n, shown);
}

/* ---------- 3. crypto ---------- */
static void probe_crypto(void)
{
    lg("");
    lg("=== 3. /proc/crypto ===");
    FILE *f = fopen("/proc/crypto", "r");
    if (!f) { lg("  open FAILED errno=%d", errno); return; }
    char line[256]; int n = 0, xts = 0, aes = 0, cbc = 0, essiv = 0, fscrypt = 0;
    char fx[160] = {0};
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "name", 4)) n++;
        if (strstr(line, "xts")) { xts++; if (!fx[0]) { strncpy(fx, line, sizeof fx - 1); fx[sizeof fx - 1] = 0; fx[strcspn(fx, "\n")] = 0; } }
        if (strstr(line, "aes")) aes++;
        if (strstr(line, "cbc")) cbc++;
        if (strstr(line, "essiv")) essiv++;
        if (strstr(line, "fscrypt")) fscrypt++;
    }
    fclose(f);
    lg("  algorithms=%d hits: xts=%d aes=%d cbc=%d essiv=%d fscrypt=%d", n, xts, aes, cbc, essiv, fscrypt);
    if (fx[0]) lg("  first xts: %s", fx);
}

/* ---------- 4. partitions ---------- */
static void probe_partitions(void)
{
    lg("");
    lg("=== 4. /proc/partitions ===");
    FILE *f = fopen("/proc/partitions", "r");
    if (!f) { lg("  open FAILED errno=%d", errno); return; }
    char line[256]; int n = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        lg("  %s", line);
        if (++n > 40) { lg("  ... truncated"); break; }
    }
    fclose(f);
}

/* ---------- 5. raw device plaintext ---------- */
static void probe_dev(const char *path, int want_ext2, int want_wbi)
{
    lg("");
    lg("=== 5. %s ===", path);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { lg("  open FAILED errno=%d (%s)", errno, strerror(errno)); return; }
    static unsigned char b[8192];
    ssize_t n = pread(fd, b, sizeof b, 0);
    if (n <= 0) { lg("  pread FAILED n=%d errno=%d", (int)n, errno); close(fd); return; }
    lg("  read %d bytes", (int)n);
    char asc[40]; int k;
    for (k = 0; k < 32 && k < n; k++) asc[k] = (b[k] >= 32 && b[k] < 127) ? (char)b[k] : '.';
    asc[k] = 0;
    lg("  head: %s", asc);
    if (want_wbi) {
        int is = (n >= 4 && b[0] == 'W' && b[1] == 'B' && b[2] == 'I' && b[3] == '2');
        lg("  WBI2 magic: %s", is ? "PRESENT -> OS sees plaintext" : "ABSENT -> NOT plaintext");
        if (is) {
            unsigned sec = (unsigned)b[8] | ((unsigned)b[9] << 8) | ((unsigned)b[10] << 16) | ((unsigned)b[11] << 24);
            unsigned ssz = (unsigned)b[0x28] | ((unsigned)b[0x29] << 8) | ((unsigned)b[0x2a] << 16) | ((unsigned)b[0x2b] << 24);
            lg("  sections=%u sector_size=%u", sec, ssz);
        }
    }
    if (want_ext2 && n >= 1082) {
        unsigned m = (unsigned)b[1024 + 56] | ((unsigned)b[1024 + 57] << 8);
        lg("  ext2 magic = %#06x -> %s", m, m == 0xEF53 ? "EXT2/3/4" : "not ext2");
        if (m == 0xEF53) {
            unsigned blocks = (unsigned)b[1028] | ((unsigned)b[1029] << 8) | ((unsigned)b[1030] << 16) | ((unsigned)b[1031] << 24);
            unsigned freeb  = (unsigned)b[1036] | ((unsigned)b[1037] << 8) | ((unsigned)b[1038] << 16) | ((unsigned)b[1039] << 24);
            unsigned bs = 1024u << (unsigned)(b[1048] | (b[1049] << 8));
            lg("  blocks=%u free=%u bs=%u -> free %.2f MB", blocks, freeb, bs, (double)freeb * bs / 1048576.0);
        }
    }
    close(fd);
}

/* ---------- 6. vptr scan ---------- */
static void scan_vptr(unsigned long long base)
{
    lg("");
    lg("=== 6. vptr scan ===");
    if (!base) { lg("  no base, skipped"); return; }
    unsigned long long want[3]; int hits[3] = {0,0,0};
    for (int i = 0; i < 3; i++) want[i] = base + VP[i].va;

    FILE *m = fopen("/proc/self/maps", "r");
    FILE *mem = fopen("/proc/self/mem", "r");
    if (!m || !mem) { lg("  open maps/mem FAILED"); if (m) fclose(m); if (mem) fclose(m); return; }
    int memfd = fileno(mem);

    static unsigned char buf[CHUNK];
    char line[512];
    unsigned long long scanned = 0; int regions = 0;

    while (fgets(line, sizeof line, m)) {
        unsigned long long lo = 0, hi = 0;
        const char *p = parse_hex(line, &lo);
        if (!p || *p != '-') continue;
        p = parse_hex(p + 1, &hi);
        if (!p || *p != ' ') continue;
        p++;
        if (p[0] != 'r' || p[1] != 'w') continue;
        if (strstr(line, "/dev/")) continue;
        unsigned long long len = hi - lo;
        if (len == 0 || len > 256ULL * 1024 * 1024) continue;
        regions++;

        for (unsigned long long off = 0; off + 8 <= len; off += CHUNK - 8) {
            size_t wn = (size_t)((len - off < CHUNK) ? (len - off) : CHUNK);
            if (pread(memfd, buf, wn, (off_t)(lo + off)) != (ssize_t)wn) break;
            for (size_t q = 0; q + 8 <= wn; q += 8) {
                unsigned long long v; memcpy(&v, buf + q, 8);
                for (int i = 0; i < 3; i++)
                    if (v == want[i]) {
                        if (hits[i] < 8) lg("  HIT %-38s @ %#llx", VP[i].what, lo + off + q);
                        hits[i]++;
                    }
            }
            scanned += wn;
            if (scanned > SCAN_CAP) { lg("  (cap reached)"); goto done; }
        }
    }
done:
    fclose(mem); fclose(m);
    lg("  rw regions=%d bytes=%llu", regions, scanned);
    for (int i = 0; i < 3; i++) lg("  %-38s hits=%d", VP[i].what, hits[i]);
    if (!hits[0]) lg("  NOTE: view_histogram not in rw memory (other region / not built yet)");
}

int recon_entry(void)
{
    g_out = fopen(OUT_PATH, "w");
    if (!g_out) return 1;
    { static const unsigned char z4[4] = {0,0,0,0}; fwrite(z4,1,4,g_out); fflush(g_out); }

    lg("=== recon_storage v1 (READ-ONLY) ===");
    unsigned long long base = find_base();
    lg("appFw base = 0x%llx", base);

    probe_setting();
    probe_mounts();
    probe_crypto();
    probe_partitions();
    probe_dev("/dev/nflasha4", 1, 0);
    probe_dev("/dev/nflasha5", 0, 1);
#if ENABLE_VPTR_SCAN
    scan_vptr(base);
#else
    (void)base; (void)scan_vptr;
    lg("");
    lg("=== 6. vptr scan: disabled in this build (too slow for the reply window) ===");
#endif

    lg("");
    lg("=== end (nothing written) ===");
    fclose(g_out);
    return 0;
}

__attribute__((constructor)) static void recon_ctor(void) { recon_entry(); }
