#!/bin/sh
# Optional offline experiment. Input is a local NVIDIA 620.73.04 source tree.
# No NVIDIA libraries, devices, firmware or kernel modules are used.
set -eu
if [ "$#" -ne 1 ]; then
    echo "usage: $0 open-gpu-kernel-modules-620.73.04" >&2
    exit 2
fi
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT INT TERM
unix=$1/src/nvidia/arch/nvalloc/unix/src
cp -- "$1/kernel-open/nvidia/nv-acpi.c" \
      "$unix/osapi.c" \
      "$unix/dynamic-power.c" \
      "$unix/osinit.c" \
      "$1/src/common/sdk/nvidia/inc/ctrl/ctrl2080/ctrl2080perf.h" \
      "$tmp/"
(
    CDPATH= cd -- "$tmp"
    sha256sum --check --strict - <<'HASHES'
6c94f07f147794d07f52717dab24f1f8e1aefefdc69e7e8f9e1f160890aab662  nv-acpi.c
ccb4b83c1ff099bdaa99399fb62bc1ab52fddd6c8faaa88a1027bd5f181c5dd8  osapi.c
d99567c2f441263db7ce9e52fc89791ce16a3a83f61efc235c3dca330ab3c317  dynamic-power.c
5553d4ec16eccf46a1a3da16b0396e576ffd3c5bb7073a66b73c0c863a780847  osinit.c
5eb63142408575ef8aa1ca4c169ce165a00ed397a2142f17986171cb38e56c9f  ctrl2080perf.h
HASHES
)

