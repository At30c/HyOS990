// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: edits the images of the Samsung bootloader in the up_param partition. By At30c.
//
// up_param holds a plain tar of JPEG files that S-Boot draws: logo.jpg (the boot splash), the
// warning screens, the download mode screens. This tool replaces and removes members of that tar in
// place of a full new archive: every other member keeps its header and data byte for byte and its
// place in the order, so whatever the phone's bootloader version put there stays (the set of files
// and even the logo size differ between models and bootloader versions: docs/splash-logo.md).
//
// Usage:
//   hyos_up_param check JPEG [--expect WxH]   (the JPEG checks of --set alone, for the build)
//   hyos_up_param list FILE
//   hyos_up_param apply FILE [--set NAME=JPEG]... [--remove NAME]... [--expect WxH] [--backup PATH]
//                 [--output OUT]
// FILE is the partition (or a copy). apply builds the new archive in memory, checks it by parsing it
// again, and writes it over FILE (or to OUT): the archive, two zero blocks, zeros to a 10240-byte
// record and zeros to the end of FILE. Nothing is written when the result equals FILE. --set only
// replaces members that exist (no new files) with a baseline JPEG (SOF0; --expect also checks its
// size); --remove of a member that is not there is not an error. --backup PATH writes the current
// contents to PATH first when PATH does not exist yet (the first original is kept). After the write
// FILE is read back and compared; on a mismatch the previous contents are written back.
// Exit status: 0 done or nothing to do, 1 error, 2 usage.
#define _FILE_OFFSET_BITS 64
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fs.h>
#endif

#define BLOCK 512
#define RECORD 10240
#define MAX_IMAGE (64u << 20)
#define MAX_MEMBERS 256
#define MAX_EDITS 32

struct member {
    char name[256];
    size_t header;  // offset of the header block
    size_t size;    // data size
};

struct edit {
    const char *name;
    const char *path;
    unsigned char *data;
    size_t size;
    int used;
};

static void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("hyos_up_param: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

static unsigned char *read_all(const char *path, size_t *len, size_t limit) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) die("%s: %s", path, strerror(errno));
    struct stat st;
    if (fstat(fd, &st) != 0) die("%s: %s", path, strerror(errno));
    uint64_t size = (uint64_t)st.st_size;
#ifdef BLKGETSIZE64
    if (S_ISBLK(st.st_mode) && ioctl(fd, BLKGETSIZE64, &size) != 0) die("%s: size: %s", path, strerror(errno));
#endif
    if (size == 0 || size > limit) die("%s: unexpected size %llu", path, (unsigned long long)size);
    unsigned char *buf = malloc(size);
    if (!buf) die("out of memory");
    size_t got = 0;
    while (got < size) {
        ssize_t n = read(fd, buf + got, size - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) die("%s: read: %s", path, n < 0 ? strerror(errno) : "short file");
        got += (size_t)n;
    }
    close(fd);
    *len = (size_t)size;
    return buf;
}

static void write_all(const char *path, const unsigned char *buf, size_t len, int create) {
    int fd = open(path, O_WRONLY | O_CLOEXEC | (create ? O_CREAT | O_TRUNC : 0), 0600);
    if (fd < 0) die("%s: %s", path, strerror(errno));
    size_t done = 0;
    while (done < len) {
        ssize_t n = write(fd, buf + done, len - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) die("%s: write: %s", path, n < 0 ? strerror(errno) : "no progress");
        done += (size_t)n;
    }
    if (fsync(fd) != 0) die("%s: fsync: %s", path, strerror(errno));
    if (close(fd) != 0) die("%s: close: %s", path, strerror(errno));
}

static int all_zero(const unsigned char *p, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (p[i]) return 0;
    return 1;
}

// Octal field of a tar header (NUL or space terminated); -1 when it is not plain octal.
static long long octal(const unsigned char *p, size_t n) {
    long long v = 0;
    size_t i = 0;
    while (i < n && p[i] == ' ') i++;
    if (i == n || p[i] < '0' || p[i] > '7') return -1;
    for (; i < n && p[i] >= '0' && p[i] <= '7'; i++) v = v * 8 + (p[i] - '0');
    for (; i < n; i++)
        if (p[i] != ' ' && p[i] != 0) return -1;
    return v;
}

static unsigned header_sum(const unsigned char *h) {
    unsigned s = 0;
    for (int i = 0; i < BLOCK; i++) s += (i >= 148 && i < 156) ? ' ' : h[i];
    return s;
}

