/*
 * ab-clean-curve.c
 *
 * Clean MSI Afterburner Voltage/Frequency curve inspector & generator for
 * RTX 30-series GPUs. Builds monotonic straight-ramp + flat-plateau curves
 * directly from [Profile1]'s real stock VF table (avoiding the stale-base
 * negative-delta bug that traps GPUs at 800 mV).
 */

#include "common_win32.h"
#include "curve.h"
#include <tlhelp32.h>

#define MACM_SIG         0x4D41434Du
#define MACM_VER         0x20003u
#define MACM_ENTRY_SIZE  3760u

static int find_profiles_dir(const wchar_t *override_dir, wchar_t *out_dir, size_t cch) {
    if (override_dir && override_dir[0]) {
        wcsncpy(out_dir, override_dir, cch - 1);
        out_dir[cch - 1] = L'\0';
        return GetFileAttributesW(out_dir) != INVALID_FILE_ATTRIBUTES;
    }
    const wchar_t *candidates[] = {
        L"C:\\Program Files (x86)\\MSI Afterburner\\Profiles",
        L"C:\\Program Files\\MSI Afterburner\\Profiles"
    };
    for (size_t i = 0; i < 2; ++i) {
        DWORD attr = GetFileAttributesW(candidates[i]);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            wcsncpy(out_dir, candidates[i], cch - 1);
            out_dir[cch - 1] = L'\0';
            return 1;
        }
    }
    return 0;
}

static int find_nvidia_cfg_in_dir(const wchar_t *dir, wchar_t *out_path, size_t cch) {
    wchar_t pattern[MAX_PATH];
    _snwprintf(pattern, MAX_PATH, L"%s\\VEN_10DE&*.cfg", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    _snwprintf(out_path, cch, L"%s\\%s", dir, fd.cFileName);
    FindClose(h);
    return 1;
}

static int stop_afterburner_if_running(void) {
    int stopped_any = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 1;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"MSIAfterburner.exe") == 0) {
                HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (!hp) {
                    CloseHandle(snap);
                    return 0;
                }
                if (!TerminateProcess(hp, 0)) {
                    CloseHandle(hp);
                    CloseHandle(snap);
                    return 0;
                }
                WaitForSingleObject(hp, 5000);
                CloseHandle(hp);
                stopped_any = 1;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    if (stopped_any) Sleep(300);
    return 1;
}

static void inspect_live_macm(void) {
    HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, L"MACMSharedMemory");
    if (!h) {
        printf("\nLive MACMSharedMemory  : Offline (Afterburner not running)\n");
        return;
    }
    const uint8_t *view = (const uint8_t *)MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0);
    if (!view) { CloseHandle(h); return; }

    uint32_t hdr[9];
    memcpy(hdr, view, sizeof(hdr));
    if (hdr[0] == MACM_SIG && hdr[1] == MACM_VER && hdr[2] == 36 && hdr[3] >= 1 && hdr[3] <= 16 && hdr[4] == MACM_ENTRY_SIZE) {
        printf("\nLive MACMSharedMemory  : ACTIVE (%u GPU(s))\n", hdr[3]);
        for (uint32_t g = 0; g < hdr[3]; ++g) {
            const uint8_t *entry = view + hdr[2] + g * hdr[4];
            char gpu_id[261] = {0};
            memcpy(gpu_id, entry + 3500, 260);
            uint32_t c_off = 276, c_cnt = 0;
            memcpy(&c_cnt, entry + c_off + 8, 4);
            if (!strstr(gpu_id, "VEN_10DE") || c_cnt == 0 || c_cnt > 256) continue;
            uint32_t lock_idx = 0;
            memcpy(&lock_idx, entry + c_off + 12 + 256 * 12, 4);
            printf("  Live GPU: %s (locked_point=%u)\n", gpu_id, lock_idx);
            const float mvs[] = {700.0f, 800.0f, 825.0f, 850.0f, 900.0f};
            for (size_t k = 0; k < 5; ++k) {
                for (uint32_t p = 0; p < c_cnt; ++p) {
                    uint32_t uv = 0, khz = 0; int32_t okhz = 0;
                    memcpy(&uv, entry + c_off + 12 + p * 12 + 0, 4);
                    memcpy(&khz, entry + c_off + 12 + p * 12 + 4, 4);
                    memcpy(&okhz, entry + c_off + 12 + p * 12 + 8, 4);
                    if (fabsf((uv / 1000.0f) - mvs[k]) < 0.5f) {
                        printf("    %6.1f mV : stock=%.1f MHz, offset=%+.1f MHz => active=%.1f MHz\n",
                               uv / 1000.0, khz / 1000.0, okhz / 1000.0, (khz + (int32_t)okhz) / 1000.0);
                        break;
                    }
                }
            }
        }
    }
    UnmapViewOfFile(view);
    CloseHandle(h);
}

