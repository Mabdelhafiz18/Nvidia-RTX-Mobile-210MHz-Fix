# Phase 2 — GPU recovery evidence

**2026-12-17 · Recovery unverified.** The [Linux port](linux.md) remains
read-only on hardware. The [previous investigation](linux-port-analysis.md)
describes the
earlier measurements, excluded workarounds and acceptance criteria.

## Starting conditions

The lead performed all host observations as a regular user. Independent
research covers the driver, ACPI and competing recovery hypotheses using
source and published evidence only. No workload started, adapter change
requested, service restarted, driver unloaded or hardware setting changed.

- Fedora 45, kernel 7.3.7-300.fc45.x86_64, Lenovo Legion 5 Pro 16ACH6H,
  GKCN65WW, hybrid AMD boot display, balanced profile. Secure Boot enabled
  and SELinux enforcing. One NVIDIA display function at `0000:01:00.0`,
  `10de:2560` / `17aa:3a80`, bound to `nvidia`, active D0 before sampling.
  NVIDIA open module and NVML 620.73.04, VBIOS 94.06.13.40.81.
- Initial native report and NVIDIA-SMI agreed on 210/405 MHz, P8, 0% GPU,
  37 °C, 752.67 W and software power cap. NVIDIA-SMI showed a 55 W ceiling,
  80 W default and 130 W maximum. Both instantaneous and average power
  read 752.67 W. The device remained active with zero runtime suspended
  time. System sleep and runtime PM are separate.

## AC and service history

The ACPI adapter `\_SB_.ADP0` is the only Linux mains supply. Its driver is
`ac`. ADP0 reported online, UPower reported line power and BAT0 showed
60%, 0 W, not charging, with conservation enabled. These are compatible
with external power. They cannot measure the adapter rating or GPU watts.
NVML reported Battery. UPower and sysfs share OS data.

Across six available kernel and `nvidia-powerd` boot journals, five started
with ADP0 offline and one online. All six logged the same DC limits table,
SysPwrLimitGetInfo and disabled DC controller errors, plus at least one
NvPcfApi initialization exception. The service was active with no automatic
restarts. No matching NVRM Xid appeared. The current boot recorded five
deep sleep cycles and two NVIDIA memory allocation errors during the first
two entries. No association with the onset of the fault was established.

The previous online-at-boot observation and this offline-at-boot observation
both led to AC online with NVML Battery and 752.67 W. Booting on battery
is therefore unnecessary for this symptom. Neither observation captures
every intervening source transition or proves a missed notification.

UPower's stored battery history shows charging from 39% to 60% after the
latest resume, followed by pending charge and a reported rate of zero.
That makes sustained operation from battery alone an unlikely explanation
for this session. The history has no synchronized NVIDIA samples during
charging. The [Lenovo specification](https://psref.lenovo.com/syspool/Sys/PDF/Legion/Lenovo_Legion_5_Pro_16ACH6H/Lenovo_Legion_5_Pro_16ACH6H_Spec.html)
lists 230 W and 300 W slim-tip adapters across configurations. ADP0 exposes
no rating. The actual adapter and its recognition by the EC remain unknown.

## Raw telemetry checks

The [redacted CSV](../evidence/runs/linux-legion-idle-20261217.csv) contains
13 samples over 12.921792 s with one-second sleeps. A separate temporary
C11 probe used [NVIDIA's header](https://github.com/NVIDIA/go-nvml/blob/d8926450596cd05419bc23354cccea439d663680/pkg/nvml/nvml.h)
and the installed library directly, independent of the port's declarations
and formatting. It verified the PCI handle and subsystem, checked D0 and
runtime state, and stopped on unexpected event bits. Reads were sequential.
Times are monotonic relative to the first energy query. Cumulative counters
are differences from the first row. No host identifiers or process data.

| Read-only test | Result and interpretation |
| --- | --- |
| Source and draw | ADP0 online, BAT0 rate zero, `nvmlDeviceGetPowerSource` returned 1 (Battery) in every row. `nvmlDeviceGetPowerUsage` and field 185 agreed at 752,672 mW initially and 752,673 thereafter. Field 186 was exactly 752,673 mW throughout. This excludes an application conversion error and a single wake sample. |
| Ceiling | GPU-scope fields 190, 189 and 188 returned 55,000, 80,000 and 130,000 mW respectively. Requested limit (192) was unsupported, distinct from the enforced ceiling. |
| Energy | `nvmlDeviceGetTotalEnergyConsumption` and field 191 agreed on an increase of 9,706,099 mJ, equivalent to 751.14 W over the window. Sampling periods differ. The energy counter is consistent with the same bad input and cannot verify electrical draw. |
| Activity | 0% GPU, 210 MHz, event mask 4 (software power cap). A separate driver buffer had 71 GPU samples at 0% and 71 memory-busy samples at 100%. Memory busy time is separate from capacity (41 of 6,144 MiB allocated) and GPU execution. No sustained workload conclusion follows. |
| Thermal | GPU 36.72–37.03 °C, hardware thermal and brake counters zero. Memory temperature unsupported. The live thermal bit was clear, yet fields 74 (software power), 269 (software thermal) and 78 (low utilization) advanced by identical increments in every interval, each totaling 12,996,043,424 ns. Legacy thermal policy field 75 stayed zero. No safe inference about unseen temperatures. |

To check for a batched-read artifact, the lead queried each field separately
in a second process five times over 8 s. The same three counter deltas
matched again and the instantaneous reading stayed fixed. The thermal
query returned one internal GPU sensor. `nvmlDevicePerfMetricsGetSamples_v1`
returned 3 (unsupported). Fetching the buffered power, processor clock and
memory clock samples returned 6 (not found) even though the capacity queries
succeeded. These results supply no independent rail measurements. NVIDIA-SMI
reported recovery action None. No stress test or protective action was triggered.

API references include [NVML device queries](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceQueries.html),
[source enums](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceEnums.html),
[field definitions](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlFieldValueEnums.html)
and [NVIDIA-SMI](https://docs.nvidia.com/deploy/nvidia-smi/). NVML event fields
use nanoseconds while NVIDIA-SMI prints microseconds.