// Parses the tar at buf; fills members and returns their count, or dies with the reason.
static int parse(const unsigned char *buf, size_t len, struct member *m, size_t *end) {
    size_t off = 0;
    int count = 0;
    while (1) {
        if (off + BLOCK > len) die("archive truncated at %zu", off);
        const unsigned char *h = buf + off;
        if (all_zero(h, BLOCK)) break;
        long long sum = octal(h + 148, 8), size = octal(h + 124, 12);
        if (sum < 0 || (unsigned)sum != header_sum(h)) die("bad header checksum at %zu", off);
        if (size < 0) die("bad size field at %zu", off);
        if (memcmp(h + 257, "ustar", 5) != 0) die("not a ustar header at %zu", off);
        if (h[156] != '0' && h[156] != 0) die("member at %zu is not a regular file (type %c)", off, h[156]);
        if (count == MAX_MEMBERS) die("more than %d members", MAX_MEMBERS);
        char name[101], prefix[156] = "";
        memcpy(name, h, 100);
        name[100] = 0;
        if (memcmp(h + 257, "ustar\0", 6) == 0) {  // POSIX ustar: prefix field
            memcpy(prefix, h + 345, 155);
            prefix[155] = 0;
        }
        snprintf(m[count].name, sizeof m[count].name, "%s%s%s", prefix, prefix[0] ? "/" : "", name);
        if (!m[count].name[0]) die("member without a name at %zu", off);
        m[count].header = off;
        m[count].size = (size_t)size;
        size_t data = ((size_t)size + BLOCK - 1) / BLOCK * BLOCK;
        if (off + BLOCK + data > len) die("member %s runs past the end", m[count].name);
        off += BLOCK + data;
        count++;
    }
    *end = off;
    return count;
}

// Baseline JPEG check: SOI, a SOF0 frame (no progressive or other coding), EOI at the end.
static void check_jpeg(const char *path, const unsigned char *d, size_t n, int ew, int eh) {
    if (n < 4 || d[0] != 0xff || d[1] != 0xd8) die("%s: not a JPEG", path);
    size_t e = n;
    while (e > 2 && d[e - 1] == 0) e--;
    if (d[e - 2] != 0xff || d[e - 1] != 0xd9) die("%s: no end of image marker", path);
    size_t p = 2;
    while (p + 4 <= n) {
        if (d[p] != 0xff) die("%s: bad marker at %zu", path, p);
        unsigned char mk = d[p + 1];
        if (mk == 0xd8 || mk == 0x01 || (mk >= 0xd0 && mk <= 0xd7)) { p += 2; continue; }
        size_t l = ((size_t)d[p + 2] << 8) | d[p + 3];
        if (l < 2 || p + 2 + l > n) die("%s: bad segment at %zu", path, p);
        if (mk >= 0xc1 && mk <= 0xcf && mk != 0xc4 && mk != 0xc8 && mk != 0xcc)
            die("%s: frame type %02X; the bootloader needs a baseline JPEG (SOF0)", path, mk);
        if (mk == 0xc0) {
            if (l < 8) die("%s: short frame header", path);
            int h = (d[p + 5] << 8) | d[p + 6], w = (d[p + 7] << 8) | d[p + 8];
            if (d[p + 4] != 8) die("%s: %d-bit samples; 8 expected", path, d[p + 4]);
            if (ew && (w != ew || h != eh)) die("%s: %dx%d, expected %dx%d", path, w, h, ew, eh);
            return;
        }
        if (mk == 0xda) break;
        p += 2 + l;
    }
    die("%s: no baseline frame header (SOF0)", path);
}

static void usage(void) {
    fputs("usage: hyos_up_param check JPEG [--expect WxH]\n"
          "       hyos_up_param list FILE\n"
          "       hyos_up_param apply FILE [--set NAME=JPEG]... [--remove NAME]... [--expect WxH]\n"
          "                     [--backup PATH] [--output OUT]\n", stderr);
    exit(2);
}