static int cmd_inspect(const wchar_t *override_dir) {
    wchar_t dir[MAX_PATH], cfg_path[MAX_PATH];
    if (!find_profiles_dir(override_dir, dir, MAX_PATH)) {
        fprintf(stderr, "ERROR: MSI Afterburner Profiles folder not found.\n");
        return 1;
    }
    if (!find_nvidia_cfg_in_dir(dir, cfg_path, MAX_PATH)) {
        fprintf(stderr, "ERROR: No VEN_10DE&*.cfg file found in %ls\n", dir);
        return 1;
    }
    size_t raw_len = 0;
    uint8_t *raw = read_file_bytes_w(cfg_path, &raw_len);
    if (!raw) {
        fprintf(stderr, "ERROR: Cannot read %ls\n", cfg_path);
        return 1;
    }

    cfg_section_t secs[16];
    size_t sec_cnt = 0;
    parse_cfg_sections((const char *)raw, raw_len, secs, 16, &sec_cnt, 0);

    printf("Config File : %ls (%zu bytes)\n\n", cfg_path, raw_len);
    inspect_curves(secs, sec_cnt);
    inspect_live_macm();
    free(raw);
    return 0;
}

static int cmd_build(
    const wchar_t *override_dir,
    int slot,
    float target_mv,
    float live_target_mhz,
    float thermal_comp_mhz,
    int mem_mhz
) {
    if (check_targets(slot, target_mv, live_target_mhz, mem_mhz)) return 1;
    int is_live_dir = (!override_dir || !override_dir[0]);
    if (is_live_dir) {
        if (!is_running_as_admin()) {
            fprintf(stderr, "ERROR: Administrator rights required to update live MSI Afterburner Profiles.\n");
            return 1;
        }
        if (!stop_afterburner_if_running()) {
            fprintf(stderr, "ERROR: Failed to close MSIAfterburner.exe cleanly.\n");
            return 1;
        }
    }

    wchar_t dir[MAX_PATH], cfg_path[MAX_PATH];
    if (!find_profiles_dir(override_dir, dir, MAX_PATH) ||
        !find_nvidia_cfg_in_dir(dir, cfg_path, MAX_PATH)) {
        fprintf(stderr, "ERROR: Could not locate VEN_10DE&*.cfg in target Profiles folder.\n");
        return 1;
    }

    size_t raw_len = 0;
    uint8_t *raw = read_file_bytes_w(cfg_path, &raw_len);
    if (!raw) {
        fprintf(stderr, "ERROR: Cannot read %ls\n", cfg_path);
        return 1;
    }

    cfg_section_t secs[16];
    size_t sec_cnt = 0;
    parse_cfg_sections((const char *)raw, raw_len, secs, 16, &sec_cnt, 0);

    float saved_target = live_target_mhz - thermal_comp_mhz;
    uint8_t *out_buf;
    size_t out_pos;
    if (build_profile(raw, raw_len, secs, sec_cnt, slot, target_mv, live_target_mhz,
                      thermal_comp_mhz, mem_mhz, &out_buf, &out_pos)) {
        free(raw);
        return 1;
    }

    /* Backup original cfg into <exe_dir>\backups\ */
    wchar_t exe_dir[MAX_PATH], bak_dir[MAX_PATH], bak_path[MAX_PATH];
    get_exe_dir_w(exe_dir, MAX_PATH);
    _snwprintf(bak_dir, MAX_PATH, L"%s\\backups", exe_dir);
    ensure_dir_w(bak_dir);
    _snwprintf(bak_path, MAX_PATH, L"%s\\afterburner-gpu-before-slot%d.bak.cfg", bak_dir, slot);
    if (GetFileAttributesW(bak_path) == INVALID_FILE_ATTRIBUTES) {
        write_file_bytes_w(bak_path, raw, raw_len);
    }

    if (!write_file_bytes_w(cfg_path, out_buf, out_pos)) {
        fprintf(stderr, "ERROR: Failed to write %ls\n", cfg_path);
        free(raw);
        free(out_buf);
        return 1;
    }

    wchar_t marker_path[MAX_PATH];
    _snwprintf(marker_path, MAX_PATH, L"%s\\Profile%d.cfg", dir, slot);
    const char *marker_data = "[Settings]\r\nProfileContents=1\r\n";
    if (!write_file_bytes_w(marker_path, marker_data, strlen(marker_data))) {
        fprintf(stderr, "ERROR: Failed to write %ls\n", marker_path);
        free(raw);
        free(out_buf);
        return 1;
    }

    char out_sha[65];
    sha256_hex(out_buf, out_pos, out_sha);
    printf("SUCCESS: Built clean [Profile%d] from [Profile1] stock table.\n", slot);
    printf("  Target Voltage : %.2f mV\n", target_mv);
    printf("  Target Clock   : ~%.0f MHz live (saved %.0f MHz base + %.0f MHz thermal comp)\n",
           live_target_mhz, saved_target, thermal_comp_mhz);
    printf("  Memory Offset  : +%d MHz\n", mem_mhz);
    printf("  Config File    : %ls (%zu bytes, SHA-256: %s)\n", cfg_path, out_pos, out_sha);
    printf("  Marker File    : %ls\n", marker_path);
    printf("Open MSI Afterburner, click slot %d, and click Apply.\n", slot);

    free(raw);
    free(out_buf);
    return 0;
}

