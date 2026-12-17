# NVIDIA RTX Mobile 210 MHz Fix on Linux

**Native Linux port of v2.2.0 (diagnosis + opt-in offline payload builder).**
The Linux binaries identify the GPU, report power anomalies, and can generate a
verified `<= 512 KiB` offline VBIOS payload (`build-offline`) compatible with
in-memory Linux GSP loaders such as
[nvidia-linux-vbios-vix-loader](https://github.com/Panchovix/nvidia-linux-vbios-vix-loader).
Direct live `apply`, `rollback`, `check-reapply`, and watchdog commands remain
disabled on Linux. Do not flash generated images to GPU SPI storage, and do not
use the historical Windows scripts or example ROMs on your laptop.
See [Phase 2](linux-phase-2-recovery.md) for the raw idle measurements,
source-event tests and remaining hardware questions.

## Fedora 45 x86_64

From the repository root, check prerequisites and install only missing packages.

```fish
rpm -q gcc make glibc-devel python3
sudo dnf install gcc make glibc-devel python3
make
make test
```

Python runs tests only. Use a recent GCC supporting `-fhardened`. On an existing
RPM Fusion driver installation, check `rpm -q xorg-x11-drv-nvidia-cuda-libs`
for NVML and `rpm -q xorg-x11-drv-nvidia-cuda` for optional NVIDIA-SMI.
The programs need no CUDA toolkit, X11, root access or background service.
Do not change a working driver, Secure Boot or SELinux to run them.

```fish
./build/dell-nv-210mhz-fix
./build/dell-nv-210mhz-fix diagnose
./build/dell-nv-210mhz-fix diagnose --report
```

The first command opens the original menu. Use 1 for diagnosis or Q to exit.
`report` aliases `diagnose --report`. Review the Markdown for personal details
before sharing. Diagnosis returns 0 for a uniquely identified GPU even when
some measurements are unavailable. Missing or ambiguous hardware returns 1.
A family match does not establish that an override would be safe.

The tool checks PCI identity and runtime power state before using NVML. It
skips inactive or unknown states. Polling an active GPU may delay suspension.
If values are unavailable, check the binding with `lspci -nnk`, the userspace
driver version and device access. A sandbox can hide NVIDIA device nodes.
Use the host terminal, without sudo. The program refuses ambiguous NVIDIA
display devices and MPS locality enumeration.

## Reading the results

On a hybrid AMD/RTX 3060 Legion 5 Pro 16ACH6H, Fedora 45 and driver 620.73.04,
both NVIDIA-SMI and the native tool returned **752.67 W** at idle. The native
tool reported P8, 210/405 MHz, SW Power Cap active, and 55/80/130 W enforced,
default and maximum limits. Linux reported mains power while NVIDIA reported
battery. The legacy configured-limit query was unavailable. These results
verify read-only detection on one machine. They do not identify the defective
component or demonstrate restored boost.

Check the adapter rating and compare both power-source fields during normal
use. A clock of 210 MHz at idle can be normal. Confirm demand on the discrete
GPU and compare measurements before, during and after usual activity.
Stop if thermal or external brake events appear. See the
[validation procedure and evidence](linux-port-analysis.md) before drawing
conclusions. No automatic workload or service change is part of diagnosis.

## Unsupported live actions and opt-in offline workflow

Menu choices 2–6 and CLI live override (`apply`), `rollback`, `check-reapply`
and guard commands refuse to run on Linux (exit `1`). The Linux tool never
modifies GPU state, kernel modules, boot entries or system services. A Btrfs
snapshot cannot restore running GPU firmware.

### Generating a verified offline payload (`build-offline`)

`build-offline [--static-6w] [--msvdd-weight <pct>] [--nvvdd-weight <pct>] <stock.bin> <patched.bin>`
reads a user-supplied regular VBIOS file (up to 64 MiB; symlinks, FIFOs,
devices, `/sys`, `/proc` and in-place overwrites are refused), applies the
v2.2.0 `Live Silicon Telemetry` patch (or `--static-6w` fallback), strips the
EFI GOP gap and duplicate Bank 1 to `<= 512 KiB`, verifies that the result has
exactly one matching NVIDIA legacy PCIR image with a valid 8-bit checksum
(matching `nvidia-linux-vbios-vix-loader`'s `payload.py` /
`kgspVbiosOverrideFindLegacy` contract), and writes `<patched.bin>` atomically.

```fish
./build/dell-nv-210mhz-fix build-offline ./stock-vbios-backup.bin ./gpu0-patched.bin
```

> **Hardware safety warning:** Like the Windows toolkit, the generated image
> attenuates `class-5` external current-sense feedback (`4096 -> 32`) and
> estimates TGP from on-die silicon rails (`1.00×const + 1.25×MSVDD + 1.50×NVVDD`
> on Ampere, or `1.00×const + 1.60×NVVDD` on Turing). It does **not** restore
> original input-rail current sensing or replace component-level board repair.
> **Never flash this file to the GPU's SPI chip.**

### Loading in memory on Linux (`nvidia-open` 615.x / 620.x+)

Stock Linux `nvidia-open` does not populate `vbiosOverrideArgs`, so in-memory
loading requires an external patched-module loader such as
[Panchovix/nvidia-linux-vbios-vix-loader](https://github.com/Panchovix/nvidia-linux-vbios-vix-loader):

1. Obtain your **own** stock VBIOS for the exact GPU (`10de:<did>`) and keep an
   untouched backup copy. Never use another machine's ROM.
2. Generate and verify `<patched.bin>` with `build-offline` above and confirm
   `GSP/vix-loader check: PASS`.
3. Follow `nvidia-linux-vbios-vix-loader`'s instructions to prepare, enroll,
   build and enable a **separate GRUB boot entry** (leaving Fedora's standard
   boot entry intact as an immediate rollback). On Fedora with Secure Boot
   enabled, pass your enrolled `akmods` MOK signing key and certificate
   (`--signing-key /etc/pki/akmods/private/private_key.priv --signing-certificate /etc/pki/akmods/certs/public_key.der`)
   so Secure Boot and SELinux stay enabled. Note that RPM Fusion support in
   `nvidia-linux-vbios-vix-loader` is upstream-labeled *Experimental*.
4. Reboot into the new GRUB entry and verify with
   `./build/dell-nv-210mhz-fix diagnose --report` that wattage is live and
   plausible, clocks respond under ordinary GPU work, temperatures stay safe,
   and check whether Linux AC and NVML power source agree. To roll back at any
   time, select the normal Fedora entry in GRUB or run `nvbios system disable`.

## Afterburner companion

Use only a detached directory you own on a local Linux filesystem containing
one `VEN_10DE&*.cfg` file. A build needs an unmodified saved Profile1.
The following examples operate solely on an offline copy.

```fish
./build/ab-clean-curve inspect --profiles-dir ./profiles
./build/ab-clean-curve build --profiles-dir ./profiles --slot 5 --mv 850 --mhz 1850
./build/ab-clean-curve restore --profiles-dir ./profiles --slot 5
```

The companion never opens live Afterburner or alters the source profile.
It uses a private directory under `$XDG_STATE_HOME/ab-clean-curve` or
`~/.local/state/ab-clean-curve`. Each slot has its own copy, verified
`original.bak`, checksum and optional marker. Keep the original directory,
name and bytes unchanged. Restore requires a matching source and intact copy.
A failed or interrupted staging operation leaves the published generation in
place until atomic exchange. If verification fails, preserve the backup and
source for inspection. A leftover staging directory is not a valid backup.
No live profile or GPU setting is restored.

[Feature matrix](linux-feature-parity.md)

## Verification record

On Fedora 45, `make -B test` compiled and exercised the shared C code, both
menus, success and refusal paths, mock NVML, Linux device discovery, the
[upstream readback](linux-port-analysis.md#scope-and-provenance) and the 20
supplied profiles. Negative tests include truncated input,
2,400 deterministic ROM mutations, malformed profile data, interrupted writes,
corrupt backups and an edited working copy. Tests never require a GPU.
A matching compiler and sanitizer runtime are needed for the optional run.

```fish
sudo dnf install libasan libubsan
make -B test BUILD=build/check HARDEN= CFLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined"
```

The full ASan/UBSan run passed with leak detection disabled because the
sandbox prevents LeakSanitizer process inspection. The separate host ROM
test passed with leak checking. GCC static analysis passed. ELF inspection
confirmed x86_64, PIE, RELRO, eager binding and a non-executable stack.
Both Windows programs cross-compiled with Zig 0.16.0 using the upstream
workflow flags. Windows execution, Valgrind and a sustained GPU workload
were not tested. No GPU recovery or protective rollback was attempted.
