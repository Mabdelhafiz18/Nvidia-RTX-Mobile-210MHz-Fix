# Guide 01 — Fixing the NVIDIA Mobile `210 MHz` Power-Cap Lock (`nv-210mhz-fix.exe`)

## 1. Confirm You Have This Exact Bug

Run **Diagnose** (double-click `bin\nv-210mhz-fix.exe` → Option `1`, or run `bin\nv-210mhz-fix.exe diagnose`):

You have this bug if all of the following match:
- Your laptop has a supported NVIDIA **GTX 1650/1650 Ti/1660 Ti (`TU117`/`TU116`)**, **RTX 20-series (`TU10x`)**, **RTX 30-series (`GA10x`)**, or **RTX 40-series (`AD10x`)** Laptop GPU (any OEM brand).
- Under load (gaming or benchmark), core clock is pinned at **`210 MHz`** (or `~300 MHz` on Turing, moving only via fixed `+MHz` offsets).
- `SW Power Cap Flag` says **`ACTIVE`**.
- `Reported Power` is frozen at an implausibly high number (commonly **`752.67 W`**, **`624 W`**, **`~590 W`**, or **`~169 W`** on a low-TGP Max-Q laptop even at idle).
- `Dry-Run Preflight` prints **`PASS (... image checksums OK)`**.

---

## 2. How `nv-210mhz-fix.exe` Fixes It Safely

1. **No GPU Flashing:** Reads your laptop's **own running VBIOS** straight from the NVIDIA driver via `nvapi64.dll` (so it preserves your exact board ID, fan tables, memory timings, and TGP).
2. **Power Sensors Table Verification + Dynamic Topology Patch:**
   - Cross-checks `BIT[P]+0x28` (Power Sensors Table `0x20`) so only real on-die silicon channels (`type=0x02`) are selected as live sensors.
   - **Live Silicon Telemetry (default when healthy silicon channels + free `rel[]` slots exist):** Leaves shared relationships untouched and writes into unused `rel[]` slots:
     - `C0` (`Board Power Draw`) → `1.00×const + 1.25×MSVDD + 1.50×NVVDD` (or `1.60×NVVDD` when single-rail on Turing), restoring **live wattage + native NVIDIA TGP protection**.
     - `C1` & `C11` (`GPU Chip Power Draw`) → pure physical silicon `1.00×MSVDD + 1.00×NVVDD` (keeping `C12` `PWR_SRC = C0 - C11` live).
   - **v1 Static-6W Fallback (automatic if no live silicon channels, or forced via `--static-6w` / Option `8`):** Points `C0` directly to the constant-power rail (`~6.1 W`) if the `NVVDD` sensor itself is faulty.
   - Scales broken `class-5` input rails (`4096 -> 32`) and repairs each modified `PCIR`/`NPDS` image's own 8-bit checksum individually.
3. **`<= 512 KiB` Registry Fit:**
   - **Turing / Ampere:** Strips the EFI GOP image gap (`code_type = 0x03`) so the patched VBIOS stays under `512 KiB`.
   - **Ada Mobile (`AD10x`):** Relocates overflow tables cleanly into the unused debug-silicon `FWSEC_DBG` (`0x45`) slot (`FWSEC_PROD` `0x85` stays untouched).
4. **Quadruple Rollback Protection:**
   - Backs up your untouched stock VBIOS to `bin\backups\stock-vbios-backup.bin` and generates **`bin\backups\EMERGENCY-UNDO.cmd`** for 1-click Safe Mode cleanup.
   - Arms a **`+2 minute` dead-man timer** AND a locale-safe **`S-1-5-18 SYSTEM @ONSTART`** boot rollback task before writing `HKLM\...\00xx\vbios` (or a **3-minute post-boot rollback** when using `--reboot-apply` on `616.x+` drivers).
   - Runs a **TGP-scaled post-restart sanity check** (`1.5× tgp_max`, minimum `60 W`) and requires typing **`YES`** within 60 seconds after the display returns.

---

## 3. Step-by-Step Instructions

1. Plug in your **AC power adapter**.
2. Save and close all open games/apps (screen will flicker briefly during GPU driver restart).
3. Run `bin\nv-210mhz-fix.exe` and choose Option **`2` (`Apply 210 MHz Fix`)**.
   - **On NVIDIA `616.x+` / `621.x` drivers:** Choose **Yes (`Y`)** when prompted for **Reboot-Apply mode** (or run `apply --reboot-apply`), perform a full **Windows Restart** (`Start → Restart`, not Shut Down), verify with `diagnose`, then run Option **`5` (`confirm`)** within 3 minutes of login.
   - *(Use **Option `8`** or `apply --static-6w` only if your laptop's `NVVDD` silicon sensor is also faulty.)*
4. In live PnP mode (`< 616.x` drivers), verify `Post-restart NVAPI readback: MATCH` and type **`YES`** + Enter within 60 seconds to disarm the dead-man rollback.
5. **Recommended:** Choose Option **`6` (`Enable 87 C Thermal Watchdog`)** and Option **`9` (`Launch Undervolt Curve Builder`)** — see [02 — Clean Afterburner Undervolt Curve Guide](02-CLEAN-AFTERBURNER-UNDERVOLT.md).

---

## 4. Re-Applying, Dumping VBIOS & Emergency Safe Mode Recovery

- **Normal uninstall:** Run `bin\nv-210mhz-fix.exe rollback` (or Option `4`).
- **After an NVIDIA driver update / clean install:** Clean driver installs clear the `00xx\vbios` registry value. Run `bin\nv-210mhz-fix.exe check-reapply` (exits `2` if absent), then run **`bin\nv-210mhz-fix.exe reapply`** (Option `3`) — it verifies your saved `stock-vbios-backup.bin` SHA-256 against the live stock VBIOS and re-applies cleanly (automatically using `--reboot-apply` on `616.x+` drivers).
- **Reporting a new GPU / unsupported PCI ID:** Run `bin\nv-210mhz-fix.exe diagnose --report --dump-vbios` (Option `D` dumps the stock NVAPI `.bin` cleanly without needing GPU-Z).
- **Optional live-TGP weight tuning:** Override the default `125%` `MSVDD` and `150%` `NVVDD` multipliers via `--msvdd-weight <50..250>` and `--nvvdd-weight <50..250>` on `apply`, `reapply`, or `build-offline`.
- **If Windows ever fails to display on boot (Safe Mode recovery):**
  1. Hold **Shift** while clicking Restart (or power-cycle 3 times to enter Windows Recovery) → **Troubleshoot → Advanced options → Startup Settings → Restart → Press `4` (Safe Mode)**.
  2. Double-click **`bin\backups\EMERGENCY-UNDO.cmd`** as Administrator (or run `bin\nv-210mhz-fix.exe rollback`), then reboot normally.
