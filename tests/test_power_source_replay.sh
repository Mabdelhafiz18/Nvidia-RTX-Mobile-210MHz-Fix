#!/bin/sh
# Optional offline experiment. Input is a local NVIDIA 620.73.04 source tree.
# No NVIDIA libraries, devices, firmware or kernel modules are used.
set -eu
if [ "$#" -ne 1 ]; then
    echo "usage: $0 open-gpu-kernel-modules-620.73.04" >&2
    exit 2
fi
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
unix=$1/src/nvidia/arch/nvalloc/unix/src
cp -- "$1/kernel-open/nvidia/nv-acpi.c" "$unix/osapi.c" "$unix/dynamic-power.c" "$tmp/"
(
    CDPATH= cd "$tmp"
    sha256sum --check --strict - <<'HASHES'
6c94f07f147794d07f52717dab24f1f8e1aefefdc69e7e8f9e1f160890aab662  nv-acpi.c
ccb4b83c1ff099bdaa99399fb62bc1ab52fddd6c8faaa88a1027bd5f181c5dd8  osapi.c
d99567c2f441263db7ce9e52fc89791ce16a3a83f61efc235c3dca330ab3c317  dynamic-power.c
HASHES
)

# Extract only the source decision paths. Assume one mobile GPU, a valid
# _PSR handle and successful locks. Log the arguments sent to a fake RM.
{
cat <<'C'
#include <stdio.h>
#include <string.h>
typedef unsigned NvU32, NvBool, u32;
typedef int NV_STATUS, nvidia_stack_t, THREAD_STATE_NODE;
typedef void *acpi_handle;
typedef struct { nvidia_stack_t *sp; } nv_acpi_t;
typedef struct { struct { int hClient, hSubDevice; } rmapi; } nv_state_t, OBJGPU;
typedef struct { struct { NvU32 powerState; } powerStateInfo; }
    NV2080_CTRL_PERF_SET_POWERSTATE_PARAMS;
typedef struct RM_API {
    int (*Control)(struct RM_API *, int, int, int,
                   NV2080_CTRL_PERF_SET_POWERSTATE_PARAMS *, size_t);
} RM_API;
enum { NV_OK = 0, NV_ERR_GENERIC, NV_ERR_INVALID_ARGUMENT };
enum { NV2080_CTRL_PERF_POWER_SOURCE_AC = 0, NV2080_CTRL_PERF_POWER_SOURCE_BATTERY = 1 };
static nv_state_t gpu;
static acpi_handle psr_device_handle = &gpu;
static unsigned online, reject;
static int control(RM_API *api, int client, int device, int cmd,
                   NV2080_CTRL_PERF_SET_POWERSTATE_PARAMS *p, size_t size)
{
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
static int acpi_evaluate_integer(acpi_handle h, const char *method, void *args,
                                 unsigned long long *value)
{
    *value = online;
    return strcmp(method, "_PSR");
}
#define NV_API_CALL
#define NV_FALSE 0
#define NV_TRUE 1
#define ACPI_FAILURE(status) ((status) != 0)
#define NV2080_CTRL_CMD_PERF_SET_POWERSTATE 0 /* dummy selector */
#define rmapiGetInterface(x) (&api)
#define NV_ENTER_RM_RUNTIME(s,f) ((f) = NULL)
#define NV_EXIT_RM_RUNTIME(s,f) ((void)(f))
#define threadStateInit(t,flags) ((void)(t))
#define threadStateFree(t,flags) ((void)(t))
#define rmapiLockAcquire(a,b) NV_OK
#define rmapiLockRelease() ((void)0)
#define gpumgrGetGpu(i) (&gpu)
#define NV_GET_NV_STATE(g) (g)
#define os_ref_dynamic_power(n,p) NV_OK
#define os_unref_dynamic_power(n,p) ((void)0)
#define rmGpuLocksAcquire(a,b) NV_OK
#define rmGpuLocksRelease(a,b) ((void)0)
#define NV_PRINTF(...) ((void)0)
#define IsMobile(g) 1
#define RmRequestDNotifierState(n) ((void)0)
C
sed -n '1331,1346p;4066,4129p' "$tmp/osapi.c"
sed -n '103,145p' "$tmp/nv-acpi.c"
echo 'static void resume(nv_state_t *nv) {'
sed -n '2384,2397p' "$tmp/dynamic-power.c"
echo '}'
cat <<'C'
int main(int argc, char **argv)
{
    nv_acpi_t object = {0};
    for (int i = 1; i < argc; ++i) {
        const char *name = argv[i];
        online = strcmp(name, "battery") && strcmp(name, "resume-battery");
        if (!strcmp(name, "resume-battery") || !strcmp(name, "resume-ac"))
            resume(&gpu);
        else if (!strcmp(name, "reject-next"))
            reject = 1;
        else if (!strcmp(name, "ac") || !strcmp(name, "battery"))
            nv_acpi_powersource_hotplug_event(&gpu, 0x80, &object);
        else if (!strcmp(name, "bus-ac"))
            nv_acpi_powersource_hotplug_event(&gpu, 0x00, &object);
        else if (!strcmp(name, "check-ac"))
            nv_acpi_powersource_hotplug_event(&gpu, 0x01, &object);
        else
            return 2;
    }
    return reject || ferror(stdout) || fflush(stdout) == EOF;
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
