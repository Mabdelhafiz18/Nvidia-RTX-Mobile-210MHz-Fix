/* Native read-only front end for the v2.2 C11 toolkit. */
#define _GNU_SOURCE
#include <linux/magic.h>
#include <sys/vfs.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "linux_gpu.h"
#include "sha256.h"
#include "vbios.h"

static int is_running_as_admin(void) { return geteuid() == 0; }
static const char *known(const char *value) { return *value ? value : "unavailable"; }

typedef struct {
    char core[32], memory[32], temp[32], power[32], limit[32], enforced[32];
    char standard[32], maximum[32], usage[32], state[32], mask[32];
    const char *cap;
} readings_t;

static void watts(char dst[32], uint32_t mw) {
    if (mw == UINT32_MAX) strcpy(dst, "unavailable");
    else snprintf(dst, 32, "%.2f W", mw / 1000.0);
}

static void units(char dst[32], uint32_t value, const char *unit) {
    if (value == UINT32_MAX) strcpy(dst, "unavailable");
    else snprintf(dst, 32, "%u%s", value, unit);
}

static void format_readings(readings_t *r, const live_gpu_ctx_t *c) {
    units(r->core, c->gfx_mhz, " MHz");
    units(r->memory, c->mem_mhz, " MHz");
    units(r->temp, c->temp_c, " C");
    units(r->usage, c->utilization, "%");
    watts(r->power, c->power_mw);
    watts(r->limit, c->limit_mw);
    watts(r->enforced, c->enforced_mw);
    watts(r->standard, c->default_mw);
    watts(r->maximum, c->max_mw);
    if (c->pstate <= 15) snprintf(r->state, sizeof(r->state), "P%u", c->pstate);
    else strcpy(r->state, "unavailable");
    if (c->event_reasons == UINT64_MAX) {
        r->cap = "unavailable";
        strcpy(r->mask, "unavailable");
    } else {
        r->cap = (c->event_reasons & 4) ? "ACTIVE" : "Not Active";
        snprintf(r->mask, sizeof(r->mask), "0x%" PRIx64, c->event_reasons);
    }
}