static int cmd_restore(const wchar_t *override_dir, int slot) {
    int is_live_dir = (!override_dir || !override_dir[0]);
    if (is_live_dir) {
        if (!is_running_as_admin()) {
            fprintf(stderr, "ERROR: Administrator rights required to restore live MSI Afterburner Profiles.\n");
            return 1;
        }
        if (!stop_afterburner_if_running()) {
            fprintf(stderr, "ERROR: Failed to close MSIAfterburner.exe cleanly.\n");
            return 1;
        }
    }
    wchar_t dir[MAX_PATH], cfg_path[MAX_PATH], exe_dir[MAX_PATH], bak_path[MAX_PATH];
    if (!find_profiles_dir(override_dir, dir, MAX_PATH) ||
        !find_nvidia_cfg_in_dir(dir, cfg_path, MAX_PATH)) {
        fprintf(stderr, "ERROR: Could not locate VEN_10DE&*.cfg in target Profiles folder.\n");
        return 1;
    }
    get_exe_dir_w(exe_dir, MAX_PATH);
    _snwprintf(bak_path, MAX_PATH, L"%s\\backups\\afterburner-gpu-before-slot%d.bak.cfg", exe_dir, slot);
    size_t bak_len = 0;
    uint8_t *bak = read_file_bytes_w(bak_path, &bak_len);
    if (!bak) {
        fprintf(stderr, "ERROR: Backup not found at %ls\n", bak_path);
        return 1;
    }
    int ok = write_file_bytes_w(cfg_path, bak, bak_len);
    free(bak);
    if (!ok) {
        fprintf(stderr, "ERROR: Failed to restore %ls\n", cfg_path);
        return 1;
    }
    wchar_t marker_path[MAX_PATH];
    _snwprintf(marker_path, MAX_PATH, L"%s\\Profile%d.cfg", dir, slot);
    DeleteFileW(marker_path);
    printf("SUCCESS: Restored %ls from %ls\n", cfg_path, bak_path);
    return 0;
}

static void print_usage(void) {
    printf("ab-clean-curve.exe — Clean Stock-Based MSI Afterburner Curve Generator\n\n");
    printf("Usage:\n");
    printf("  ab-clean-curve.exe                                    Interactive menu\n");
    printf("  ab-clean-curve.exe inspect [--profiles-dir <dir>]     Inspect saved & live curves\n");
    printf("  ab-clean-curve.exe build --slot <2-5> --mv <800|825|850|875> --mhz <clock>\n");
    printf("                     [--mem-mhz 300] [--thermal-comp 28] [--profiles-dir <dir>]\n");
    printf("  ab-clean-curve.exe restore --slot <2-5> [--profiles-dir <dir>]\n");
}

