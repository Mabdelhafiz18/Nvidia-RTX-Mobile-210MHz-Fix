#include <string.h>
#include <stdlib.h>
#include "linux_gpu.h"

int gather_live_context(live_gpu_ctx_t *ctx) {
    if (!getenv("DIAG_TEST")) abort(); /* Reject unexpected hardware probes. */
    memset(ctx, 0, sizeof(*ctx));
    if (!strcmp(getenv("DIAG_TEST"), "missing")) {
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
    if (!strcmp(getenv("DIAG_TEST"), "ac-mismatch")) strcpy(ctx->power_source, "Battery");
    if (!strcmp(getenv("DIAG_TEST"), "brake")) ctx->event_reasons = 0x80;
    if (!strcmp(getenv("DIAG_TEST"), "missing-values")) {
        ctx->power_mw = ctx->temp_c = UINT32_MAX;
        ctx->event_reasons = UINT64_MAX;
    } else if (!strcmp(getenv("DIAG_TEST"), "idle")) {
        ctx->power_mw = 6000;
        ctx->event_reasons = 1;
    }
    return 1;
}