int main(int argc, char **argv) {
    if (argc < 3) usage();
    const char *cmd = argv[1], *file = argv[2];
    size_t len, end;
    if (strcmp(cmd, "check") == 0) {
        int w = 0, h = 0;
        if (argc == 5 && strcmp(argv[3], "--expect") == 0) {
            if (sscanf(argv[4], "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0) usage();
        } else if (argc != 3) {
            usage();
        }
        unsigned char *jpeg = read_all(file, &len, 16u << 20);
        check_jpeg(file, jpeg, len, w, h);
        printf("%s: baseline JPEG%s\n", file, w ? ", expected size" : "");
        return 0;
    }
    unsigned char *cur = read_all(file, &len, MAX_IMAGE);
    static struct member m[MAX_MEMBERS];
    int count = parse(cur, len, m, &end);

    if (strcmp(cmd, "list") == 0) {
        if (argc != 3) usage();
        for (int i = 0; i < count; i++) printf("%zu\t%s\n", m[i].size, m[i].name);
        printf("# %d members, archive end %zu of %zu bytes\n", count, end, len);
        return 0;
    }
    if (strcmp(cmd, "apply") != 0) usage();

    struct edit sets[MAX_EDITS];
    const char *removes[MAX_EDITS], *backup = NULL, *output = NULL;
    int nsets = 0, nremoves = 0, ew = 0, eh = 0;
    for (int i = 3; i < argc; i++) {
        if (i + 1 >= argc) usage();
        const char *opt = argv[i], *val = argv[++i];
        if (strcmp(opt, "--set") == 0) {
            const char *eq = strchr(val, '=');
            if (!eq || eq == val || !eq[1] || nsets == MAX_EDITS) usage();
            sets[nsets].name = strndup(val, (size_t)(eq - val));
            sets[nsets].path = eq + 1;
            sets[nsets].data = read_all(eq + 1, &sets[nsets].size, 16u << 20);
            sets[nsets].used = 0;
            nsets++;
        } else if (strcmp(opt, "--remove") == 0) {
            if (nremoves == MAX_EDITS) usage();
            removes[nremoves++] = val;
        } else if (strcmp(opt, "--expect") == 0) {
            if (sscanf(val, "%dx%d", &ew, &eh) != 2 || ew <= 0 || eh <= 0) usage();
        } else if (strcmp(opt, "--backup") == 0) {
            backup = val;
        } else if (strcmp(opt, "--output") == 0) {
            output = val;
        } else {
            usage();
        }
    }
    for (int s = 0; s < nsets; s++) check_jpeg(sets[s].path, sets[s].data, sets[s].size, ew, eh);

    // New archive: members in their order, removed ones left out, replaced ones with a new size.
    unsigned char *out = calloc(1, len);
    if (!out) die("out of memory");
    size_t o = 0;
    int kept = 0;
    for (int i = 0; i < count; i++) {
        int drop = 0, s = -1;
        for (int r = 0; r < nremoves; r++)
            if (strcmp(m[i].name, removes[r]) == 0) drop = 1;
        for (int k = 0; k < nsets; k++)
            if (strcmp(m[i].name, sets[k].name) == 0) s = k;
        if (drop && s >= 0) die("%s is both replaced and removed", m[i].name);
        if (drop) continue;
        const unsigned char *data = cur + m[i].header + BLOCK;
        size_t size = m[i].size;
        if (s >= 0) {
            data = sets[s].data;
            size = sets[s].size;
            sets[s].used = 1;
        }
        size_t padded = (size + BLOCK - 1) / BLOCK * BLOCK;
        if (o + BLOCK + padded + 2 * BLOCK > len) die("the new archive does not fit in %zu bytes", len);
        unsigned char *h = out + o;
        memcpy(h, cur + m[i].header, BLOCK);
        if (s >= 0) {
            if (size > 077777777777ULL) die("%s: too large", sets[s].path);
            char field[13];
            snprintf(field, sizeof field, "%011llo", (unsigned long long)size);
            memcpy(h + 124, field, 12);  // 11 digits and the NUL, as GNU tar writes them
            snprintf(field, sizeof field, "%06o", header_sum(h));
            memcpy(h + 148, field, 7);   // six digits, NUL, then the space already there
            h[155] = ' ';
        }
        memcpy(h + BLOCK, data, size);
        o += BLOCK + padded;
        kept++;
    }
    for (int k = 0; k < nsets; k++)
        if (!sets[k].used) die("%s is not in the archive (new members are not added)", sets[k].name);
    o += 2 * BLOCK;                                   // end of archive
    o = (o + RECORD - 1) / RECORD * RECORD;           // the rest of the record, then zeros to the end
    if (o > len) die("the new archive does not fit in %zu bytes", len);

    // Check the result by parsing it again.
    static struct member n[MAX_MEMBERS];
    size_t nend;
    int ncount = parse(out, len, n, &nend);
    if (ncount != kept || !all_zero(out + nend, len - nend)) die("the new archive did not parse back");
    for (int k = 0; k < nsets; k++) {
        int found = 0;
        for (int i = 0; i < ncount; i++)
            if (strcmp(n[i].name, sets[k].name) == 0 && n[i].size == sets[k].size &&
                memcmp(out + n[i].header + BLOCK, sets[k].data, sets[k].size) == 0) found = 1;
        if (!found) die("%s did not come out of the new archive", sets[k].name);
    }
    printf("%d members, %d kept, %d replaced; archive %zu of %zu bytes\n", count, kept, nsets, nend, len);

    if (output) {
        write_all(output, out, len, 1);
        printf("written to %s\n", output);
        return 0;
    }
    if (memcmp(out, cur, len) == 0) {
        printf("%s already holds these images; nothing written\n", file);
        return 0;
    }
    if (backup && access(backup, F_OK) != 0) {
        char tmp[4096];
        snprintf(tmp, sizeof tmp, "%s.tmp", backup);
        write_all(tmp, cur, len, 1);
        if (rename(tmp, backup) != 0) die("%s: %s", backup, strerror(errno));
        printf("previous contents saved to %s\n", backup);
    }
    write_all(file, out, len, 0);
    size_t blen;
    unsigned char *back = read_all(file, &blen, MAX_IMAGE);
    if (blen != len || memcmp(back, out, len) != 0) {
        write_all(file, cur, len, 0);
        die("%s did not read back as written; the previous contents were written back", file);
    }
    printf("%s updated and read back\n", file);
    return 0;
}