int wmain(int argc, wchar_t **argv) {
    if (argc >= 2) {
        const wchar_t *pdir = NULL;
        int slot = 5, mem = 300;
        float mv = 850.0f, mhz = 1850.0f, tcomp = 28.0f;
        for (int i = 2; i < argc; ++i) {
            if (_wcsicmp(argv[i], L"--profiles-dir") == 0 && i + 1 < argc) pdir = argv[++i];
            else if (_wcsicmp(argv[i], L"--slot") == 0 && i + 1 < argc) slot = _wtoi(argv[++i]);
            else if (_wcsicmp(argv[i], L"--mv") == 0 && i + 1 < argc) mv = (float)_wtof(argv[++i]);
            else if (_wcsicmp(argv[i], L"--mhz") == 0 && i + 1 < argc) mhz = (float)_wtof(argv[++i]);
            else if (_wcsicmp(argv[i], L"--mem-mhz") == 0 && i + 1 < argc) mem = _wtoi(argv[++i]);
            else if (_wcsicmp(argv[i], L"--thermal-comp") == 0 && i + 1 < argc) tcomp = (float)_wtof(argv[++i]);
        }
        if (_wcsicmp(argv[1], L"inspect") == 0) return cmd_inspect(pdir);
        if (_wcsicmp(argv[1], L"build") == 0) return cmd_build(pdir, slot, mv, mhz, tcomp, mem);
        if (_wcsicmp(argv[1], L"restore") == 0) return cmd_restore(pdir, slot);
        print_usage();
        return 1;
    }

    for (;;) {
        printf("\n=== Clean MSI Afterburner Undervolt Curve Tool (%s) ===\n",
               is_running_as_admin() ? "Administrator" : "Standard User");
        printf("1. Inspect Existing Afterburner Profiles & Live Curve (Read-Only)\n");
        printf("2. Install Cool Preset into Slot 4   (1702 MHz @ 800 mV, +300 Mem)\n");
        printf("3. Install Balanced Preset into Slot 5 (1850 MHz @ 850 mV, +300 Mem)\n");
        printf("4. Custom Slot / Voltage / Clock\n");
        printf("Q. Quit\n");
        printf("Choice: ");
        fflush(stdout);

        char buf[64] = {0};
        if (!fgets(buf, sizeof(buf), stdin)) break;
        char c = (char)toupper((unsigned char)buf[0]);
        if (c == 'Q') break;
        if (c == '1') {
            cmd_inspect(NULL);
        } else if (c == '2' || c == '3' || c == '4') {
            int slot = (c == '2') ? 4 : 5;
            float mv = (c == '2') ? 800.0f : 850.0f;
            float mhz = (c == '2') ? 1702.0f : 1850.0f;
            int mem = 300;
            if (c == '4') {
                printf("Slot (2-5): "); fflush(stdout);
                if (fgets(buf, sizeof(buf), stdin)) slot = atoi(buf);
                printf("Voltage mV (e.g. 800, 825, 850, 875): "); fflush(stdout);
                if (fgets(buf, sizeof(buf), stdin)) mv = (float)atof(buf);
                printf("Target live clock MHz (e.g. 1702, 1850): "); fflush(stdout);
                if (fgets(buf, sizeof(buf), stdin)) mhz = (float)atof(buf);
                printf("Memory offset MHz (0-500, default 300): "); fflush(stdout);
                if (fgets(buf, sizeof(buf), stdin)) mem = atoi(buf);
            }
            if (!is_running_as_admin()) {
                wchar_t args[256];
                _snwprintf(args, 256, L"build --slot %d --mv %.2f --mhz %.1f --mem-mhz %d", slot, mv, mhz, mem);
                if (!relaunch_as_admin(args)) printf("Elevation declined or failed.\n");
            } else {
                cmd_build(NULL, slot, mv, mhz, 28.0f, mem);
            }
        }
    }
    pause_if_interactive();
    return 0;
}

int main(void) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int rc = wmain(argc, argv);
    if (argv) LocalFree(argv);
    return rc;
}
