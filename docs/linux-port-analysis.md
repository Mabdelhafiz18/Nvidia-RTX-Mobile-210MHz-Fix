# Linux port analysis

**Decision on 2026-12-14** — No documented, reversible way to perform the Windows
repair safely on the stock R620 Linux stack has been established. The upstream
tool changes the feedback used to enforce current limits. Even a working image
loader would leave this safety problem unresolved. No Linux recovery, active
image readback, electrical validation or rollback has been demonstrated.
The [Phase 2 evidence log](linux-phase-2-recovery.md) covers subsequent
measurements and an offline reproduction of a missed AC update.

## Scope and provenance

At baseline selection on 14 December the [release list](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/releases) marked
[v2.2.0](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/releases/tag/v2.2.0) as the latest stable release.
This port remains pinned to v2.2.0 after v2.3.0 and v3.0.0 shipped on
15 and 16 December respectively.
The v2.2.0 commit is [`773b3879a7c0e1169b54b06b590a857bd6e73a53`](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/commit/773b3879a7c0e1169b54b06b590a857bd6e73a53).
At inspection, GitHub displayed 23 commits on the default branch and one commit
since release. The preceding v2.1.0 release links to
[`4653ba2`](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/commit/4653ba2a77dbd657961b67bc1b21a153849682ac).
v2.2.0 adds Turing opt-in and raw dual-bank support. The separate
`experimental/rtx-40-ada` branch is outside the stable baseline.

