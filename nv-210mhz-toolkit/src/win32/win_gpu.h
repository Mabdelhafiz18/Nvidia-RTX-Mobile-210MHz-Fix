#ifndef NV_WIN32_GPU_H
#define NV_WIN32_GPU_H

#include "common_win32.h"
#include "../core/vbios.h"

extern const wchar_t *DISPLAY_CLASS_REG_PATH;

typedef struct {
    uint32_t version;
    uint32_t size;
    void    *buffer;
} nvapi_vbios_image_t;

typedef struct {
    char     busIdLegacy[16];
    uint32_t domain;
    uint32_t bus;
    uint32_t device;
    uint32_t pciDeviceId;
    uint32_t pciSubSystemId;
    char     busId[32];
} nvml_pci_info_v3_t;

typedef void *(*fn_nvapi_qi_t)(uint32_t id);
typedef int (*fn_nvapi_init_t)(void);
typedef int (*fn_nvapi_enum_t)(void **handles, uint32_t *count);
typedef int (*fn_nvapi_str_t)(void *gpu, char *name);
typedef int (*fn_nvapi_pci_t)(void *gpu, uint32_t *dev_id, uint32_t *subsys_id, uint32_t *rev_id, uint32_t *ext_dev_id);
typedef int (*fn_nvapi_vbios_t)(void *gpu, nvapi_vbios_image_t *img);

typedef int (*fn_nvml_init_t)(void);
typedef int (*fn_nvml_shutdown_t)(void);
typedef int (*fn_nvml_drv_ver_t)(char *ver, uint32_t len);
typedef int (*fn_nvml_count_t)(uint32_t *cnt);
typedef int (*fn_nvml_handle_t)(uint32_t idx, void **dev);
typedef int (*fn_nvml_name_t)(void *dev, char *name, uint32_t len);
typedef int (*fn_nvml_pci_t)(void *dev, nvml_pci_info_v3_t *pci);
typedef int (*fn_nvml_u32_out_t)(void *dev, uint32_t *val);
typedef int (*fn_nvml_temp_t)(void *dev, uint32_t sensor_type, uint32_t *temp);
typedef int (*fn_nvml_clock_t)(void *dev, uint32_t clock_type, uint32_t *mhz);
typedef int (*fn_nvml_u64_out_t)(void *dev, uint64_t *val);

typedef struct {
    HMODULE          mod;
    fn_nvapi_init_t  init;
    fn_nvapi_enum_t  enum_gpus;
    fn_nvapi_str_t   get_name;
    fn_nvapi_pci_t   get_pci;
    fn_nvapi_str_t   get_vbios_ver;
    fn_nvapi_vbios_t get_vbios_image;
} nvapi_api_t;

typedef struct {
    HMODULE           mod;
    fn_nvml_init_t    init;
    fn_nvml_shutdown_t shutdown;
    fn_nvml_drv_ver_t get_driver_ver;
    fn_nvml_count_t   get_count;
    fn_nvml_handle_t  get_handle;
    fn_nvml_name_t    get_name;
    fn_nvml_pci_t     get_pci;
    fn_nvml_u32_out_t get_power;
    fn_nvml_u32_out_t get_power_limit;
    fn_nvml_temp_t    get_temp;
    fn_nvml_clock_t   get_clock;
    fn_nvml_u64_out_t get_reasons;
} nvml_api_t;

typedef struct {
    wchar_t  subkey_name[64];
    wchar_t  full_reg_subkey[256];
    wchar_t  instance_id[256];
    wchar_t  matching_id[256];
    uint16_t pci_vid;
    uint16_t pci_did;
    uint16_t subsys_vid;
    uint16_t subsys_did;
} gpu_reg_target_t;

typedef struct {
    smbios_info_t    smbios;

    int              nvapi_ok;
    void            *nvapi_gpu;
    char             gpu_name[128];
    char             vbios_ver[128];
    uint32_t         dev_id;
    uint32_t         subsys_id;
    uint16_t         pci_vid;
    uint16_t         pci_did;
    uint16_t         subsys_vid;
    uint16_t         subsys_did;
    gpu_family_t     family;
    int              is_supported_mobile;
    uint8_t         *live_vbios;
    size_t           live_vbios_len;
    char             live_vbios_sha256[65];

    int              nvml_ok;
    char             driver_ver[64];
    uint32_t         power_mw;
    uint32_t         limit_mw;
    uint32_t         temp_c;
    uint32_t         gfx_mhz;
    uint32_t         mem_mhz;
    uint64_t         event_reasons;

    int              reg_found;
    gpu_reg_target_t reg;
    int              reg_vbios_exists;
    char             reg_vbios_sha256[65];
    size_t           reg_vbios_bytes;

    int              vbios_parsed;
    vbios_analysis_t analysis;
    char             analysis_err[256];
} live_gpu_ctx_t;

int load_nvapi(nvapi_api_t *api);
int load_nvml(nvml_api_t *api);

int find_nvidia_gpu_registry_target(uint16_t target_did, gpu_reg_target_t *out, char *err, size_t err_sz);
int reg_get_vbios_info(const wchar_t *full_subkey, int *out_exists, char out_sha256[65], size_t *out_bytes);
int reg_write_vbios(const wchar_t *full_subkey, const uint8_t *buf, size_t len, long *out_rc);
int reg_delete_vbios(const wchar_t *full_subkey, long *out_rc);
void reg_delete_all_nvidia_vbios(void);
int restart_gpu_device_pnp(const wchar_t *instance_id, char *out_log, size_t out_log_sz);

int gather_live_context(live_gpu_ctx_t *ctx);
void free_live_context(live_gpu_ctx_t *ctx);

#endif /* NV_WIN32_GPU_H */