static int cmd_diagnose(int report_mode) {
    live_gpu_ctx_t c;
    int found = gather_live_context(&c);
    const char *vendor = known(c.smbios.sys_manufacturer);
    const char *model = known(c.smbios.sys_product);
    const char *bios = known(c.smbios.bios_version);
    const char *gate = c.is_dell_platform ? "Dell/Alienware" : "Non-Dell";
    if (report_mode) {
        printf("### Diagnostic Report (`dell-nv-210mhz-fix diagnose --report`)\n");
        printf("- **Laptop:** %s %s (BIOS `%s`)\n", vendor, model, bios);
    } else {
        puts("=================================================================");
        puts(" NVIDIA RTX Mobile 210 MHz Diagnostic Report v2.2 (Read-Only)");
        puts("=================================================================");
        printf("System Manufacturer : %s\nSystem Product      : %s\n", vendor, model);
        printf("System BIOS         : %s (%s)\n", bios, known(c.smbios.bios_vendor));
    }
    if (!found) {
        printf("%s%s\n", report_mode ? "- **GPU:** " : "[ERROR] ", c.status);
        return 1;
    }

    readings_t r;
    format_readings(&r, &c);
    const char *family = c.is_ampere_mobile ? "Ampere GA10x Mobile" :
                         c.is_turing_mobile ? "Turing TU10x/TU116 Mobile" : "unsupported";
    const char *ac = c.ac_online < 0 ? "unknown" : c.ac_online ? "online" : "offline";
    if (report_mode) {
        printf("- **Platform Gate:** %s (%s)\n", gate, family);
        printf("- **GPU:** %s (`%04X:%04X`, Subsys `%04X:%04X`)\n", known(c.gpu_name),
               c.pci_vid, c.pci_did, c.subsys_vid, c.subsys_did);
        printf("- **Driver / VBIOS:** `%s` / `%s`\n", known(c.driver_ver), known(c.vbios_ver));
        printf("- **Live Telemetry:** %s / %s mem, %s, %s, SW Power Cap: %s (`%s`)\n",
               r.core, r.memory, r.temp, r.power, r.cap, r.mask);
        printf("- **Power Limits:** %s current, %s enforced, %s default, %s maximum\n",
               r.limit, r.enforced, r.standard, r.maximum);
        printf("- **Status:** %s, %s utilization, AC %s, GPU source %s, runtime %s, %s\n",
               r.state, r.usage, ac, known(c.power_source), known(c.runtime_status), c.status);
        puts("- **VBIOS topology:** Active image unavailable. Linux recovery unsupported.");
    } else {
        printf("Dell Platform Gate  : %s\n", gate);
        puts("\n--- GPU & Driver ---");
        printf("GPU Name            : %s\n", known(c.gpu_name));
        printf("PCI Vendor:Device   : %04X:%04X (Subsys %04X:%04X) at %s\n",
               c.pci_vid, c.pci_did, c.subsys_vid, c.subsys_did, c.bdf);
        printf("Mobile GPU Gate     : %s (%s)\n", c.is_supported_mobile ? "PASS" : "FAIL", family);
        printf("Driver Version      : %s\nLive VBIOS Version  : %s\n", known(c.driver_ver), known(c.vbios_ver));
        puts("\n--- Live Telemetry (NVML) ---");
        printf("NVML                : %s\n", c.status);
        printf("Core / Memory Clock : %s / %s\n", r.core, r.memory);
        printf("Temperature         : %s\n", r.temp);
        printf("Reported Power      : %s (Limit: %s)\n", r.power, r.limit);
        printf("Enforced/Default/Max: %s / %s / %s\n", r.enforced, r.standard, r.maximum);
        printf("SW Power Cap Flag   : %s (reasons=%s)\n", r.cap, r.mask);
        printf("P-State / GPU Util  : %s / %s\n", r.state, r.usage);
        printf("AC / GPU Source     : %s / %s\n", ac, known(c.power_source));
        printf("Runtime PM          : %s\n", known(c.runtime_status));
        puts("\n--- Windows Registry & PnP ---\nUnavailable on Linux.");
        puts("\n--- VBIOS Power Topology Analysis ---");
        puts("Active image unavailable. Fix state unknown. Linux recovery unsupported.");
    }
    if ((c.ac_online == 1 && !strcmp(c.power_source, "Battery")) ||
        (c.ac_online == 0 && !strcmp(c.power_source, "AC")))
        puts("WARNING: Linux and NVIDIA power sources disagree. Verify the AC adapter and power state.");
    if (!strcmp(c.power_source, "Undersized"))
        puts("WARNING: NVIDIA reports an undersized power source.");
    if (c.event_reasons != UINT64_MAX && (c.event_reasons & (0x20 | 0x40 | 0x80)))
        puts("WARNING: Thermal slowdown or hardware power brake active. Stop GPU work.");
    /* A single sample cannot establish a persistent under-load clock lock. */
    if (c.power_mw != UINT32_MAX && c.max_mw && c.max_mw != UINT32_MAX &&
        c.power_mw > 2ULL * c.max_mw)
        puts("WARNING: Reported power is implausible (over twice the maximum limit).");
    if (c.gfx_mhz == 210)
        puts("210 MHz alone does not confirm a lock. Check utilization during ordinary GPU work.");
    return 0;
}

static int unsupported(const char *action) {
    fprintf(stderr, "ERROR: %s unsupported on Linux. No verified safe override or rollback. No changes made.\n", action);
    return 1;
}

