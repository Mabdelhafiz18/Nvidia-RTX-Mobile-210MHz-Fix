# Linux feature parity

Verified fork baseline [v2.2.0](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/releases/tag/v2.2.0),
[`773b3879a7c0e1169b54b06b590a857bd6e73a53`](https://github.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/commit/773b3879a7c0e1169b54b06b590a857bd6e73a53).
**Native Linux port (diagnosis, offline builder, and opt-in in-memory `apply` / `rollback` via `nvbios`).**
Fedora 45 tests cover all supported paths, mock `nvbios` transactions, and real-hardware
in-memory recovery on RTX 3060 Laptop (`balanced` 95 W and `performance` 130 W,
Secure Boot Enabled, SELinux Enforcing). Windows Task Scheduler guard commands remain
Windows-only. [Build and usage](linux.md).
The [Phase 2 evidence](linux-phase-2-recovery.md) documents the stock-driver audit.

The tables reference the tagged upstream
[primary program](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/src/dell_nv_210mhz_fix.c),
[shared header](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/src/common_win32.h),
[companion program](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/src/ab_clean_curve.c) and
[build script](https://raw.githubusercontent.com/SimphiweGithub/Nvidia-RTX-Mobile-210MHz-Fix/v2.2.0/dell-210mhz-toolkit/build.ps1).
The [driver investigation](linux-port-analysis.md) gives the supporting Linux
sources, physical observations and recovery criteria.

## dell-nv-210mhz-fix

| Feature | Windows implementation | Linux counterpart and classification | Status | Verification and limitations |
| --- | --- | --- | --- | --- |
| No arguments | `wmain` loops over text choices 1–6 and Q. Shows privilege level, reads first character, ends on Q or EOF. | Directly supported. Retain v2.2 header, line order, prompts, text separators and labels. Mark unavailable actions and return to menu. | Implemented | Menu, quit, EOF and blocked actions tested with scripted input. |
| `help`, `-h`, `--help` | `print_usage` returns through the success branch. Case-insensitive command matching. | Directly supported. Retain usage and aliases, omit .exe on Linux, label restrictions. | Implemented | All help aliases and unknown-command exit 1 tested. |
| 1, `diagnose` | `cmd_diagnose(0)` renders platform, GPU, telemetry, Windows registry and topology sections. | Alternative mechanism. Retain the sections and explicitly state when a field has no Linux data source. | Implemented | Native diagnosis ran on the Legion. Missing GPU exits 1, incomplete readings are labeled. |
| `diagnose --report`, `report` | `cmd_diagnose(1)` prints Markdown. | Directly supported. Escape untrusted fields, omit identifying values and raw paths. | Implemented | Both forms matched with mock readings. Native Markdown verified on the GPU. |
| OEM and GPU checks | `read_smbios_info`, `is_ampere_mobile_did`, `is_turing_mobile_did`, subsystem vendor. | Alternative mechanism. Use DMI and display-class PCI functions, vendor 10de. Require an unambiguous PCI address and verify subsystem IDs. | Implemented | Lenovo 2560 is within the range. No live topology or model-wide compatibility established. |
| Power source and admin checks | `is_ac_power_online`, `is_running_as_admin`, `relaunch_as_admin`. | Alternative mechanism. Read mains status and compare with reported GPU power source. No elevation or write authorization inferred from UID. | Implemented | Host AC online, NVML Battery. Disagreement warning reproduced. Unknown and battery paths mocked. |
| Telemetry | `load_nvml` and `gather_live_context` read core, memory, watts, limit, temperature and event mask. | Directly supported where available. Dynamically load NVML, use the PCI bus handle and verify reported identity. Preserve per-query errors. | Implemented | Host readings matched NVIDIA-SMI at 752.67 W, 210 MHz and SW Power Cap. Current limit unavailable via the legacy NVML call. Mock tests cover initialization, permission, identity, missing symbols and cleanup. |
| Driver and VBIOS versions | NVML driver string and NVAPI firmware version. | Directly supported. NVIDIA procfs and NVML version calls. | Implemented | Local procfs and host NVML values checked. Missing library and sleeping device tested. |
| Active binary, hash, topology | NVAPI `get_vbios_image`, `sha256_hex`, `analyze_vbios`. | Unsupported for active Linux image. Never substitute version, raw PCI ROM or an offline file. | Blocked | No documented readback of the complete loaded bytes found. |
| Offline inspection | SHA-256 and `analyze_vbios` parse legacy PCI, EFI, BIT, budget and power topology. | Directly supported on supplied files. Reuse the portable parser with bounded input and bank checks. | Implemented | Upstream readback and dual-bank tests passed with corruption checks and 2,400 deterministic mutations. No claim of signature verification. |
| `build-offline` with input and output paths | `cmd_build_offline` constructs and saves an altered image. | Opt-in offline generator. Reuses shared `patch_and_relocate_vbios` with atomic output, same-file/symlink/special-file guards, and `vix-loader` GSP payload verification (`<= 512 KiB`, single legacy PCIR image, zero checksum). Never flashes SPI or modifies live GPU state. | Implemented (opt-in offline generation) | Byte-for-byte parity verified against upstream `v2` (`E9D259D4...`) and `v1 --static-6w` (`8BCEBB31...`) 516,608-byte golden hashes, plus dual-bank, custom-weight, symlink, in-place, FIFO and output-preservation tests. |
| 2, `apply` | `cmd_apply` checks AC, admin, PCI, existing override and topology. Uses estimated power or automatic fallback. | Alternative mechanism via `nvbios` (`nvidia-linux-vbios-vix-loader`). Checks AC, root (unless `--dry-run`), Dell/Turing gates, PCI VID:DID match, builds & GSP-verifies payload, and runs `nvbios system prepare/install/enroll/reconcile[/enable]` via `fork+exec` (no shell) into a separate GRUB fallback entry. | Implemented (opt-in via `nvbios`) | Tested gates, `--dry-run`, atomic staging, golden SHA-256, 5-step mock execution, and error stop in `tests/test_cli.py`; verified live on RTX 3060 Laptop up to 130 W. |
| 6, `apply --static-6w` | Forces constant-channel mode. | Supported via `apply --static-6w` / menu option `6` with the same `nvbios` workflow. | Implemented (opt-in via `nvbios`) | Tested against upstream v1 golden SHA-256 (`8BCEBB31...`). Never reports fixed watts as live measurements. |
| Override options | `--allow-non-dell`, `--allow-turing` are apply-only. Both builder and apply recognize `--static-6w`, `--msvdd-weight`, `--nvvdd-weight`. | Directly supported parsing plus Linux-only `--vbios`, `--driver-source`, `--signing-key`, `--signing-cert`, `--kernel`, `--work-dir`, `--enable-hooks`, `--dry-run`. | Implemented | Tested boundaries (50..250), custom weights (`100/140`), invalid kernel/path rejection, and non-root `--dry-run`. |
| Windows registry delivery | SetupAPI lookup, `RegSetValueExW`, hash check and PnP restart. | Alternative mechanism: `nvidia-linux-vbios-vix-loader` patches `nvidia-open` to load the verified payload into GSP in memory via `NVreg_RegistryBinaryFilePerDevice` + separate GRUB BLS entry. | Implemented (via `nvbios`) | Verified on Fedora 45 (`nvidia-open 620.73.04`, Secure Boot Enabled, SELinux Enforcing, `484,864` bytes staged for GSP). |
| Backup and keep prompt | Stock and candidate files, boot rollback task, timed rollback task and 60-second confirmation. | Alternative mechanism: atomic backup + patched files in `/var/lib/dell-nv-210mhz-fix/`, separate GRUB boot entry keeping the stock distribution entry as fallback, and `nvbios` `driver-drift` fail-safe. | Implemented (via GRUB fallback) | Verified stock Fedora entry remains intact and bootable; never auto-reboots or flashes SPI. |
| 3, `rollback`, `rollback --auto` | `cmd_rollback` deletes a registry value and attempts PnP restart. | Alternative mechanism: runs `nvbios system disable` (or `uninstall` with `--uninstall`) via `fork+exec` to disable hooks and restore the normal boot entry; supports `--dry-run`. | Implemented (via `nvbios`) | Tested non-root error, `--dry-run`, live `disable`, and `--uninstall` in `tests/test_cli.py`. |
| `check-reapply` | `cmd_check_reapply` returns 0 for detected patch, 2 for absent or unparsed image, 1 for missing GPU. | Alternative mechanism: reads `/sys/module/nvidia/parameters/NVreg_RegistryDwordsPerDevice` for active `vix-loader` override and invokes `nvbios system status` when run as root. | Implemented | Verified on live host (`ACTIVE, 484864 bytes`) and in `tests/test_gpu.sh` + `tests/test_cli.py`. |
| 4, 5, `enable-guard`, `disable-guard` | `cmd_toggle_guard` creates or removes a Windows scheduled task. | Unsupported until effective rollback exists. | Blocked | Return 1. Do not install system services or modify existing ones. |
| Internal `guard-loop` | `cmd_guard_loop` polls NVML every three seconds. Five hot samples at ≥87 °C request rollback. | Temperature queries directly supported. Automatic recovery unsupported. | Policy unit tested, daemon blocked | Tested hot streak, cooler reset and unavailable samples. No Linux watchdog installed. |

Use [NVML initialization and cleanup](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlInitializationAndCleanup.html)
and [device queries](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlDeviceQueries.html) only after checking
runtime power status. Skip probing sleeping or unknown devices.
`nvmlDeviceGetHandleByPciBusId_v2` can initialize the target and additional
SLI devices. Defer live queries if that could wake a peer. In MPS locality-domain
mode, multiple handles can share a bus ID. Reject ambiguous targets.
An active-state check cannot guarantee the device stays active throughout a
query. Never fill missing readings with zero. A single idle sample cannot
classify a persistent lock.

## ab-clean-curve

| Feature | Windows implementation | Linux counterpart and classification | Status | Verification and limitations |
| --- | --- | --- | --- | --- |
| Menu | `wmain` maps 1 to inspect, 2 to cool slot 4, 3 to balanced slot 5, 4 to custom input and Q to exit. | Directly supported presentation. Require a private working copy for profile changes. | Implemented | Preset, custom input, inspection and quit tested. Linux requests the offline source directory. |
| `inspect [--profiles-dir <dir>]` | `find_nvidia_cfg_in_dir`, `parse_cfg_sections` and `cmd_inspect` read saved curves. | Alternative mechanism. Allow explicit offline data only. | Implemented | All 20 upstream profiles inspected. Ambiguity, malformed values and duplicate fields tested. |
| Live curve and process control | `inspect_live_macm` reads Windows shared memory. `stop_afterburner_if_running` closes the process for live edits. | Unsupported. No automatic discovery of Windows installations, process control or live writes. | Blocked | Mark live data unavailable even with a valid saved profile. |
| `build` | `cmd_build` checks Profile1, grid, compensation and monotonicity, then writes a slot and marker. | Alternative mechanism. Operate on a private local copy. Preserve input, verify backup, replace transactionally. | Implemented | Tested input isolation, interrupted staging, links, lock contention and slot arithmetic. |
| Companion arguments | `--profiles-dir`, `--slot`, `--mv`, `--mhz`, `--mem-mhz`, `--thermal-comp`. | Directly supported parsing. Retain defaults and validate finite numeric inputs. | Implemented | Defaults are slot 5, 850 mV, 1850 MHz, +300 MHz memory, 28 MHz compensation. These describe file processing only. |
| `restore --slot <2-5> [--profiles-dir <dir>]` | `cmd_restore` selects a slot backup, restores the configuration and removes a marker. | Alternative mechanism. Verify original identity and backup integrity before restoring the private copy and prior marker state. | Implemented | Tested successful restore, changed input, edited copies, backup corruption, symlinked markers and repeated restore. |

Preserve the difference between displayed suggestions and parser limits.
`cmd_build` checks slot 2–5, a profile grid point at 750–1000 mV, clock
1200–2200 MHz and memory offset 0–1000 MHz. The interactive prompt suggests
0–500 MHz for memory. Exercise both boundaries and off-grid inputs in tests.
These ranges describe the Windows parser and do not establish safe hardware settings.

## Build and scope

The GNU Make build produces two Linux x86_64 C11 executables.
NVML is dynamically loaded. Neither executable needs X11 or the CUDA SDK.
See [native tests](../tests), [driver evidence](linux-port-analysis.md)
and the [Fedora guide](linux.md). Historical machine-specific scripts are
retained as Windows investigation artifacts.

Linux `apply` and `rollback` support `--dry-run` to validate hardware gates,
build/verify the payload in memory, and preview the exact `nvbios` commands
without requiring root or modifying system state.
