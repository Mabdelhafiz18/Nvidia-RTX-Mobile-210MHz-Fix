# Phase 2 — GPU recovery evidence

**2026-12-17 · Stock-driver Phase 2 audit (resolved in Phase 3 below).**
The [previous investigation](linux-port-analysis.md) describes the earlier
measurements, excluded workarounds and acceptance criteria; see the
[Linux guide](linux.md) for current usage and verified recovery results.

## Starting conditions

The lead performed all host observations as a regular user. Independent
research covered the driver, ACPI and competing recovery hypotheses using
source and published evidence only. No workload started, adapter disconnected,
service restarted, driver unloaded or hardware setting changed.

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
lists 230 W and 300 W slim-tip adapters across configurations. The owner
confirmed the connected **Lenovo 300 W slim-tip**. ADP0 exposes no rating.
The label cannot confirm adapter health, delivered wattage or EC recognition.
The host exposed no USB-C port entries under `/sys/class/typec`.
[Lenovo documents a secondary USB-C supply path](https://download.lenovo.com/pccbbs/pubs/legion_5pro_16ach6h/html_en/EN/usb_c_power_port.html)
via a charger, dock or display. A second supply could keep the machine on
external power when the main adapter is removed.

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
| Activity | 0% GPU, 210 MHz, event mask 4 (software power cap). `memory_busy_pct` was 100 in **every row** of the CSV, matching a separate driver buffer (71 GPU samples at 0% and 71 memory-busy samples at 100%). Memory busy time is separate from capacity (41 of 6,144 MiB allocated) and GPU execution. No sustained workload conclusion follows. |
| Thermal | GPU 36.72–37.03 °C, hardware thermal and brake counters zero. Memory temperature unsupported. The live event mask (`0x4`) lacked both `GpuIdle` (`0x1`) and `SwThermalSlowdown` (`0x20`), yet fields 74 (software power), 269 (software thermal) and 78 (low utilization) advanced by identical ~1 Hz increments in every interval, each totaling 12,996,043,424 ns (with a two-tick jump of 1,999,495,744 ns at ~1.08 s mean polling). Legacy thermal policy field 75 stayed zero. No safe inference about unseen temperatures. |

To check for a batched-read artifact, the lead queried each field separately
in a second process five times over 8 s. The same three counter deltas
matched again and the instantaneous reading stayed fixed. The thermal
query returned one internal GPU sensor. `nvmlDevicePerfMetricsGetSamples_v1`
returned 3 (unsupported). Fetching the buffered power, processor clock and
memory clock samples returned 6 (not found) even though the capacity queries
succeeded. These results supply no independent rail measurements. NVIDIA-SMI
reported recovery action None. No stress test or protective action was triggered.

A later guarded read-only `nvidia-smi -q` and native `diagnose --report` on
2026-12-17 (GPU uptime 11,542 s, `BAT0` 60%, 1,059 cycles, 64.84 / 80.00 Wh,
`platform_profile` `balanced`, `/sys/class/firmware-attributes` empty) showed
42.69 °C, 752.67 W average and instantaneous, 55 W ceiling, P8, 210/405 MHz,
0% GPU, 100% memory busy, AC online and NVML Battery. Cumulative
`SW Power Capping` (5,423,913,080 µs) and `SW Thermal Slowdown`
(5,423,666,845 µs) tracked nearly identically across the ~5,412 s awake
interval since the last resume at 6,130.1 s (differing by ~246 ms), while live
`SW Thermal Slowdown` remained inactive.

Note that the temporary C11 telemetry probe and passive event probe live only
in the ignored local `build/phase2-readonly-20261217/` directory and are not
checked into this repository.

API references include [NVML device queries](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceQueries.html),
[source enums](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceEnums.html),
[field definitions](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlFieldValueEnums.html)
and [NVIDIA-SMI](https://docs.nvidia.com/deploy/nvidia-smi/). NVML event fields
use nanoseconds while NVIDIA-SMI prints microseconds.

## Why an AC reconnect can be missed (and why it is separate from 752.673 W)

An independent review challenged the replay harness and the link between the AC
mismatch and the 752,673 mW reading. **These are best treated as two distinct
observations.** The owner reported the 210 MHz lock and frozen high wattage on
a fresh AC boot on Fedora and on Windows (where Linux's
`rm_power_source_change_event` does not exist), before the Windows topology
override restored variable wattage. Even if NVML returns to AC and the ceiling
rises from 55 W to 80–130 W, 752.673 W remains ~5.8× above 130 W, so software
power capping would remain active.

Three earlier independent reviews examined NVIDIA R620, Legion ACPI and EC
behavior, and competing recovery explanations. The lead checked their claims
against the host, the [Linux AC driver](https://github.com/torvalds/linux/blob/v7.3/drivers/acpi/ac.c#L54-L159)
(compared against upstream `v7.3`, not Fedora's `7.3.7-300.fc45` source RPM)
and NVIDIA's public 620.73.04 sources. In the installed RPM Fusion
`nvidia-kmod-620.73.04-x86_64.tar.xz` archive, both `nv-acpi.c` and
`os-registry.c` (open and proprietary copies) matched tag `620.73.04` byte for
byte; `osapi.c`, `dynamic-power.c`, `osinit.c`, `kern_perf_pwr.c` and
`ctrl2080perf.h` are compiled into the tarball's prebuilt `nv-kernel.o_binary`
and were verified against the GitHub `620.73.04` tag instead.

1. Linux normally reevaluates `_PSR` on the power supply device when reading
   `online`. The [resume handler](https://github.com/torvalds/linux/blob/v7.3/drivers/acpi/ac.c#L243-L255)
   refreshes it and calls `power_supply_changed` on change, without emitting an
   `acpi_event` netlink message. NVIDIA separately [walks ACPI devices](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/nv-acpi.c#L299-L366)
   and retains the **last** direct `_PSR` match without checking the adapter
   ID or presence. One mains supply visible in Linux cannot establish that
   the firmware namespace has only one match.
2. NVIDIA requests [all notifications](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/nv-acpi.c#L196-L210)
   but its [handler](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/nv-acpi.c#L103-L145)
   acts on 0x80 and 0x00 only, ignores its `handle` argument in favor of
   global `psr_device_handle`, and treats any non-`1` `_PSR` value as Battery
   (`val == 0x1`). By contrast, Linux's [`acpi_ac_notify`](https://github.com/torvalds/linux/blob/v7.3/drivers/acpi/ac.c#L113-L138)
   uses `default:` with `fallthrough;` into the notify body, so it refreshes
   `_PSR`, emits `acpi_event` netlink and calls `power_supply_changed` for
   **every** notify code (`0x00–0xFF`), even if `acpi_ac_get_state` fails and
   sets `ACPI_AC_STATUS_UNKNOWN` (`ac.c:72`). Linux also documents a BIOS EC
   delay race (`ac.c:121-129`); Legion `82JQ` has no entry in `ac_dmi_table`
   (`ac.c:174-191`). The NVIDIA boolean negation is intentional. [The receiver](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/arch/nvalloc/unix/src/osapi.c#L1331-L1346)
   maps true to Battery and false to AC.
3. The [notification path](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/arch/nvalloc/unix/src/osapi.c#L4066-L4129)
   starts with `first_event_seen = NV_FALSE` and remembers the last event
   before lock acquisition or success, skipping duplicates for the lifetime of
   the loaded module (`RmShutdownAdapter` at `osinit.c:2614` does not reset
   those statics). If `gpumgrGetGpu(0)` returns `NULL`, the cache is poisoned
   while `rmStatus` remains `NV_OK` with no error log. Mobile
   [initialization](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/arch/nvalloc/unix/src/osinit.c#L2432-L2450)
   and [resume](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/arch/nvalloc/unix/src/dynamic-power.c#L2384-L2397)
   send the current value directly, bypassing that memory and discarding errors.
   Consequently, booting on AC alone does **not** arm suppression: an earlier
   awake `0x80`/`0x00` notification with `_PSR == 1` is required to latch
   `last_event_val = 0`. Separately, a stale Battery notification that reads
   `_PSR == 0` and blocks on `rmapiLock` during `RmInitAdapter` (notifier
   installed earlier at `osinit.c:2184`) or `RmPowerManagement` can overwrite a
   newer AC state without duplicate suppression. [Kernel performance code](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/perf/kern_perf_pwr.c#L292-L346)
   checks the state, forwards it to the physical resource manager (RM), and
   still emits `NV2080_NOTIFIERS_POWER_EVENT` even after an RPC error or on a
   same-state call. This internal call is outside the supported application
   interface.

### Offline reproduction

The [optional replay](../tests/test_power_source_replay.sh) takes an unpacked
[620.73.04 source tree](https://github.com/NVIDIA/open-gpu-kernel-modules/tree/620.73.04).
It copies and verifies SHA-256 on five local files (`nv-acpi.c`, `osapi.c`,
`dynamic-power.c`, `osinit.c` and `ctrl2080perf.h`) before extracting the
functions, SDK power-state definitions and mobile init/resume blocks into
temporary C11 code (cleaned up on `EXIT`, `INT` and `TERM`). Because
`nv-acpi.c` is extracted without its enclosing `#if defined(NV_LINUX_ACPI_EVENTS_SUPPORTED)`
guard, Fedora's installed `nvidia.ko.xz` was checked separately with `nm`:
`srcversion` and `.note.gnu.build-id` match the loaded module, and
`nv_acpi_get_powersource`, `nv_acpi_powersource_hotplug_event`,
`rm_power_source_change_event`, `first_event_seen.5`, `last_event_val.4`,
`RmPowerSourceChangeEvent`, `RmPowerManagement`, `RmInitAdapter` and
`kperfPerfSetPowerstate_KERNEL` are all defined. The test supplies a single
mobile GPU with non-zero handles, verifies all mock `control()` and `_PSR`
arguments, uses successful locks and runs against a mock RM. No driver, GPU or
network is required.

```sh
sh tests/test_power_source_replay.sh /path/to/open-gpu-kernel-modules-620.73.04
```

Each case starts a fresh process. AC and battery inputs are 0x80 notifications
with explicit `_PSR` values unless marked otherwise. `A` and `B` denote AC and
Battery calls to the mock. `X` denotes an injected rejection. All 16 expected
traces matched with GCC 16.2.1 (`-Wall -Wextra -Werror`) and GCC `-fanalyzer`
(ASan/UBSan skipped on this pass because `libasan`/`libubsan` are not
installed). Missing, extra-argument and altered inputs failed before the C test
could run.

| Inputs in order | Calls | Interpretation |
| --- | --- | --- |
| AC, battery, AC | `ABA` | Ordinary notifications propagate. |
| Resume on battery, AC | `BA` | A first AC notification propagates. |
| AC, resume on battery, AC | `AB` | The reconnect is suppressed because the previous notification was AC. |
| Same, then AC again and AC via 0x00 | `AB` | Repetition alone does not refresh the cache. |
| AC, resume on battery, battery, AC | `ABBA` | An intervening battery notification lets the reconnect through. |
| Resume on battery, AC via 0x01 | `B` | Device check alone is ignored. |
| Resume on battery, AC via 0x00 | `BA` | Bus check is accepted. |
| Battery, resume on AC, battery | `BA` | Suppression can happen in either direction. |
| Battery, rejected AC, AC | `BX` | An identical retry is skipped even after failure. |
| Init on AC, resume on battery, AC | `ABA` | Booting on AC alone does not set `first_event_seen`; reconnect still propagates. |
| Init on AC, AC, resume on battery, AC | `AAB` | An earlier awake AC notification arms suppression across battery resume. |
| Init on battery, AC | `BA` | Booting on battery then receiving AC propagates. |
| AC, battery via 0x00 | `AB` | Bus check is accepted for battery transitions as well. |
| AC, battery via 0x01 | `A` | Device check is ignored for battery transitions as well. |
| Battery, rejected AC, AC, battery, AC | `BXBA` | An intervening battery notification clears post-rejection suppression. |
| Missing GPU (`NULL`), AC, AC | *(empty)* | `gpumgrGetGpu(0) == NULL` poisons the cache while returning `NV_OK`. |

This demonstrates a missed update in the extracted code under specified
inputs. It does **not** establish that the laptop delivered these events,
that this was the active resume path, or that the dropped update changes
board power telemetry. A Linux power-supply change event is insufficient
evidence of the exact AML notification received by NVIDIA.

### Does this fit the host?

The last deep sleep of each of the two relevant boots was followed by a
battery discharge report near wake and charging later. In the current boot,
UPower recorded charging 29 seconds before sleep, discharging around resume
and charging about 46 seconds after resume. On the prior boot the last
pre-sleep observation was older and showed pending charge. Discharging
was recorded about two seconds after resume and charging about 58 minutes
later. This timing is compatible with the missed-update sequence. Neither
the raw notifications nor synchronized NVIDIA data at those transitions are
available. Battery history alone cannot distinguish a physical disconnect
from an EC reporting delay.

The kernel selected `deep` sleep, with zero observed runtime suspended time.
On this host `NVreg_EnableS0ixPowerManagement` is `0` and
`/proc/driver/nvidia/gpus/0000:01:00.0/power` reports S0ix platform support
not supported and disabled, so `rm_power_management`
(`dynamic-power.c:2717-2730`) takes the `RmPowerManagement` branch rather than
`RmGcxPowerManagement`. `NVreg_UseKernelSuspendNotifiers` is `1`, so
`nvidia-suspend.service` and `nvidia-resume.service` skip via `ExecCondition`
and `nv_pm_notifier` (`nv.c:4676-4710`) invokes `nv_set_system_power_state`
directly. On the prior boot (which started on AC online), `RmInitAdapter` alone
would not arm duplicate suppression unless an earlier awake `0x80`/`0x00` AC
notification had fired; UPower battery history cannot confirm that precondition
or the `ADP0` `_PSR` value at each edge. No matching power-source handler or RM
transition error was found in the six journals (though silent drop paths and
unverified `NV_PRINTF` log filtering limit that negative evidence).
The recurring ACPI missing-object message names `PB2`, while the GPU path
uses `GPP0.PEGP` and the mains path uses `ADP0`. No causal link was found.
Firmware tables are restricted to root. Their contents, any second `_PSR`
and the actual notification order remain unverified.

## What the power numbers establish

- The Legion's instantaneous value matches the upstream Windows
  [Dell trace](../evidence/analysis/nvml-rm-fallback-comparison-2026-11-07.md#more-records-in-the-instantaneous-response-and-a-short-load-test)
  to the milliwatt. The [candidate graph](../evidence/analysis/vbios-power-sense-comparison-2026-11-07.md#candidate-control-policy-and-measured-channel-graph)
  on that machine gives 746,573 + 6,100 = 752,673. The Windows trace also
  contains 752,672 and 752,673 for the average. A repeated cross-platform
  pattern makes a Linux display bug unlikely. The Linux observations provide
  no per-channel identities or proof of ADC saturation, a failed component,
  or which firmware stage generated the value.
- A [different RTX 3060 Laptop report](https://github.com/NVIDIA/open-gpu-kernel-modules/issues/1584#issuecomment-7703733743)
  (ASUS ROG Zephyrus G15) on 620.85.02 describes 752.67 W only on the first
  read after a pause, then about 15 W (and 55–57 W under load), **and** also
  reports identical `SW Power Capping` and `SW Thermal Slowdown` counters
  (146,922,158 µs each). That weakens thermal-throttling attribution on this
  Legion and points to 752.67 W as a GA106M saturation or unsettled-rail value.
  Here all 13 instantaneous samples, the separate follow-up and the later
  11,542 s query stayed at 752,673 mW (752.67 W).
- NVIDIA exposes shared [average and instantaneous fields in mW](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/common/sdk/nvidia/inc/class/cl00de.h#L270-L299)
  and [links shared memory to the GSP](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/gpu_user_shared_data.c#L321-L340).
  These structures cannot prove which path this NVML build used. NVIDIA-SMI,
  the toolkit, the independent C program and the energy counter can all agree
  while the underlying feedback is wrong.
- Another sample returned PowerMizer Adaptive, enforced/default/range calls
  successful at 55/80/1–130 W, legacy limit query and field 192 unsupported,
  and [recovery action](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/gpu.c#L7492-L7580)
  None. That last field provides no sensor validation. The reported value
  exceeds **every** available ceiling. Even a restored AC budget by itself
  could leave power capping active. No change to limits or clocks is justified.

## Recovery alternatives checked

| Candidate | Evidence and decision |
| --- | --- |
| Stale source after resume | Reproduced a possible cause in software. Test actual AC notifications and NVIDIA's response together before considering changes. A correct source alone would leave the wattage question open. |
| Platform policy | A [ThinkPad report](https://github.com/NVIDIA/open-gpu-kernel-modules/issues/1584#issuecomment-7203672447) describes a varying power budget after profile switches. It does not demonstrate recovery of a frozen wattage signal. Keep this Legion on its original balanced profile. |
| Adapter or EC | Charging supports external power and the confirmed adapter is listed for this model family. NVML did not report Undersized. A supply, cable or recognition fault remains possible. No EC commands, battery mode or profile changes. |
| Dynamic Boost controller | [NVIDIA documents separate AC and DC requirements](https://download.nvidia.com/XFree86/Linux-x86_64/620.73.04/README/dynamicboost.html). The [DC table request](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/rmapi/client_resource.c#L3748-L3782) can fail independently. An unbound NPCF device does not imply an absent interface because [the driver uses its ACPI pathname](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/nv-acpi.c#L785-L798). Host Dynamic Boost support is reported, but active policy is unverified. |
| Restarting or disabling `nvidia-powerd` | [One report](https://github.com/CachyOS/CachyOS-Settings/issues/203) combines disabling the service with reboot or driver reload on a different 82JU/3070. [Another](https://github.com/NVIDIA/open-gpu-kernel-modules/issues/1344) has DC errors but reaches 1935 MHz with about 55 W measured draw. Our 55 W is a limit. A restart [helped a different AC policy issue](https://forums.developer.nvidia.com/t/rtx-4050-laptop-stuck-in-p3-low-power-cap-when-ac-is-plugged-in-during-gpu-load-restarting-nvidia-powerd-fixes-it/375678) and [failed on a frozen 588 W case](https://github.com/NVIDIA/open-gpu-kernel-modules/issues/1237). [Closing a client that updated TGP](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/subdevice/subdevice.c#L139-L171) can unset the Dynamic Boost limit. No guarantee of restoring its prior state, so leave the service alone. |
| Driver change | The [620.85.02 public diff](https://github.com/NVIDIA/open-gpu-kernel-modules/compare/620.73.04...620.85.02) and the `621.73.04` prerelease (`osapi.c:4066`, `g_gpu_nvoc.h:6580`) leave the notification cache and the `gpuReadVbiosOverrideRegkeys` `NV_ERR_NOT_SUPPORTED` stub unchanged. Legacy `470.x` drivers are EOL and unsupported on Fedora 45's kernel 7.3.7. No update, downgrade, driver reload or reset attempted. |
| Proprietary vs open module | RPM Fusion's 620.73.04 tarball ships both `kernel/` (proprietary) and `kernel-open/` with identical `os-registry.c` and `nv-acpi.c`. In stock `kernel-open`, `gpuReadVbiosOverrideRegkeys` (`g_gpu_nvoc.h:6570`) returns `NV_ERR_NOT_SUPPORTED` and `vbiosOverrideArgs` (`gsp_init_args.h:104-108`) has no writers, so [the community loader](https://github.com/Panchovix/nvidia-linux-vbios-vix-loader) patches `kernel_gsp.c` and `registry.c`. The closed `kernel/nvidia/nv-kernel.o_binary` retains `"vbios"` / `"vbiosSource"` string references, but that path is undocumented, was not disassembled or executed, and proprietary non-GSP Windows drivers still show 752.67 W without an override. Replacing the NVIDIA module or loading a patched VBIOS remains outside the approved constraints. |
| NVML limits or clocks | `-pl` caps at 130 W (far below 752.67 W). On the upstream Dell, `-lgc` did not bypass the 210 MHz floor, and V/F curve offsets (such as `+1000 MHz`) only raise the clamped floor while leaving telemetry pegged and without real TGP regulation. Not a safe recovery path. |
| Lenovo firmware or board repair | `GKCN65WW` is the latest official Lenovo system BIOS for `16ACH6H`. Check Lenovo Support by serial number for any official `17AA:3A80` VBIOS update, though flashing multiple VBIOS images did not clear 752,673 mW on the upstream Dell. Component-level inspection and repair of the board's power-monitor circuit (see [repair leads](../evidence/analysis/power-monitor-repair-leads-2026-11-07.md)) remains the only identified path that can resolve a pegged input-rail reading across both OSes while preserving original protections. |
| New Windows release | [v3.0.0](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/releases/tag/v3.0.0), commit `8ff8f0d608daa63a9804d97da7d8da794a4604f5`, still [alters class-5 feedback](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/blob/v3.0.0/nv-210mhz-toolkit/src/core/vbios_patch.c#L86-L186) and [uses the Windows registry](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/blob/v3.0.0/nv-210mhz-toolkit/src/win32/win_gpu.c#L139-L146). This fails the protection requirements. Retain the approved v2.2.0 baseline. |

## Preparing a controlled observation

The lead verified **unprivileged** access to two different event streams.
The temporary probes were independent of the application. They made no
changes to the adapter, driver configuration, firmware or services.

- Linux [`acpi_event`](https://github.com/torvalds/linux/blob/v7.3/drivers/acpi/event.c#L49-L137)
  exposed `acpi_mc_group`. A passive Generic Netlink subscription succeeded.
  Filter kernel messages to class `ac_adapter` and device `ACPI0003:00`
  (ADP0). The [AC driver](https://github.com/torvalds/linux/blob/v7.3/drivers/acpi/ac.c#L108-L138)
  emits the event type and its own state sample. This can distinguish 0x01
  from 0x80 on ADP0. It cannot show NVIDIA's selected handle or cache.
- [`nvmlDeviceGetSupportedEventTypes`](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlEvents.html)
  returned `0xf19c`, including [`nvmlEventTypePowerSourceChange`](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlEventType.html)
  (bit 0x80, unrelated to the ACPI event number). Registration succeeded.
  A one-second wait returned 10, the expected timeout at idle. The event
  set was freed. Requery the source after any event. The [RM forwarding
  code](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/perf/kern_perf_pwr.c#L321-L345)
  can notify clients even after an RPC error. The notification alone cannot
  certify the physical RM accepted a change.
- A four-second combined check recorded four idle samples, with no observed
  transition. ADP0 stayed online, NVML Battery, 752,673 mW instantaneous,
  55 W enforced, mask 4 and 37 °C. Synthetic decoder checks covered event
  types 0x00, 0x01 and 0x80, truncated and malformed lengths, wrong family,
  missing terminators and unrelated devices. Real event delivery remains
  untested. The counters and status queries are sequential. The staged `watch`
  binary stops automatically if any event bit outside `0x5` (`GpuIdle` or
  `SwPowerCap`) appears, GPU temperature reaches 60 °C, or `BAT0` drops below
  40%; it does not currently record `memory_busy_pct` or cumulative `74`/`269`/`78`
  counters.

### Next decision requires the owner

Keep AC connected until the owner approves and a bounded capture is ready.
The 300 W slim-tip is confirmed. Check for any secondary supply, saved work,
adequate charge, a healthy battery, stable idle and the same already-active
device. Skip the test if a second supply is present or conditions are uncertain.
A source change can briefly affect display brightness, charging and performance.
Reconnect the same supply if safe. Stop on any unexpected behavior, heat,
brake or thermal event. No stress workload, suspend, reset or privilege is
needed.

During **one** ordinary owner-operated AC → battery → AC cycle while awake,
record at most 60 seconds. Use a common monotonic timeline for the two event
streams, ADP0, BAT0 rate, NVML source, enforced limit, raw average and
instantaneous power, clocks, utilization, temperature and event mask. Sample
about once per second and again on GPU source events. Record receipt times
and allow for reporting latency. Existing idle history cannot test direction
or propagation. Do not synthesize notifications.

- If ADP0 fails to follow the physical change, stop and investigate the
  adapter, connector and platform with Lenovo.
- If ADP0 follows both edges but NVML stays on Battery, compare event types
  and notification delivery. Two 0x80 adapter events make simple duplicate
  suppression less convincing if both reach NVIDIA with the expected values.
  Investigating the firmware namespace would need separate authorization.
- If NVIDIA returns to AC while the watts remain frozen, pursue the telemetry
  fault separately with the redacted trace. Preserve all limits.
- If both improve, check persistence, normal idle return and later throughput
  under separately agreed ordinary use before calling the GPU recovered.
  No workload has been tested on this host in Phase 2.

**Phase 2 Stock-Driver Decision** — No stock Linux driver path clears the
cross-OS `752,673 mW` reading; stock `nvidia-open` (`620.73.04` / `621.73.04`)
never populates `vbiosOverrideArgs`.

### Phase 3 Resolution — Verified In-Memory Recovery (`vix-loader`)

Following owner approval, the project enabled opt-in offline payload generation
(`build-offline`) and reversible in-memory `apply` / `rollback` / `check-reapply`
integration via [`nvidia-linux-vbios-vix-loader`](https://github.com/Panchovix/nvidia-linux-vbios-vix-loader)
with a separate GRUB BLS fallback entry (keeping Secure Boot Enabled, SELinux
Enforcing, and Fedora's original boot entry intact; never flashing GPU SPI):

- **Payload parity:** `dell-nv-210mhz-fix build-offline` generated a 484,864-byte
  `v2.1 Full Live Telemetry` image from the host's stock VBIOS backup matching
  the Windows-working patched image byte-for-byte and passing `vix-loader`'s
  GSP legacy-image check (`family=ampere`, `legacy_off=0x0`).
- **Post-reboot idle recovery:** `10.60–10.94 W` (was frozen `752.67 W`),
  `SW Power Cap: Not Active` (`0x1`), `AC / AC` source agreement, `80 W`
  enforced (`balanced`) / `115 W` enforced (`performance`).
- **4-engine load verification (`balanced` 95 W → `performance` 130 W):**
  - **3D Shaders (1080p GLES 3.2 Raymarching, 8 s):** `1,586.1 FPS` (`1,665 MHz`,
    `96.0 W`, `47.3 °C`) → **`1,760.6 FPS`** (**`1,837 MHz`**, **`131.7 W`**, `49.7 °C`).
  - **VRAM Bandwidth & Integrity (1.5 GiB GDDR6 STREAM, 5 s):** `321.5 → 321.7 GB/s`
    (`95.7%` of `336 GB/s` theoretical peak, `7,001 MHz`, **`0 / 8,192` errors**).
  - **NVENC 4K60:** HEVC `79.6 → 82.5 FPS`, H.264 `86.9 → 89.0 FPS` (`1,987 MHz`, `45 °C`).
  - **Sustained 25 s FP32 Compute:** `9.77 TFLOPS` (`1,545 MHz`, `94 W`, `53.0 °C`) →
    **`11.07 TFLOPS`** (**`1,747 MHz`**, peak `1,807 MHz`, **`128.9–130.1 W`**, peak
    **`56.2 °C`**), clean return to `P8 / 210 MHz / 11.6 W` in 4 s, **0 `NVRM: Xid` errors**.
- **Update automation:** `libdnf5-plugin-actions` + `nvbios system enable`
  verified (`nvidia-vbios-reconcile.service` exited `0/SUCCESS`, `"state": "ready"`).
  See [docs/linux.md](linux.md) for usage and Fedora MOK / `mokutil` notes.
