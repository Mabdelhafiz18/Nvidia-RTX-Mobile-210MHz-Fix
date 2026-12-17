#include "../src/core/vbios.h"
#include "../src/core/sha256.h"
#include <stdio.h>
#include <stdlib.h>

static uint8_t *read_all(const char *path, size_t *out_len) {
    *out_len = 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    long sz = ftell(fp);
    if (sz <= 0 || fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(fp); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    if (got != (size_t)sz) { free(buf); return NULL; }
    *out_len = got;
    return buf;
}

static int test_one_rom(const char *path) {
    size_t len = 0;
    uint8_t *rom = read_all(path, &len);
    if (!rom) {
        fprintf(stderr, "FAIL [%s]: could not read file\n", path);
        return 0;
    }

    vbios_analysis_t a;
    char err[256] = {0};
    if (!analyze_vbios(rom, len, &a, err, sizeof(err))) {
        fprintf(stderr, "FAIL [%s]: analyze_vbios failed: %s\n", path, err);
        free(rom);
        return 0;
    }
    if (!a.sensors_verified) {
        fprintf(stderr, "FAIL [%s]: Power Sensors Table not verified\n", path);
        free(rom);
        return 0;
    }
    if (a.has_live_nvvdd && a.nvvdd_dev_type != 0x02u) {
        fprintf(stderr, "FAIL [%s]: expected nvvdd_dev_type=0x02, got 0x%02X\n", path, a.nvvdd_dev_type);
        free(rom);
        return 0;
    }

    vbios_dry_run_t dry_v2, dry_v1;
    if (!dry_run_patch_vbios(rom, len, 1, 125, 150, &dry_v2) || !dry_v2.ok) {
        fprintf(stderr, "FAIL [%s]: v2 dry_run failed: %s\n", path, dry_v2.err);
        free(rom);
        return 0;
    }
    if (dry_v2.patched_len > MAX_REG_VBIOS_SIZE ||
        dry_v2.images_checked == 0 || dry_v2.images_ok != dry_v2.images_checked) {
        fprintf(stderr, "FAIL [%s]: v2 dry_run bounds/checksum invalid (%zu B, %zu/%zu)\n",
                path, dry_v2.patched_len, dry_v2.images_ok, dry_v2.images_checked);
        free(rom);
        return 0;
    }

    if (!dry_run_patch_vbios(rom, len, 0, 125, 150, &dry_v1) || !dry_v1.ok) {
        fprintf(stderr, "FAIL [%s]: v1 --static-6w dry_run failed: %s\n", path, dry_v1.err);
        free(rom);
        return 0;
    }
    if (dry_v1.patched_len > MAX_REG_VBIOS_SIZE ||
        dry_v1.images_checked == 0 || dry_v1.images_ok != dry_v1.images_checked) {
        fprintf(stderr, "FAIL [%s]: v1 dry_run bounds/checksum invalid (%zu B, %zu/%zu)\n",
                path, dry_v1.patched_len, dry_v1.images_ok, dry_v1.images_checked);
        free(rom);
        return 0;
    }

    printf("PASS %-52s DID=%04X fam=%s dev=0x%02X v2=%zuB(%zu/%zu,%s) v1=%zuB\n",
           path, a.pci_device, gpu_family_name(classify_mobile_gpu_did(a.pci_vendor, a.pci_device)),
           a.has_live_nvvdd ? a.nvvdd_dev_type : 0x00u,
           dry_v2.patched_len, dry_v2.images_ok, dry_v2.images_checked, dry_v2.patched_sha256,
           dry_v1.patched_len);

    free(rom);
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: test_core <rom1> [rom2 ...]\n");
        return 1;
    }
    int passed = 0, failed = 0;
    for (int i = 1; i < argc; ++i) {
        if (test_one_rom(argv[i])) ++passed;
        else ++failed;
    }
    printf("\nSummary: %d passed, %d failed (total %d)\n", passed, failed, passed + failed);
    return failed == 0 ? 0 : 1;
}
