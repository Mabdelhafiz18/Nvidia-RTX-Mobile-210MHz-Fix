#include <assert.h>
#include <stdlib.h>
#include "sha256.h"
#include "vbios.h"
#include "thermal_guard.h"

static int parse(const uint8_t *data, size_t size, vbios_analysis_t *a) {
    char error[256] = "";
    int ok = analyze_vbios(data, size, a, error, sizeof(error));
    assert(ok || error[0]);
    return ok;
}

int main(void) {
    int streak = 0;
    for (int i = 0; i < 4; i++) assert(!guard_triggered(&streak, 87));
    assert(!guard_triggered(&streak, 86));
    for (int i = 0; i < 4; i++) assert(!guard_triggered(&streak, 88));
    assert(!guard_triggered(&streak, UINT32_MAX));
    assert(guard_triggered(&streak, 87));
    char hash[65];
    sha256_hex("abc", 3, hash);
    assert(!strcmp(hash, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
    assert(is_ampere_mobile_did(0x2560) && !is_ampere_mobile_did(0x2600));
    assert(is_turing_mobile_did(0x2191) && !is_turing_mobile_did(0x2560));
    size_t n = 609792;
    uint8_t *data = malloc(n * 3);
    FILE *file = fopen("evidence/runs/nvapi-running-vbios-20261109.bin", "rb");
    assert(data && file && fread(data, 1, n, file) == n && fgetc(file) == EOF);
    fclose(file);
    sha256_hex(data, n, hash);
    assert(!strcmp(hash, "34C6676BECEF4CED24308274E4537F59B5CF0E23B64659BCE6F07325DEBEA3AE"));
    vbios_analysis_t a;
    assert(parse(data, n, &a));
    assert(a.pci_device == 0x2520 && a.pci_vendor == 0x10de);
    assert(a.legacy_len == 65024 && a.efi_gap == 93184 && !a.dual_bank);
    assert(a.tgp_rated_mw == 115000 && a.tgp_max_mw == 140000 && a.tgp_row == 2);
    assert(a.has_live_nvvdd && a.has_msvdd && !a.already_patched);
    size_t topo = a.topo_offset;
    assert(!parse(NULL, 0, &a) && !parse(data, 4095, &a));
    assert(!parse(data, topo + 5, &a));
    data[201] ^= 1;
    assert(!parse(data, n, &a));
    data[201] ^= 1;
    memcpy(data+n, data, n);
    memcpy(data+2*n, data, n);
    assert(parse(data, 2*n, &a) && a.dual_bank && a.bank_end == n);
    assert(!parse(data, 3*n, &a));
    /* A second legacy image cannot supply missing first-bank tables. */
    memcpy(data + 204800, data + 2*n, n);
    assert(!parse(data, n + 204800, &a));
    memcpy(data, data + 2*n, n);
    size_t pair = topo + 6 + 26 + 14;
    data[pair] = 255;
    data[pair+1] = 0;
    assert(!parse(data, n, &a));
    memcpy(data, data + 2*n, n);
    /* Seeded truncation and mutation sweep over topology records. */
    for (size_t i = 0; i < 2400; i++) {
        size_t pos = topo + i;
        data[pos] ^= 0xff;
        (void)parse(data, i % 2 ? n : pos + 1, &a);
        data[pos] ^= 0xff;
    }
    assert(parse(data, n, &a));
    free(data);
    puts("PASS: SHA-256, PCI families, upstream readback, dual banks, corruption and 2400 mutations");
}