GitHub verified the fork parent and the v2.2.0 commit. The full clone passed
Git integrity checks. Its 22 release commits contain 433 files. Both LICENSE
files are identical GPLv3 texts. The later main commit changes documentation.
The Windows workflow in `.github/workflows/build-toolkit.yml` builds with
Zig and checks a candidate hash. It does not run on a feature branch push.
The 609,792-byte [readback](../evidence/analysis/live-kernel-debugger-2026-11-08.md#running-vbios-readback-resolves-saved-image-uncertainty--9-november)
from the upstream Dell matches a region of `257580.rom` (94.06.3B.00.0B).
The [upstream history](../RTX-Mobile-P8-Lock-Writeup.md#ruled-out)
identifies that version as a Mechrevo image used in a cross-flash experiment.
Treat it only as a parser fixture. It provides no factory recovery image for
either the Dell or this Lenovo.
The 13 binary and 20 profile fixtures include experiments, not trusted inputs.

The repository's [tools](../tools/README.md) include Windows NVML probes,
PE analysis, machine-specific switches and earlier offline builders.
They were inspected without execution. The [battery comparison](../evidence/analysis/battery-vs-gpu-power-2026-11-07.md)
reported roughly 55–62 W system discharge alongside 752.67 W GPU readings
on the upstream Dell. Its [RM comparison](../evidence/analysis/nvml-rm-fallback-comparison-2026-11-07.md)
and [energy investigation](../evidence/analysis/nvml-energy-counter-2026-11-07.md)
warn against treating correlated counters as independent power meters.
The [simulator lead](../evidence/analysis/nvidia-open-source-simulator-lead-2026-11-07.md)
offers no validated repair. [Monitor repair reports](../evidence/analysis/power-monitor-repair-leads-2026-11-07.md)
suggest a hardware hypothesis only. The [NVPCF experiment](../evidence/analysis/nvpcf-temporary-test-lead-2026-11-07.md)
did not resolve that Windows case and does not establish Linux service behavior.

The following paths are relative to `dell-210mhz-toolkit/` unless stated otherwise.

## Windows implementation

### Detection and diagnosis

In [`src/dell_nv_210mhz_fix.c`](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/src/dell_nv_210mhz_fix.c), `load_nvapi` loads the
system NVAPI library and resolves functions through `nvapi_QueryInterface`.
`gather_live_context` takes the first enumerated NVIDIA GPU with PCI data,
queries its name and firmware version and requests the running binary through
`get_vbios_image`. It bounds the returned size, copies the bytes, computes
SHA-256 and calls `analyze_vbios`. A version string alone cannot establish what
bytes the driver loaded.

`is_ampere_mobile_did` includes 0x2410 through 0x25ff. `is_turing_mobile_did`
checks 0x1e90–0x1ef7, 0x1f10–0x1f55, 0x2191 and 0x21d1. Manufacturer text or
subsystem vendor 0x1028 determines Dell eligibility. Lenovo 10de:2560 with
subsystem 17aa:3a80 passes the Ampere range and falls under the non-Dell
opt-in. PCI matching by itself says nothing about board topology or safety.

`load_nvml` resolves NVML separately. The code uses index zero for clocks,
power, limit, temperature and clock-event reasons. That handle can describe a
different device on multi-NVIDIA systems. Individual query failures can leave
zeroed values. `cmd_diagnose` prints a snapshot and tests mask 0x4. There is no
sustained-load classifier in the Windows diagnostic. `cmd_check_reapply` uses
the running image's topology. Its absent-state path also covers parse failure,
so Linux needs an explicit failure for unverifiable state.

[`src/common_win32.h`](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/src/common_win32.h) contains the portable SHA-256 routines
and Win32 SMBIOS, AC status, elevation, path, process and file helpers.
`wmain` and `print_usage` implement case-insensitive dispatch, simple text
prompts and the numbered console. See the [command matrix](linux-feature-parity.md).

### Image analysis and safety decision

1. `analyze_vbios` scans 512-byte boundaries for 55 AA and PCIR, checks NVIDIA
   legacy image length and additive checksum, and accepts a second image only
   when vendor, device and size match. It records the first bank boundary and
   recognizes an intervening EFI GOP image. Matching metadata does not prove
   identical banks.
2. `translate_bit_ptr` accounts for placement of the legacy image and EFI gap.
   The analyzer follows the BIT P v2 token to Power Budget 0x30 and Power
   Topology 0x20. It checks the selected TGP policy, sum channel, relationships
   and constant source. It inventories current-sense and silicon channels,
   derives chip and board relationships and recognizes two modification patterns.
3. `patch_and_relocate_vbios` estimates total power using weighted silicon
   readings and a fixed term when suitable sources and slots are available.
   The fallback uses a constant. Both paths attenuate class-5 current feedback.
   The [technical guide](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/blob/main/dell-210mhz-toolkit/docs/01-DELL-NVIDIA-210MHZ-FIX.md)
   explicitly describes suppressing an 8 A policy. A responsive estimate cannot
   certify the board's actual input current. Neither modification is acceptable.
4. The builder compensates for the additive checksum delta, omits prefixes,
   duplicate-bank data and the EFI gap, trims qualifying raw flash padding,
   and enforces a 512 KiB ceiling. A checksum and file hash prove neither
   firmware authenticity nor safe power regulation.

For offline reuse, validate every span before forming a pointer. Bound the
directory to the legacy image and translated tables to the selected bank.
Check both relationship indices in a wider type before testing adjacency.
The upstream pair check narrows `rf + 1` to a byte. Include boundary cases,
wraparound, overlapping banks, bad checksums, missing tokens, truncated records
and malformed lengths in negative tests. Never use a parsed file as proof of
the active driver state.

### Driver handoff and recovery

- `find_nvidia_gpu_registry_target` uses SetupAPI to locate a display-class key
  and PnP instance. `cmd_apply` checks admin rights, AC, family and vendor
  gates, existing override and topology before staging. It saves
  `backups/stock-vbios-backup.bin` and `backups/patched-relocated-vbios.bin`.
- `create_rollback_tasks` arms boot and approximately two-minute rollback tasks
  before `RegSetValueExW` writes the binary `vbios` value. The registry survives
  process exit. The program has no need to flash the GPU's SPI storage.
  `reg_get_vbios_info` checks the staged hash. `restart_gpu_device_pnp` invokes
  Windows PnP restart, then the program waits 1.5 seconds and checks the
  running image hash via NVAPI.
- For the live estimate, when NVML is available, over 220 W or software
  capping at or below 350 MHz fails the health check. Those are Windows
  heuristics, unsuitable as universal electrical limits. The interactive
  confirmation window is 60 seconds, separate from the scheduled timer.
  A failed health check rolls back. It does not silently retry the static mode.
- `cmd_rollback` removes the registry value and clears tasks. It attempts
  device restart if a target is available. A fallback scans display keys,
  and restart failure can still yield a success exit. Linux must require exact
  identity and independently verified restoration.
- `cmd_toggle_guard` manages a scheduled task. `cmd_guard_loop` polls every
  three seconds and requests rollback after five hot samples at or above 87 °C.
  A cooler reading resets the count. A failed read can leave the count intact.
  A temperature watchdog cannot replace current protection.

### Companion and regression testing

In [`src/ab_clean_curve.c`](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/src/ab_clean_curve.c), `parse_cfg_sections` and
`lookup_point` decode saved profiles. `cmd_inspect` can also read Afterburner
shared memory via `inspect_live_macm`. `cmd_build` requires an unmodified
Profile1, checks voltage grid points and curve monotonicity, writes a slot
and creates a marker. `cmd_restore` restores the whole saved configuration
and removes the marker. The Windows backup is keyed by slot and its initial
write result is unchecked. Require verified input-specific backups and isolated
Linux copies for every offline change. Do not touch Windows files or processes.

[`build.ps1`](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/build.ps1) builds both executables using Zig's
x86_64 Windows GNU target and C11 with warnings as errors. When available,
`evidence/runs/nvapi-running-vbios-20261109.bin` at the repository root drives
two 516,608-byte hash comparisons. The script also invokes live diagnosis and
Afterburner inspection. Its conditional profile test removes a backup directory
under the output tree. Keep regression builds isolated from real profiles
and backups. Windows runtime tests were not executed.

## Linux driver evidence

### Which paths could carry a running image?

| Mechanism | Evidence and conclusion |
| --- | --- |
| Linux RM configuration | [`nv-reg.h`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/nv-reg.h#L257-L276) describes per-device binary data. [`os-registry.c`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/os-registry.c) parses a device-specific entry in `nv_parse_per_device_binary_option_string` and imports data in `nv_write_binary_registry_file`. The generic importer gives no documented Windows-style `vbios` semantics. |
| GSP initialization | In [`kernel_gsp.c`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/gsp/kernel_gsp.c#L5942-L6009), `_kgspEncodePackedRegistryKeys` skips individual binary values over 4,096 bytes. `_kgspEncodeSystemInfo` uses that encoder, and [`kgspSendInitRpcs_IMPL`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/gsp/kernel_gsp.c#L6364-L6385) submits initialization data. A 516,608-byte reference output cannot fit as a single value on this path. Separately, [`gpuReadVbiosOverrideRegkeys`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/generated/g_gpu_nvoc.h#L6570-L6572) returns `NV_ERR_NOT_SUPPORTED`, and [`vbiosOverrideArgs`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/inc/kernel/gpu/gsp/gsp_init_args.h#L104-L108) has no writers in stock `620.73.04`. |
| Firmware startup | [`kvbiosExtractFwsecUcode`](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/vbios/kern_vbios.c#L1211-L1237) obtains a ROM for firmware extraction and releases its copy. The [GSP documentation](https://download.nvidia.com/XFree86/Linux-x86_64/620.73.04/README/gsp.html) describes firmware operation. Neither establishes a supported application-supplied VBIOS, readback or restore contract. |
| Linux PCI ROM | The [kernel ABI](https://docs.kernel.org/PCI/sysfs-pci.html) normally requires writes to enable and disable ROM reads. Device ROM bytes do not prove which bytes RM consumed. Exclude from default diagnostics. |
| NVML and NVSMI | [Queries](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceQueries.html) expose `nvmlDeviceGetVbiosVersion`. No documented active binary replacement, byte-for-byte verification or power sensor recalibration was identified among [device commands](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceCommands.html). [GPU reset](https://docs.nvidia.com/deploy/nvidia-smi/) is disruptive, platform-dependent and can fail. |
| Modified driver | The [community VBIOS loader](https://github.com/Panchovix/nvidia-linux-vbios-vix-loader) requires driver and startup changes excluded by this project's safety constraints. It cannot establish stock-driver support. |

The installed RPM Fusion source archive and module parameters corroborate the
Linux interface. The [PCI probe](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/kernel-open/nvidia/nv-pci.c#L1489)
parses device-specific configuration. [GSP startup](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/src/nvidia/src/kernel/gpu/gsp/kernel_gsp.c#L6335-L6353)
prepares registry state before encoding system information.
The [NVIDIA R620 source tree](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/620.73.04/README.md) provides the RM
and GSP context. The exact-tag Unix registry packaging implementation could
not be retrieved here. The analysis does not rule out private driver internals.
No undocumented registry key, IOCTL, firmware substitution or module experiment
is authorized. No reliable dead-man rollback was established. A Btrfs snapshot
cannot verify or restore a running GPU's state.

### Physical observations from Fedora

| Read-only check | Observed result |
| --- | --- |
| OS and platform | Fedora 45 x86_64, 7.3.7-300.fc45.x86_64, Legion 5 Pro 16ACH6H, Ryzen 7 5800H, balanced, AC online. KDE Wayland environment. |
| PCI and driver | AMD 1002:1638 is the boot display. GA106M 10de:2560, 17aa:3a80 at 0000:01:00.0 is bound to `nvidia`. The NVIDIA open kernel module, reported GPU firmware and installed NVML are all 620.73.04. VBIOS version 94.06.13.40.81. |
| Driver stack | `nvidia`, `nvidia_modeset`, `nvidia_drm`, `nvidia_uvm` loaded. No per-device binary option configured in the inspected driver parameters. RPM verification succeeded for the running kmod package, CUDA utilities, CUDA libraries and power package with scripts and remapped owner/group checks excluded. |
| Security | Secure Boot enabled. SELinux enforcement flag 1 on selinuxfs despite a conflicting sandbox `getenforce` result. No security setting changed. |
| Runtime power | PCI control auto, D0 active, runtime suspended time zero in the current observation. NVIDIA reports RTD3 disabled by default and Dynamic Boost supported. See [runtime PM](https://download.nvidia.com/XFree86/Linux-x86_64/620.73.04/README/dynamicpowermanagement.html). |
| Power service | Enabled with a populated service cgroup and D-Bus connection logged. CPU frequency control and nominal frequency attributes readable on all 16 logical CPUs. The three inspected boots each logged DC table and controller errors. No matching NVRM Xid lines were seen in those kernel journals. |
| Live values | Four host samples on 14 December showed 752.67 W average and instantaneous, P8, 210/405 MHz, 0% GPU utilization and active SW Power Cap. No current thermal or brake flag. The software thermal counter increased despite the inactive flag. Treat this discrepancy as unresolved. |
| Follow-up | 15 December, AC online, GPU 37.31 °C, 0% utilization, 210 MHz and 752.67 W. Enforced 55 W, default 80 W, earlier maximum 130 W. NVIDIA recovery action None. No under-load test performed. |

Package provenance was checked locally with `rpm -qf`. RPM Fusion supplies
`nvidia-smi` in `xorg-x11-drv-nvidia-cuda`, NVML in
`xorg-x11-drv-nvidia-cuda-libs` and the power daemon in
`xorg-x11-drv-nvidia-power`. See the [packaging specification](https://github.com/rpmfusion/xorg-x11-drv-nvidia/blob/master/xorg-x11-drv-nvidia.spec).
The service and the proprietary user-space library can coexist with NVIDIA's
open kernel module. Package consistency cannot certify a functioning sensor.

## Root cause and recovery criteria

The abnormal reported power persisted across hours. An actual 752 W draw is
implausible. The low idle clock alone cannot verify a load lock. The [driver recovery field](https://docs.nvidia.com/deploy/nvidia-smi/)
requested no action. Neither changing the configured budget nor resetting
clocks recalibrates a sensor. A device reset has no documented benefit for this
reading and could interrupt the desktop. A different enforced limit can reflect
other platform constraints. Check the OEM supply and compare ordinary workload
traces before attributing this to Dynamic Boost. Seek NVIDIA or Lenovo diagnosis
if it persists. No service, module, firmware or power changes were performed.

The [SW Power Cap event](https://docs.nvidia.com/deploy/nvidia-smi/) indicates
software power scaling is reducing clocks. The event alone cannot distinguish
an accurate overload reading from a faulty input. On supported systems
`nvmlDeviceGetPowerSource` can also distinguish [undersized input from AC or battery](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceEnums.html).
Treat unsupported source queries as unknown even if Linux reports mains online.

The reported persistent 210 MHz state with implausibly high frozen watts and
software power capping under load is consistent with the upstream symptom.
The [investigation](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/blob/main/RTX-Mobile-P8-Lock-Writeup.md)
and [Dell experiment](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/blob/main/evidence/analysis/slope-override-results-2026-11-11.md)
leave the origin of the reading and the controller's precise response open.
Successful Windows boost and changing displayed watts do not locate the cause.

| Hypothesis | Discriminating evidence |
| --- | --- |
| Idle, iGPU work or a transient wake reading | Verify work on the exact dGPU. Separate the first sample. A [related Lenovo case](https://forums.developer.nvidia.com/t/nvidia-smi-driver-version-570-on-ubuntu-24-04-shows-wrong-power-consumption-when-running-for-the-first-time/326408) describes a transient 752 W reading. |
| Adapter, cooling or platform restriction | Compare OS mains status with NVML source, including undersized input where supported. Check the actual adapter against [Lenovo specifications](https://download.lenovo.com/pccbbs/pubs/legion_5pro_16ach6h/html_en/EN/product_features_specs_5_pro.html). Distinguish [thermal and brake events](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlClocksEventReasons.html) from software power capping. Stop if thermal or brake events appear. |
| Dynamic Boost | [NVIDIA](https://download.nvidia.com/XFree86/Linux-x86_64/620.73.04/README/dynamicboost.html) describes CPU/GPU power allocation and separate AC/DC requirements. DC controller errors do not prove AC failure. A [different Legion report](https://github.com/CachyOS/CachyOS-Settings/issues/203) implicates the service, while [similar errors](https://github.com/NVIDIA/open-gpu-kernel-modules/issues/1344) coexist with high clocks. No service change or reboot was attempted. |
| Persistent telemetry or driver fault | Repeated fixed, implausible power across changing confirmed load, with sustained low clocks and software power capping, warrants vendor investigation. These data cannot isolate board sensing, firmware, driver processing or an OEM limit. Do not increase limits or force clocks. |

### What the native program measured

Repeated native diagnosis and Markdown reports on 15 December matched PCI,
firmware, P8, 210/405 MHz, 0% utilization, 752.67 W and software cap mask 0x4.
The configured limit call returned unavailable. Enforced, default and maximum
limits were 55, 80 and 130 W respectively. The Linux adapter uses
[`nvmlInit_v2`](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlInitializationAndCleanup.html)
only after confirming a single active NVIDIA display device. During bring-up,
NO_ATTACH produced PCI lookup error 6 on this driver. Lazy initialization
succeeded with exact PCI and subsystem verification. Under the sandbox,
initialization failed with code 9 and the program correctly retained static data.

**The adapter and GPU disagree.** Linux ADP0 was online, including at boot.
[`nvmlDeviceGetPowerSource`](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceQueries.html)
repeatedly reported Battery. A [different laptop report](https://forums.developer.nvidia.com/t/rtx-4050-laptop-stuck-in-p3-low-power-cap-when-ac-is-plugged-in-during-gpu-load-restarting-nvidia-powerd-fixes-it/375678)
describes stale policy after an AC transition. That could help explain a reduced
budget, but does not account for a 752.67 W reading. The separate DC-controller
errors and conservation mode do not establish cause. We have no evidence
that restarting a system service would restore credible sensor feedback or
preserve the existing policy on this machine. No such action was taken.

Compare the OS and GPU source fields during normal AC use with a known-good,
correctly rated supply. If they converge, separately check whether the anomalous
wattage and software cap persist. An ordinary workload showing sustained
utilization on the selected GPU can distinguish an idle clock from a lock.
Retain redacted samples for Lenovo and NVIDIA. No forced power-source changes,
stress tests, driver reloads or service restarts are part of this procedure.

### Read-only validation on the host

Use this Fish example only on the inspected single-NVIDIA hybrid configuration.
The guard requires a control device, matching PCI identity, the NVIDIA driver
and an active GPU. A status check cannot prevent a state change during lookup.
The unprivileged query samples once per second and can keep the GPU awake.
Observe normal user-initiated activity only. The timeout ends the query alone
and normally returns 124. Never start a stress workload automatically.

```fish
set -l bdf 0000:01:00.0
set -l gpu /sys/bus/pci/devices/$bdf
if test -c /dev/nvidiactl
    and test "$(cat $gpu/vendor)" = 0x10de
    and test "$(cat $gpu/device)" = 0x2560
    and test "$(cat $gpu/subsystem_vendor)" = 0x17aa
    and test "$(cat $gpu/subsystem_device)" = 0x3a80
    and test "$(readlink -f $gpu/driver)" = /sys/bus/pci/drivers/nvidia
    and test "$(cat $gpu/power/runtime_status)" = active
    timeout 45s nvidia-smi -i $bdf -q -d PERFORMANCE,POWER,CLOCK,TEMPERATURE,UTILIZATION -l 1
else
    echo 'Skipped sampling. Check NVIDIA access, PCI identity, driver and runtime state.' >&2
end
```

1. Note the first sample, then observe idle, ordinary work on the dGPU and a
   return to idle. Capture phase boundaries and a workload throughput measure.
   Compare average and instantaneous readings separately where present.
   [NVML](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceQueries.html) averages GA106 power over one second.
2. Compare configured, enforced and default limits where exposed. Record
   thermal, brake, idle and software cap bits independently. Preserve unavailable
   values as unknown. Avoid publishing raw logs, UUIDs, serials or personal data.
3. If the problem persists, provide a redacted trace with the matched driver
   stack and AC conditions to the vendor for diagnosis. Obtain separate approval
   before any service, driver, power or other privileged experiment.
4. Require repeatable recovery of actual throughput, responsive plausible
   telemetry, intact protections, normal idle return and a verified way back
   to the original state. No such remedy has passed these criteria here.