# Extract only the source decision paths and SDK power-state definitions.
# Assume one mobile GPU, a valid _PSR handle (compiled-in ACPI events verified
# separately against Fedora's loaded nvidia.ko symbols), and successful locks.
# Log the arguments sent to a fake RM after validating every mock parameter.
{
cat <<'C'
#include <stdio.h>
#include <string.h>
typedef unsigned NvU32, NvBool, NV_STATUS, u32;
typedef int nvidia_stack_t, THREAD_STATE_NODE;
typedef void *acpi_handle;
typedef struct { nvidia_stack_t *sp; } nv_acpi_t;
typedef struct { NvBool b_mobile_config_enabled; } nv_priv_t;
typedef struct { struct { int hClient, hSubDevice; } rmapi; } nv_state_t, OBJGPU;
C
sed -n '147,172p' "$tmp/ctrl2080perf.h"
cat <<'C'
typedef struct RM_API {
    NV_STATUS (*Control)(struct RM_API *, int, int, NvU32,
                         NV2080_CTRL_PERF_SET_POWERSTATE_PARAMS *, size_t);
} RM_API;
enum { NV_OK = 0U, NV_ERR_GENERIC = 1U, NV_ERR_INVALID_ARGUMENT = 2U };
enum { TEST_CLIENT = 0x1111, TEST_SUBDEVICE = 0x2222 };
static nv_state_t gpu = { { TEST_CLIENT, TEST_SUBDEVICE } };
static nv_priv_t gpu_priv = { 1U };
static acpi_handle psr_device_handle = &gpu;
static unsigned online = 0, reject = 0, hide_gpu = 0;
static RM_API api;
static NV_STATUS control(RM_API *self, int client, int device, NvU32 cmd,
                         NV2080_CTRL_PERF_SET_POWERSTATE_PARAMS *p, size_t size)
{
    if (self != &api || client != TEST_CLIENT || device != TEST_SUBDEVICE ||
        cmd != NV2080_CTRL_CMD_PERF_SET_POWERSTATE || p == NULL || size != sizeof(*p)) {
        putchar('!');
        return NV_ERR_INVALID_ARGUMENT;
    }
    if (reject) {
        reject = 0;
        putchar('X');
        return NV_ERR_GENERIC;
    }
    switch (p->powerStateInfo.powerState) {
    case NV2080_CTRL_PERF_POWER_SOURCE_AC: putchar('A'); break;
    case NV2080_CTRL_PERF_POWER_SOURCE_BATTERY: putchar('B'); break;
    default: putchar('?'); return NV_ERR_INVALID_ARGUMENT;
    }
    return NV_OK;
}
static RM_API api = { control };
static OBJGPU *mock_get_gpu(unsigned idx)
{
    if (idx != 0)
        return NULL;
    if (hide_gpu) {
        hide_gpu = 0;
        return NULL;
    }
    return &gpu;
}
static int acpi_evaluate_integer(acpi_handle h, const char *method, void *args,
                                 unsigned long long *value)
{
    if (h != psr_device_handle || method == NULL || args != NULL ||
        value == NULL || strcmp(method, "_PSR") != 0)
        return 1;
    *value = online;
    return 0;
}
#define NV_API_CALL
#define NV_FALSE 0U
#define NV_TRUE 1U
#define ACPI_FAILURE(status) ((status) != 0)
#define rmapiGetInterface(x) (&api)
#define NV_ENTER_RM_RUNTIME(s,f) ((f) = NULL)
#define NV_EXIT_RM_RUNTIME(s,f) ((void)(f))
#define threadStateInit(t,flags) ((void)(t))
#define threadStateFree(t,flags) ((void)(t))
#define rmapiLockAcquire(a,b) NV_OK
#define rmapiLockRelease() ((void)0)
#define gpumgrGetGpu(i) mock_get_gpu(i)
#define NV_GET_NV_STATE(g) (g)
#define os_ref_dynamic_power(n,p) NV_OK
#define os_unref_dynamic_power(n,p) ((void)0)
#define rmGpuLocksAcquire(a,b) NV_OK
#define rmGpuLocksRelease(a,b) ((void)0)
#define NV_PRINTF(...) ((void)0)
#define IsMobile(g) ((g) == &gpu)
#define RmRequestDNotifierState(n) ((void)(n))
C
sed -n '1331,1346p;4066,4129p' "$tmp/osapi.c"
sed -n '103,145p' "$tmp/nv-acpi.c"
echo 'static void init_adapter(nv_state_t *nv, nv_priv_t *nvp) {'
sed -n '2432,2450p' "$tmp/osinit.c"
echo '}'
echo 'static void resume(nv_state_t *nv) {'
echo '    OBJGPU *pGpu = nv;'
sed -n '2384,2397p' "$tmp/dynamic-power.c"
echo '}'
cat <<'C'
int main(int argc, char **argv)
{
    nv_acpi_t object = {0};
    for (int i = 1; i < argc; ++i) {
        const char *name = argv[i];
        if (!strcmp(name, "init-ac")) {
            online = 1;
            init_adapter(&gpu, &gpu_priv);
        } else if (!strcmp(name, "init-battery")) {
            online = 0;
            init_adapter(&gpu, &gpu_priv);
        } else if (!strcmp(name, "resume-ac")) {
            online = 1;
            resume(&gpu);
        } else if (!strcmp(name, "resume-battery")) {
            online = 0;
            resume(&gpu);
        } else if (!strcmp(name, "reject-next")) {
            reject = 1;
        } else if (!strcmp(name, "drop-gpu")) {
            hide_gpu = 1;
        } else if (!strcmp(name, "ac")) {
            online = 1;
            nv_acpi_powersource_hotplug_event(NULL, 0x80, &object);
        } else if (!strcmp(name, "battery")) {
            online = 0;
            nv_acpi_powersource_hotplug_event(NULL, 0x80, &object);
        } else if (!strcmp(name, "bus-ac")) {
            online = 1;
            nv_acpi_powersource_hotplug_event(NULL, 0x00, &object);
        } else if (!strcmp(name, "bus-battery")) {
            online = 0;
            nv_acpi_powersource_hotplug_event(NULL, 0x00, &object);
        } else if (!strcmp(name, "check-ac")) {
            online = 1;
            nv_acpi_powersource_hotplug_event(NULL, 0x01, &object);
        } else if (!strcmp(name, "check-battery")) {
            online = 0;
            nv_acpi_powersource_hotplug_event(NULL, 0x01, &object);
        } else {
            return 2;
        }
    }
    return reject || hide_gpu || ferror(stdout) || fflush(stdout) == EOF;
}
C
} > "$tmp/replay.c"
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter \
    "$tmp/replay.c" -o "$tmp/replay"

# Reset the function-local notification cache by starting a new process per row.
check_trace() {
    expected=$1
    shift
    actual=$("$tmp/replay" "$@")
    printf '%s -> %s\n' "$*" "$actual"
    [ "$actual" = "$expected" ] || { echo "expected $expected" >&2; exit 1; }
}
check_trace ABA ac battery ac
check_trace BA resume-battery ac
check_trace AB ac resume-battery ac
check_trace AB ac resume-battery ac ac bus-ac
check_trace ABBA ac resume-battery battery ac
check_trace B resume-battery check-ac
check_trace BA resume-battery bus-ac
check_trace BA battery resume-ac battery
check_trace BX battery reject-next ac ac
check_trace ABA init-ac resume-battery ac
check_trace AAB init-ac ac resume-battery ac
check_trace BA init-battery ac
check_trace AB ac bus-battery
check_trace A ac check-battery
check_trace BXBA battery reject-next ac ac battery ac
check_trace "" drop-gpu ac ac
