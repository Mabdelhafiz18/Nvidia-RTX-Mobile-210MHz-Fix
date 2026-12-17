/* Linux adapter for the upstream C11 Afterburner companion. Offline copies only. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "curve.h"
#include "sha256.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

#define MAX_CONFIG (4u * 1024u * 1024u)
static const char marker_data[] = "[Settings]\r\nProfileContents=1\r\n";

/* Refuse link traversal and non-native mounts, including Windows volumes. */
static int directory(int parent, const char *path) {
    struct open_how how = { .flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC,
                            .resolve = RESOLVE_NO_SYMLINKS };
    int fd = (int)syscall(SYS_openat2, parent, path, &how, sizeof(how));
    if (fd < 0) return -1;
    struct statfs fs;
    struct stat st;
    if (fstatfs(fd, &fs) == 0 && fstat(fd, &st) == 0 && st.st_uid == geteuid() &&
        (fs.f_type == BTRFS_SUPER_MAGIC || fs.f_type == EXT4_SUPER_MAGIC ||
         fs.f_type == XFS_SUPER_MAGIC || fs.f_type == TMPFS_MAGIC ||
         fs.f_type == OVERLAYFS_SUPER_MAGIC)) return fd;
    close(fd);
    errno = EPERM;
    return -1;
}

/* Reject state paths at or below the supplied profile tree before mkdir. */
static int separate_tree(int dir, const struct stat *source) {
    struct stat here, parent;
    int fd = dup(dir);
    if (fd < 0) return 0;
    while (!fstat(fd, &here)) {
        if (here.st_dev == source->st_dev && here.st_ino == source->st_ino) break;
        int next = openat(fd, "..", O_PATH | O_DIRECTORY | O_CLOEXEC);
        close(fd);
        if (next < 0) return 0;
        fd = next;
        if (fstat(fd, &parent)) break;
        if (parent.st_dev == here.st_dev && parent.st_ino == here.st_ino) {
            close(fd);
            return 1;
        }
    }
    close(fd);
    return 0;
}

static int state_root(char *path, size_t cap, const struct stat *source) {
    const char *xdg = getenv("XDG_STATE_HOME");
    const char *base = xdg && *xdg ? xdg : getenv("HOME");
    if (!base || base[0] != '/') return -1;
    int n = snprintf(path, cap, "%s%s/ab-clean-curve", base, base == xdg ? "" : "/.local/state");
    if (n < 0 || (size_t)n >= cap) return -1;
    for (const unsigned char *c = (const unsigned char *)path; *c; ++c)
        if (iscntrl(*c)) return -1;
    /* Work down from the closest existing Linux-owned ancestor. */
    int fd = directory(AT_FDCWD, path);
    if (fd < 0 && errno == ENOENT) {
        char copy[PATH_MAX];
        strcpy(copy, path);
        char *end = copy + strlen(copy);
        do {
            while (end > copy && end[-1] != '/') --end;
            if (end <= copy + 1) return -1;
            *--end = 0;
            fd = directory(AT_FDCWD, copy);
        } while (fd < 0 && errno == ENOENT);
        if (fd < 0) return -1;
        if (!separate_tree(fd, source)) { close(fd); return -1; }
        char *name = end + 1;
        while (name < copy + strlen(path) + 1) {
            if (!*name || !strcmp(name, "..") || !strcmp(name, ".") ||
                (mkdirat(fd, name, 0700) && errno != EEXIST)) {
                close(fd);
                return -1;
            }
            int next = directory(fd, name);
            close(fd);
            if (next < 0) return -1;
            fd = next;
            name += strlen(name) + 1;
        }
    }
    struct stat st;
    if (fd >= 0 && (!separate_tree(fd, source) || fstat(fd, &st) || (st.st_mode & 077) || flock(fd, LOCK_EX | LOCK_NB))) {
        close(fd);
        return -1;
    }
    return fd;
}

