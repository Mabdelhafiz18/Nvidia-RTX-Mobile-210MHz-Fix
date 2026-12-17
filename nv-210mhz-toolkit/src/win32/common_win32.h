#ifndef COMMON_WIN32_H
#define COMMON_WIN32_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/sha256.h"

/* ---------------- String & SMBIOS Helpers ---------------- */

static inline int str_icontains(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

typedef struct {
    char bios_vendor[128];
    char bios_version[128];
    char sys_manufacturer[128];
    char sys_product[128];
} smbios_info_t;

static inline void smbios_copy_string(const uint8_t *str_start, const uint8_t *end, uint8_t index, char *dst, size_t dst_sz) {
    dst[0] = '\0';
    if (index == 0 || str_start >= end) return;
    const uint8_t *p = str_start;
    uint8_t cur = 1;
    while (p < end && *p) {
        size_t len = 0;
        while (p + len < end && p[len] != '\0') ++len;
        if (cur == index) {
            size_t copy = len < dst_sz - 1 ? len : dst_sz - 1;
            memcpy(dst, p, copy);
            dst[copy] = '\0';
            return;
        }
        p += len + 1;
        ++cur;
    }
}

static inline int read_smbios_info(smbios_info_t *out) {
    memset(out, 0, sizeof(*out));
    DWORD sz = GetSystemFirmwareTable(0x52534D42u /* 'RSMB' */, 0, NULL, 0);
    if (sz < 12) return 0;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) return 0;
    if (GetSystemFirmwareTable(0x52534D42u, 0, buf, sz) != sz) {
        free(buf);
        return 0;
    }
    uint32_t tbl_len = 0;
    memcpy(&tbl_len, buf + 4, 4);
    const uint8_t *p = buf + 8;
    const uint8_t *end = (8u + tbl_len <= sz) ? (buf + 8 + tbl_len) : (buf + sz);
    while (p + 4 <= end) {
        uint8_t type = p[0];
        uint8_t len = p[1];
        if (len < 4 || p + len > end) break;
        const uint8_t *str_start = p + len;
        if (type == 0) {
            if (len > 4) smbios_copy_string(str_start, end, p[4], out->bios_vendor, sizeof(out->bios_vendor));
            if (len > 5) smbios_copy_string(str_start, end, p[5], out->bios_version, sizeof(out->bios_version));
        } else if (type == 1) {
            if (len > 4) smbios_copy_string(str_start, end, p[4], out->sys_manufacturer, sizeof(out->sys_manufacturer));
            if (len > 5) smbios_copy_string(str_start, end, p[5], out->sys_product, sizeof(out->sys_product));
        }
        const uint8_t *q = str_start;
        while (q + 1 < end && !(q[0] == 0 && q[1] == 0)) ++q;
        if (q + 1 >= end) break;
        p = q + 2;
        if (type == 127) break;
    }
    free(buf);
    return 1;
}

/* ---------------- Privilege, Power & File Helpers ---------------- */

static inline int is_running_as_admin(void) {
    BOOL is_admin = FALSE;
    SID_IDENTIFIER_AUTHORITY nt_auth = SECURITY_NT_AUTHORITY;
    PSID admin_group = NULL;
    if (AllocateAndInitializeSid(&nt_auth, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin_group)) {
        CheckTokenMembership(NULL, admin_group, &is_admin);
        FreeSid(admin_group);
    }
    return is_admin ? 1 : 0;
}

static inline int relaunch_as_admin(const wchar_t *params) {
    wchar_t exe_path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, exe_path, MAX_PATH)) return 0;
    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"runas";
    sei.lpFile = exe_path;
    sei.lpParameters = params;
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) ? 1 : 0;
}

static inline int is_ac_power_online(int *out_has_battery, int *out_pct) {
    SYSTEM_POWER_STATUS sps;
    if (out_has_battery) *out_has_battery = 0;
    if (out_pct) *out_pct = -1;
    if (!GetSystemPowerStatus(&sps)) return 0;
    if (out_has_battery) *out_has_battery = ((sps.BatteryFlag & 128) == 0) ? 1 : 0;
    if (out_pct && sps.BatteryLifePercent <= 100) *out_pct = (int)sps.BatteryLifePercent;
    return (sps.ACLineStatus == 1) ? 1 : 0;
}