static int cmd_build_offline(const char *input, const char *output, int fixed, int ms, int nv) {
    (void)output; (void)fixed; (void)ms; (void)nv;
    /* Pin the inode before opening for data. Never read a device or PCI ROM. */
    int pin = open(input, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    struct statfs fs;
    int fd = -1;
    if (pin >= 0 && !fstat(pin, &st) && S_ISREG(st.st_mode) &&
        st.st_size > 0 && st.st_size <= 64 * 1024 * 1024 && !fstatfs(pin, &fs) &&
        fs.f_type != SYSFS_MAGIC && fs.f_type != PROC_SUPER_MAGIC &&
        fs.f_type != DEBUGFS_MAGIC && fs.f_type != TRACEFS_MAGIC) {
        char path[64];
        snprintf(path, sizeof(path), "/proc/self/fd/%d", pin);
        fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    }
    if (pin >= 0) close(pin);
    if (fd < 0) {
        fputs("ERROR: Expected a readable regular VBIOS file up to 64 MiB.\n", stderr);
        return 1;
    }
    size_t n = (size_t)st.st_size;
    uint8_t *data = malloc(n);
    size_t offset = 0;
    while (data && offset < n) {
        ssize_t count = read(fd, data + offset, n - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        offset += (size_t)count;
    }
    close(fd);
    if (offset != n) {
        free(data);
        fputs("ERROR: Cannot read complete image.\n", stderr);
        return 1;
    }

    vbios_analysis_t a;
    char err[256], hash[65];
    sha256_hex(data, n, hash);
    int ok = analyze_vbios(data, n, &a, err, sizeof(err));
    free(data);
    if (!ok) {
        fprintf(stderr, "Parse Failed        : %s\n", err);
        return 1;
    }
    printf("Input  : %zu bytes (SHA-256: %s)\n", n, hash);
    printf("PCI Vendor:Device   : %04X:%04X (%s)\n", a.pci_vendor, a.pci_device,
           is_ampere_mobile_did(a.pci_device) ? "Ampere" :
           is_turing_mobile_did(a.pci_device) ? "Turing" : "unsupported");
    print_topology(&a);
    putchar('\n');
    printf("Offline pattern     : %s\n", a.already_patched ? "modified" : "no known patch detected");
    return unsupported("build-offline image generation");
}

static int cmd_apply(int dell, int turing, int fixed, int ms, int nv) {
    (void)dell; (void)turing; (void)fixed; (void)ms; (void)nv;
    return unsupported("apply");
}
static int cmd_rollback(int automatic) { (void)automatic; return unsupported("rollback"); }
static int cmd_toggle_guard(int on) { return unsupported(on ? "enable-guard" : "disable-guard"); }
static int cmd_guard_loop(void) { return unsupported("guard-loop"); }
static int cmd_check_reapply(void) { return unsupported("check-reapply (active image unknown)"); }

static void print_usage(void) {
    puts("dell-nv-210mhz-fix — NVIDIA RTX Mobile 210 MHz Workaround (v2.2 Live NVVDD TGP)\n");
    puts("Usage:");
    puts("  dell-nv-210mhz-fix                       Interactive menu");
    puts("  dell-nv-210mhz-fix diagnose [--report]   Read-only check (--report prints anonymized Markdown)");
    puts("  dell-nv-210mhz-fix check-reapply");
    puts("  dell-nv-210mhz-fix apply [--allow-non-dell] [--allow-turing] [--static-6w] [--msvdd-weight <pct>] [--nvvdd-weight <pct>]");
    puts("  dell-nv-210mhz-fix rollback [--auto]");
    puts("  dell-nv-210mhz-fix enable-guard");
    puts("  dell-nv-210mhz-fix disable-guard");
    puts("  dell-nv-210mhz-fix build-offline [--static-6w] [--msvdd-weight <pct>] [--nvvdd-weight <pct>] <in.bin> <out.bin>");
    puts("\nLinux: diagnosis only. Override, recovery and guard unsupported.");
    puts("build-offline validates the input only and returns 1 without creating output.");
}

#include "cli.h"

int main(int argc, char **argv) {
    if (argc >= 2) return dispatch_command(argc, argv);
    puts("Linux: read-only. Options 2–6 are unsupported.");
    for (;;) {
        char choice = menu_choice();
        if (choice == 'Q') return 0;
        if (choice == '1') cmd_diagnose(0);
        if (choice == '2' || choice == '6') unsupported("apply");
        if (choice == '3') cmd_rollback(0);
        if (choice == '4' || choice == '5') cmd_toggle_guard(choice == '4');
    }
}