static int find_cfg(int dir, char name[NAME_MAX + 1]) {
    int copy = dup(dir);
    if (copy < 0) return 0;
    DIR *d = fdopendir(copy);
    if (!d) { close(copy); return 0; }
    int count = 0;
    struct dirent *ent;
    errno = 0;
    while ((ent = readdir(d))) {
        const char *s = ent->d_name;
        size_t len = strlen(s);
        if (len < 13 || strncasecmp(s, "VEN_10DE&", 9) || strcasecmp(s + len - 4, ".cfg")) continue;
        if (++count > 1 || len > NAME_MAX || strspn(s, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._&-") != len) {
            count = -1;
            break;
        }
        strcpy(name, s);
    }
    int ok = count == 1 && !errno;
    closedir(d);
    return ok;
}

static uint8_t *read_cfg(int dir, const char *name, size_t *len) {
    struct stat st;
    if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) return NULL;
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return NULL;
    uint8_t *data = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
        st.st_nlink == 1 && st.st_size > 0 && st.st_size <= MAX_CONFIG) {
        size_t n = (size_t)st.st_size;
        data = malloc(n + 1);
        if (data && read(fd, data, n + 1) == (ssize_t)n && !memchr(data, 0, n)) {
            data[n] = 0;
            *len = n;
        } else { free(data); data = NULL; }
    }
    close(fd);
    return data;
}

static int matches(int dir, const char *file, const void *expect, size_t n) {
    size_t len = 0;
    uint8_t *copy = read_cfg(dir, file, &len);
    int ok = copy && len == n && !memcmp(copy, expect, n);
    free(copy);
    return ok;
}

