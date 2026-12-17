#include <string.h>
#include <stdlib.h>
#include "linux_gpu.h"

int gather_live_context(live_gpu_ctx_t *ctx) {
    const char *mode = getenv("DIAG_TEST");
    if (!mode) abort(); /* Reject unexpected hardware probes. */
    memset(ctx, 0, sizeof(*ctx));
    if (!strcmp(mode, "missing")) {
        strcpy(ctx->status, "No NVIDIA GPU");
        return 0;
    }
    strcpy(ctx->smbios.sys_manufacturer, "LENOVO");
    strcpy(ctx->gpu_name, "RTX 3060 Laptop GPU");
    strcpy(ctx->bdf, "0000:01:00.0");
    ctx->pci_vid = 0x10de;
    ctx->pci_did = 0x2560;
    ctx->is_ampere_mobile = ctx->is_supported_mobile = 1;
    ctx->gfx_mhz = 210;
    ctx->mem_mhz = 405;
    ctx->power_mw = 752670;
    ctx->limit_mw = ctx->default_mw = 80000;
    ctx->enforced_mw = 55000;
    ctx->max_mw = 130000;
    ctx->event_reasons = 4;
    ctx->nvml_ok = 1;
    ctx->ac_online = 1;
    if (!strcmp(mode, "ac-mismatch")) strcpy(ctx->power_source, "Battery");
    if (!strcmp(mode, "ac-offline")) ctx->ac_online = 0;
    if (!strcmp(mode, "brake")) ctx->event_reasons = 0x80;
    if (!strcmp(mode, "override")) {
        ctx->vbios_override_active = 1;
        ctx->vbios_override_bytes = 484864;
        ctx->power_mw = 10720;
        ctx->enforced_mw = 80000;
        ctx->event_reasons = 1;
        strcpy(ctx->power_source, "AC");
    } else if (!strcmp(mode, "dell-2520")) {
        strcpy(ctx->smbios.sys_manufacturer, "Dell Inc.");
        ctx->is_dell_platform = 1;
        ctx->pci_did = 0x2520;
    } else if (!strcmp(mode, "nondell-2520")) {
        ctx->pci_did = 0x2520;
    } else if (!strcmp(mode, "turing")) {
        ctx->is_ampere_mobile = 0;
        ctx->is_turing_mobile = 1;
        ctx->is_dell_platform = 1;
        ctx->pci_did = 0x1f15;
    } else if (!strcmp(mode, "missing-values")) {
        ctx->power_mw = ctx->temp_c = UINT32_MAX;
        ctx->event_reasons = UINT64_MAX;
    } else if (!strcmp(mode, "idle")) {
        ctx->power_mw = 6000;
        ctx->event_reasons = 1;
    }
    return 1;
}
