#ifndef LINUX_GPU_H
#define LINUX_GPU_H
#include <stdint.h>

/* Strings are empty if unavailable. Unknown unsigned readings are UINT32_MAX
 * (event_reasons uses UINT64_MAX). Zero is a valid idle reading. */
typedef struct {
    struct {
        char sys_manufacturer[128], sys_product[128], bios_vendor[128], bios_version[128];
    } smbios;
    char gpu_name[128], vbios_ver[128], driver_ver[128];
    char bdf[16], runtime_status[32], power_source[32], status[128];
    uint16_t pci_vid, pci_did, subsys_vid, subsys_did;
    int is_dell_platform, is_ampere_mobile, is_turing_mobile, is_ada_mobile, is_supported_mobile;
    int ac_online; /* -1 = unknown */
    int nvml_ok;
    int vbios_override_active;
    uint32_t vbios_override_bytes;
    uint32_t power_mw, limit_mw, enforced_mw, default_mw, max_mw;
    uint32_t gfx_mhz, mem_mhz, temp_c, pstate, utilization;
    uint64_t event_reasons;
} live_gpu_ctx_t;

/* Returns 1 for an unambiguous NVIDIA display function even when NVML fails. */
int gather_live_context(live_gpu_ctx_t *ctx);
#endif