static int write_checked(int dir, const char *file, const void *data, size_t n) {
    int fd = openat(dir, file, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    int ok = write(fd, data, n) == (ssize_t)n && !fsync(fd);
    return !close(fd) && ok && matches(dir, file, data, n);
}

/* Only replace a complete, recognizable previous generation. */
static int valid_copy(int dir, const char *cfg, const uint8_t *raw, size_t size,
                      const char *marker, int restoring) {
    int copyfd = dup(dir);
    if (copyfd < 0) return 0;
    DIR *d = fdopendir(copyfd);
    if (!d) { close(copyfd); return 0; }
    struct dirent *ent;
    errno = 0;
    while ((ent = readdir(d))) {
        const char *name = ent->d_name;
        if (strcmp(name, ".") && strcmp(name, "..") && strcmp(name, cfg) &&
            strcmp(name, marker) && strcmp(name, "copy.sha256") && strcmp(name, "original.bak")) {
            closedir(d);
            return 0;
        }
    }
    int ok = !errno;
    closedir(d);
    if (!ok) return 0;
    if (!matches(dir, "original.bak", raw, size)) return 0;
    size_t len = 0;
    uint8_t *copy = read_cfg(dir, cfg, &len);
    if (!copy) return 0;
    char hash[65];
    sha256_hex(copy, len, hash);
    int original = len == size && !memcmp(copy, raw, size);
    free(copy);
    if (!matches(dir, "copy.sha256", hash, 64)) return 0;
    if (matches(dir, marker, marker_data, sizeof(marker_data) - 1)) return 1;
    struct stat st;
    return !restoring && original && fstatat(dir, marker, &st, AT_SYMLINK_NOFOLLOW) && errno == ENOENT;
}

/* Each slot owns a detached directory. Commit config, backup and marker in
 * one rename. A restored generation contains the original without a marker. */
static int publish(int source, const char *cfg, int slot, const uint8_t *raw,
                   size_t size, const uint8_t *result, size_t length) {
    int restoring = result == NULL;
    if (restoring) { result = raw; length = size; }
    struct stat st;
    if (fstat(source, &st) || length > MAX_CONFIG) return 1;
    char identity[NAME_MAX + 160], key[65], hash[65], target[80], marker[32], root[PATH_MAX];
    sha256_hex(raw, size, hash);
    snprintf(identity, sizeof(identity), "%ju/%ju/%s/%s",
             (uintmax_t)st.st_dev, (uintmax_t)st.st_ino, cfg, hash);
    sha256_hex(identity, strlen(identity), key);
    snprintf(target, sizeof(target), "%s-slot%d", key, slot);
    snprintf(marker, sizeof(marker), "Profile%d.cfg", slot);
    sha256_hex(result, length, hash);
    int parent = state_root(root, sizeof(root), &st);
    if (parent < 0) return 1;
    int rc = 1;
    int prev = directory(parent, target);
    if (prev < 0 && (errno != ENOENT || restoring)) goto done;
    if (prev >= 0 && !valid_copy(prev, cfg, raw, size, marker, restoring)) goto done;

    char tmp[64];
    snprintf(tmp, sizeof(tmp), ".pending-%jd", (intmax_t)getpid());
    if (mkdirat(parent, tmp, 0700)) goto done;
    int stage = directory(parent, tmp);
    if (stage < 0) {
        unlinkat(parent, tmp, AT_REMOVEDIR);
        goto done;
    }
    if (write_checked(stage, "original.bak", raw, size) &&
        write_checked(stage, cfg, result, length) &&
        write_checked(stage, "copy.sha256", hash, 64) &&
        (restoring || write_checked(stage, marker, marker_data, sizeof(marker_data) - 1)) &&
        !fsync(stage) && !renameat2(parent, tmp, parent, target,
                                     prev < 0 ? RENAME_NOREPLACE : RENAME_EXCHANGE)) {
        rc = 0;
        if (fsync(parent)) fprintf(stderr, "WARNING: Copy committed, directory sync failed.\n");
        printf("SUCCESS: %s [Profile%d] in offline copy.\n", restoring ? "Restored" : "Built", slot);
        printf("  Config File    : %s/%s/%s (%zu bytes, SHA-256: %s)\n", root, target, cfg, length, hash);
    }
    int discard = rc ? stage : prev;
    if (discard >= 0) {
        unlinkat(discard, "original.bak", 0);
        unlinkat(discard, "copy.sha256", 0);
        unlinkat(discard, marker, 0);
        unlinkat(discard, cfg, 0);
        if (unlinkat(parent, tmp, AT_REMOVEDIR))
            fprintf(stderr, "WARNING: Retained staging directory %s\n", tmp);
    }
    close(stage);
done:
    if (prev >= 0) close(prev);
    close(parent);
    return rc;
}

typedef struct {
    int slot, mem;
    float mv, mhz, comp;
} targets_t;

static int command(const char *action, const char *path, targets_t opt) {
    int inspect = !strcasecmp(action, "inspect"), restore = !strcasecmp(action, "restore");
    if (!path || !*path) {
        fprintf(stderr, "ERROR: Linux requires --profiles-dir with detached offline profiles.\n");
        return 1;
    }
    if (!inspect && check_targets(opt.slot, opt.mv, opt.mhz, opt.mem)) return 1;
    int dir = directory(AT_FDCWD, path);
    char cfg[NAME_MAX + 1];
    size_t n = 0, count = 0, length = 0;
    uint8_t *raw = NULL, *output = NULL;
    cfg_section_t sections[16];
    int rc = 1;
    if (dir < 0 || !find_cfg(dir, cfg) || !(raw = read_cfg(dir, cfg, &n)) ||
        !parse_cfg_sections((const char *)raw, n, sections, 16, &count, 1)) {
        fprintf(stderr, "ERROR: Expected a single readable, valid VEN_10DE&*.cfg in a detached Linux directory.\n");
        goto out;
    }
    if (inspect) {
        printf("Config File : %s (%zu bytes)\n\n", cfg, n);
        inspect_curves(sections, count);
        printf("\nLive MACMSharedMemory  : Unavailable on Linux\n");
        rc = 0;
        goto out;
    }
    const cfg_section_t *p1 = find_section(sections, count, "Profile1");
    if (!restore && (!p1 || p1->has_core != 1 || p1->has_mem != 1)) {
        fprintf(stderr, "ERROR: Missing stock Profile1 clock settings.\n");
        goto out;
    }
    if (!restore && build_profile(raw, n, sections, count, opt.slot, opt.mv, opt.mhz,
                                   opt.comp, opt.mem, &output, &length)) goto out;
    /* Do not publish a new slot that exceeds our own parser capacity. */
    if (!restore && !parse_cfg_sections((const char *)output, length, sections, 16, &count, 1)) {
        fprintf(stderr, "ERROR: Generated configuration failed validation.\n");
        goto out;
    }
    rc = publish(dir, cfg, opt.slot, raw, n, output, length);
    if (rc) fprintf(stderr, "ERROR: Cannot verify backup or commit offline copy. Input unchanged.\n");
    else if (!restore) {
        printf("  Target Voltage : %.2f mV\n", opt.mv);
        printf("  Target Clock   : ~%.0f MHz live (saved %.0f MHz base + %.0f MHz thermal comp)\n",
               opt.mhz, opt.mhz - opt.comp, opt.comp);
        printf("  Memory Offset  : +%d MHz\n", opt.mem);
        printf("  Marker File    : Profile%d.cfg\n", opt.slot);
    }
out:
    free(raw);
    free(output);
    if (dir >= 0) close(dir);
    return rc;
}

static int parse_target(const char *key, const char *arg, targets_t *opt) {
    char *end = NULL;
    errno = 0;
    if (!strcasecmp(key, "--slot") || !strcasecmp(key, "--mem-mhz")) {
        long v = strtol(arg, &end, 10);
        if (errno || end == arg || *end || v < INT_MIN || v > INT_MAX) return 0;
        if (!strcasecmp(key, "--slot")) opt->slot = (int)v;
        else opt->mem = (int)v;
    } else {
        float v = strtof(arg, &end);
        if (errno || end == arg || *end || !isfinite(v)) return 0;
        if (!strcasecmp(key, "--mv")) opt->mv = v;
        else if (!strcasecmp(key, "--mhz")) opt->mhz = v;
        else if (!strcasecmp(key, "--thermal-comp")) opt->comp = v;
        else return 0;
    }
    return 1;
}

static int prompt(const char *label, char *line, int cap) {
    fputs(label, stdout);
    fflush(stdout);
    if (!fgets(line, cap, stdin)) return 0;
    size_t len = strcspn(line, "\r\n");
    if (!line[len] && !feof(stdin)) return 0;
    line[len] = 0;
    return 1;
}

int main(int argc, char **argv) {
    const targets_t defaults = {5, 300, 850.0f, 1850.0f, 28.0f};
    if (argc >= 2) {
        targets_t opt = defaults;
        const char *path = NULL;
        int build = !strcasecmp(argv[1], "build");
        int restore = !strcasecmp(argv[1], "restore");
        if (!build && !restore && strcasecmp(argv[1], "inspect")) goto usage;
        for (int i = 2; i < argc; i += 2) {
            if (i + 1 >= argc) goto usage;
            if (!strcasecmp(argv[i], "--profiles-dir") && !path) path = argv[i + 1];
            else if (!(build || (restore && !strcasecmp(argv[i], "--slot"))) ||
                     !parse_target(argv[i], argv[i + 1], &opt)) goto usage;
        }
        return command(argv[1], path, opt);
    }
    for (;;) {
        printf("\n=== Clean MSI Afterburner Undervolt Curve Tool (Standard User) ===\n");
        printf("1. Inspect Existing Afterburner Profiles & Live Curve (Read-Only)\n");
        printf("2. Install Cool Preset into Slot 4   (1702 MHz @ 800 mV, +300 Mem)\n");
        printf("3. Install Balanced Preset into Slot 5 (1850 MHz @ 850 mV, +300 Mem)\n");
        printf("4. Custom Slot / Voltage / Clock\n");
        printf("Q. Quit\n");
        puts("Linux offline copies only. Live controls unavailable.");
        char line[PATH_MAX];
        if (!prompt("Choice: ", line, sizeof(line))) break;
        char choice = (char)toupper((unsigned char)line[0]);
        if (choice == 'Q') break;
        if (choice < '1' || choice > '4') continue;
        targets_t opt = defaults;
        if (choice == '2') opt = (targets_t){4, 300, 800.0f, 1702.0f, 28.0f};
        if (choice == '4') {
            const char *keys[] = {"--slot", "--mv", "--mhz", "--mem-mhz"};
            const char *labels[] = {"Slot (2-5): ", "Voltage mV (e.g. 800, 825, 850, 875): ",
                "Target live clock MHz (e.g. 1702, 1850): ", "Memory offset MHz (0-500, default 300): "};
            int valid = 1;
            for (int i = 0; i < 4; ++i) {
                if (!prompt(labels[i], line, sizeof(line))) return 0;
                if ((i != 3 || *line) && !parse_target(keys[i], line, &opt)) {
                    fprintf(stderr, "ERROR: Invalid number.\n");
                    valid = 0;
                    break;
                }
            }
            if (!valid) continue;
        }
        if (!prompt("Offline profiles directory: ", line, sizeof(line))) break;
        command(choice == '1' ? "inspect" : "build", line, opt);
    }
    return 0;
usage:
    printf("ab-clean-curve — Clean Stock-Based MSI Afterburner Curve Generator\n\n");
    printf("Usage:\n");
    printf("  ab-clean-curve                                    Interactive menu\n");
    printf("  ab-clean-curve inspect --profiles-dir <dir>       Inspect saved curves\n");
    printf("  ab-clean-curve build --slot <2-5> --mv <800|825|850|875> --mhz <clock>\n");
    printf("                 [--mem-mhz 300] [--thermal-comp 28] --profiles-dir <dir>\n");
    printf("  ab-clean-curve restore --slot <2-5> --profiles-dir <dir>\n");
    return 1;
}