static inline int get_exe_dir_w(wchar_t *buf, size_t cch) {
    DWORD n = GetModuleFileNameW(NULL, buf, (DWORD)cch);
    if (!n || n >= cch) return 0;
    for (DWORD i = n; i > 0; --i) {
        if (buf[i - 1] == L'\\' || buf[i - 1] == L'/') {
            buf[i - 1] = L'\0';
            return 1;
        }
    }
    return 0;
}

static inline int ensure_dir_w(const wchar_t *path) {
    if (CreateDirectoryW(path, NULL)) return 1;
    return GetLastError() == ERROR_ALREADY_EXISTS ? 1 : 0;
}

static inline uint8_t *read_file_bytes_w(const wchar_t *path, size_t *out_len) {
    *out_len = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER li;
    if (!GetFileSizeEx(h, &li) || li.QuadPart <= 0 || li.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(h);
        return NULL;
    }
    size_t sz = (size_t)li.QuadPart;
    uint8_t *buf = (uint8_t *)malloc(sz + 1);
    if (!buf) { CloseHandle(h); return NULL; }
    DWORD rd = 0;
    size_t total = 0;
    while (total < sz) {
        DWORD chunk = (DWORD)((sz - total) > 0x100000u ? 0x100000u : (sz - total));
        if (!ReadFile(h, buf + total, chunk, &rd, NULL) || rd == 0) {
            free(buf);
            CloseHandle(h);
            return NULL;
        }
        total += rd;
    }
    buf[sz] = 0;
    CloseHandle(h);
    *out_len = sz;
    return buf;
}

static inline int write_file_bytes_w(const wchar_t *path, const void *data, size_t len) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    const uint8_t *p = (const uint8_t *)data;
    size_t written = 0;
    while (written < len) {
        DWORD chunk = (DWORD)((len - written) > 0x100000u ? 0x100000u : (len - written));
        DWORD wr = 0;
        if (!WriteFile(h, p + written, chunk, &wr, NULL) || wr != chunk) {
            CloseHandle(h);
            return 0;
        }
        written += wr;
    }
    FlushFileBuffers(h);
    CloseHandle(h);
    return 1;
}

static inline int run_cmd_capture_w(wchar_t *cmd_line, DWORD *out_exit, char *out_buf, size_t out_buf_sz) {
    if (out_exit) *out_exit = (DWORD)-1;
    if (out_buf && out_buf_sz) out_buf[0] = '\0';

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    HANDLE rd_pipe = NULL, wr_pipe = NULL;
    if (!CreatePipe(&rd_pipe, &wr_pipe, &sa, 0)) return 0;
    SetHandleInformation(rd_pipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr_pipe;
    si.hStdError = wr_pipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    BOOL ok = CreateProcessW(NULL, cmd_line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(wr_pipe);
    if (!ok) {
        CloseHandle(rd_pipe);
        return 0;
    }

    size_t pos = 0;
    char tmp[1024];
    DWORD n = 0;
    while (ReadFile(rd_pipe, tmp, sizeof(tmp), &n, NULL) && n > 0) {
        if (out_buf && out_buf_sz > 1 && pos < out_buf_sz - 1) {
            size_t take = (n < (out_buf_sz - 1 - pos)) ? n : (out_buf_sz - 1 - pos);
            memcpy(out_buf + pos, tmp, take);
            pos += take;
            out_buf[pos] = '\0';
        }
    }
    CloseHandle(rd_pipe);
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    if (out_exit) *out_exit = code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

static inline void pause_if_interactive(void) {
    DWORD pids[4];
    DWORD cnt = GetConsoleProcessList(pids, 4);
    if (cnt <= 1) {
        printf("\nPress Enter to close...");
        fflush(stdout);
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) {}
    }
}

#endif /* COMMON_WIN32_H */
