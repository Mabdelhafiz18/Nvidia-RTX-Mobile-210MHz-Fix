/* Shared Afterburner saved-curve format and stock-based curve builder. */
#ifndef CURVE_H
#define CURVE_H

#include <math.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#define curve_casecmp _stricmp
#define curve_ncasecmp _strnicmp
#else
#include <strings.h>
#define curve_casecmp strcasecmp
#define curve_ncasecmp strncasecmp
#endif

#define VF_HDR_VERSION   0x20000u
#define VF_BYTES         3224u
#define VF_MAX_POINTS    256u
typedef struct {
    float mv;
    float base_mhz;
    float delta_mhz;
} vf_point_t;

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int hex_to_bytes(const char *hex, uint8_t *out, size_t max_out, size_t *out_len) {
    size_t n = strlen(hex);
    while (n > 0 && (hex[n - 1] == '\r' || hex[n - 1] == '\n' || hex[n - 1] == ' ')) --n;
    if ((n & 1u) != 0 || n / 2 > max_out) return 0;
    for (size_t i = 0; i < n; i += 2) {
        int hi = hex_nibble(hex[i]), lo = hex_nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[i / 2] = (uint8_t)((hi << 4) | lo);
    }
    *out_len = n / 2;
    return 1;
}

static void bytes_to_hex_upper(const uint8_t *in, size_t len, char *out) {
    static const char hx[] = "0123456789ABCDEF";
    for (size_t i = 0; i < len; ++i) {
        out[i * 2 + 0] = hx[(in[i] >> 4) & 0xF];
        out[i * 2 + 1] = hx[in[i] & 0xF];
    }
    out[len * 2] = '\0';
}

typedef struct {
    char name[64];
    size_t start_off;  /* offset of "[Section]" line start */
    size_t end_off;    /* offset where next section starts (or EOF) */
    int seen_core, has_core;
    long core_khz;
    int seen_mem, has_mem;
    long mem_khz;
    int seen_vf;
    int has_vf;
    uint8_t vf_bytes[VF_BYTES];
    size_t vf_len;
    uint32_t vf_ver;
    uint32_t vf_count;
    uint32_t vf_reserved;
    vf_point_t pts[VF_MAX_POINTS];
} cfg_section_t;

static int parse_cfg_sections(const char *text, size_t len, cfg_section_t *secs, size_t max_secs, size_t *out_cnt, int strict) {
    *out_cnt = 0;
    size_t pos = 0;
    cfg_section_t *cur = NULL;
    while (pos < len) {
        size_t line_start = pos;
        size_t line_end = pos;
        while (line_end < len && text[line_end] != '\n') ++line_end;
        size_t trimmed_end = line_end;
        while (trimmed_end > line_start && (text[trimmed_end - 1] == '\r' || text[trimmed_end - 1] == ' ')) {
            --trimmed_end;
        }
        size_t llen = trimmed_end - line_start;
        if (llen >= 3 && text[line_start] == '[' && text[trimmed_end - 1] == ']') {
            if (cur) cur->end_off = line_start;
            if (strict && (*out_cnt >= max_secs || llen > sizeof(cur->name) + 1)) return 0;
            if (*out_cnt >= max_secs) break;
            cur = &secs[(*out_cnt)++];
            memset(cur, 0, sizeof(*cur));
            cur->start_off = line_start;
            cur->end_off   = len;
            size_t nlen = (llen - 2 < 63) ? (llen - 2) : 63;
            memcpy(cur->name, text + line_start + 1, nlen);
            cur->name[nlen] = '\0';
            for (size_t i = 0; strict && i + 1 < *out_cnt; ++i) {
                if (curve_casecmp(secs[i].name, cur->name) == 0) return 0;
            }
        } else if (strict && llen && text[line_start] == '[') {
            return 0;
        } else if (cur && llen > 0) {
            char *end = NULL;
            errno = 0;
            if (llen >= 13 && curve_ncasecmp(text + line_start, "CoreClkBoost=", 13) == 0) {
                if (strict && cur->seen_core) return 0;
                cur->seen_core = 1;
                cur->has_core = llen > 13;
                if (llen > 13) {
                    cur->core_khz = strtol(text + line_start + 13, &end, 10);
                    if (strict && (errno || end != text + trimmed_end)) return 0;
                }
            } else if (llen >= 12 && curve_ncasecmp(text + line_start, "MemClkBoost=", 12) == 0) {
                if (strict && cur->seen_mem) return 0;
                cur->seen_mem = 1;
                cur->has_mem = llen > 12;
                if (llen > 12) {
                    cur->mem_khz = strtol(text + line_start + 12, &end, 10);
                    if (strict && (errno || end != text + trimmed_end)) return 0;
                }
            } else if (llen >= 8 && curve_ncasecmp(text + line_start, "VFCurve=", 8) == 0) {
                if (strict && (cur->seen_vf || (llen > 8 && llen - 8 != 2 * VF_BYTES))) return 0;
                cur->seen_vf = 1;
                cur->has_vf = 0;
                cur->vf_count = 0;
                cur->vf_len = 0;
                if (llen == 8) {
                    /* An unused slot may have an empty VFCurve entry. */
                    pos = line_end < len ? line_end + 1 : len;
                    continue;
                }
                char *tmp = (char *)malloc(llen - 8 + 1);
                if (tmp) {
                    memcpy(tmp, text + line_start + 8, llen - 8);
                    tmp[llen - 8] = '\0';
                    if (hex_to_bytes(tmp, cur->vf_bytes, VF_BYTES, &cur->vf_len) && cur->vf_len >= 12) {
                        memcpy(&cur->vf_ver, cur->vf_bytes + 0, 4);
                        memcpy(&cur->vf_count, cur->vf_bytes + 4, 4);
                        memcpy(&cur->vf_reserved, cur->vf_bytes + 8, 4);
                        if (cur->vf_count <= VF_MAX_POINTS && 12u + 12u * cur->vf_count <= cur->vf_len) {
                            cur->has_vf = 1;
                            for (uint32_t i = 0; i < cur->vf_count; ++i) {
                                memcpy(&cur->pts[i].mv, cur->vf_bytes + 12 + 12 * i + 0, 4);
                                memcpy(&cur->pts[i].base_mhz, cur->vf_bytes + 12 + 12 * i + 4, 4);
                                memcpy(&cur->pts[i].delta_mhz, cur->vf_bytes + 12 + 12 * i + 8, 4);
                            }
                        }
                    }
                    free(tmp);
                }
                if (!cur->has_vf) cur->vf_count = 0;
                if (strict && (!cur->has_vf || !cur->vf_count || cur->vf_ver != VF_HDR_VERSION)) return 0;
                for (uint32_t i = 0; strict && i < cur->vf_count; ++i) {
                    vf_point_t p = cur->pts[i];
                    if (!isfinite(p.mv) || !isfinite(p.base_mhz) || !isfinite(p.delta_mhz) ||
                        !isfinite(p.base_mhz + p.delta_mhz) || p.mv <= 0 ||
                        (i && p.mv <= cur->pts[i - 1].mv)) return 0;
                }
            }
        }
        pos = (line_end < len) ? (line_end + 1) : len;
    }
    return *out_cnt > 0;
}

static const cfg_section_t *find_section(const cfg_section_t *secs, size_t cnt, const char *name) {
    for (size_t i = 0; i < cnt; ++i) {
        if (curve_casecmp(secs[i].name, name) == 0) return &secs[i];
    }
    return NULL;
}

static int lookup_point(const cfg_section_t *sec, float mv, vf_point_t *out) {
    for (uint32_t i = 0; i < sec->vf_count; ++i) {
        if (fabsf(sec->pts[i].mv - mv) < 0.05f) {
            *out = sec->pts[i];
            return 1;
        }
    }
    return 0;
}

static void inspect_curves(const cfg_section_t *secs, size_t sec_cnt) {
    const cfg_section_t *stock = find_section(secs, sec_cnt, "Profile1");
    vf_point_t stock800 = {0}, stock825 = {0}, stock850 = {0}, stock900 = {0};
    int have_stock = (stock && stock->has_vf &&
                      lookup_point(stock, 800.0f, &stock800) &&
                      lookup_point(stock, 825.0f, &stock825) &&
                      lookup_point(stock, 850.0f, &stock850) &&
                      lookup_point(stock, 900.0f, &stock900));

    for (int slot = 1; slot <= 5; ++slot) {
        char name[32];
        snprintf(name, sizeof(name), "Profile%d", slot);
        const cfg_section_t *s = find_section(secs, sec_cnt, name);
        if (!s) {
            printf("[%s] (empty)\n", name);
            continue;
        }
        printf("[%s] Core=%ld kHz | Mem=%+ld MHz | Curve=%s (%u pts)\n",
               s->name, s->has_core ? s->core_khz : 0L,
               s->has_mem ? s->mem_khz / 1000L : 0L,
               s->has_vf ? "OK" : "NONE", s->vf_count);
        if (s->has_vf) {
            vf_point_t p800, p825, p850, p900;
            int stale_bug = 0;
            if (have_stock && lookup_point(s, 825.0f, &p825) && fabsf(p825.base_mhz - stock825.base_mhz) > 100.0f) {
                stale_bug = 1;
            }
            if (lookup_point(s, 800.0f, &p800) && lookup_point(s, 850.0f, &p850) && lookup_point(s, 900.0f, &p900)) {
                float r800 = (have_stock ? stock800.base_mhz : p800.base_mhz) + p800.delta_mhz;
                float r850 = (have_stock ? stock850.base_mhz : p850.base_mhz) + p850.delta_mhz;
                float r900 = (have_stock ? stock900.base_mhz : p900.base_mhz) + p900.delta_mhz;
                printf("  800mV=%.0f (real %.0f) | 850mV=%.0f (real %.0f) | 900mV=%.0f (real %.0f)\n",
                       p800.base_mhz + p800.delta_mhz, r800,
                       p850.base_mhz + p850.delta_mhz, r850,
                       p900.base_mhz + p900.delta_mhz, r900);
                if (stale_bug && (r850 + 5.0f < r800 || r900 + 5.0f < r800)) {
                    printf("  [!] WARNING: Stale saved base (%.0f vs stock %.0f at 825mV) -> clamps above 800 mV!\n",
                           p825.base_mhz, stock825.base_mhz);
                } else if (stale_bug) {
                    printf("  [~] Note: Saved base shifted by global CoreClkBoost offset (%+ld MHz).\n",
                           s->has_core ? s->core_khz / 1000L : 0L);
                } else if (slot > 1) {
                    printf("  [OK] Clean stock-based VF table.\n");
                }
            }
        }
    }

}

static int check_targets(int slot, float target_mv, float live_target_mhz, int mem_mhz) {
    if (slot < 2 || slot > 5) {
        fprintf(stderr, "ERROR: Slot must be between 2 and 5.\n");
        return 1;
    }
    if (target_mv < 750.0f || target_mv > 1000.0f) {
        fprintf(stderr, "ERROR: Target voltage must be between 750 and 1000 mV.\n");
        return 1;
    }
    if (live_target_mhz < 1200.0f || live_target_mhz > 2200.0f) {
        fprintf(stderr, "ERROR: Target clock must be between 1200 and 2200 MHz.\n");
        return 1;
    }
    if (mem_mhz < 0 || mem_mhz > 1000) {
        fprintf(stderr, "ERROR: Memory offset must be 0..1000 MHz.\n");
        return 1;
    }

    return 0;
}

static int build_profile(const uint8_t *raw, size_t raw_len, const cfg_section_t *secs,
                         size_t sec_cnt, int slot, float target_mv, float live_target_mhz,
                         float thermal_comp_mhz, int mem_mhz, uint8_t **result, size_t *length) {
    const cfg_section_t *p1 = find_section(secs, sec_cnt, "Profile1");
    if (!p1 || !p1->has_vf || p1->vf_ver != VF_HDR_VERSION || p1->core_khz != 0 || p1->mem_khz != 0) {
        fprintf(stderr, "ERROR: [Profile1] must be an unmodified stock curve (Core=0, Mem=0). Open Afterburner -> Profile 1 -> Reset -> Save.\n");
        return 1;
    }
    for (uint32_t i = 0; i < p1->vf_count; ++i) {
        if (fabsf(p1->pts[i].delta_mhz) > 0.05f) {
            fprintf(stderr, "ERROR: [Profile1] has non-zero VF deltas (at %.2f mV: %.2f). Reset Profile 1 first.\n",
                    p1->pts[i].mv, p1->pts[i].delta_mhz);
            return 1;
        }
    }

    vf_point_t pt700, pt_target;
    if (!lookup_point(p1, 700.0f, &pt700) || !lookup_point(p1, target_mv, &pt_target)) {
        fprintf(stderr, "ERROR: Requested voltage %.2f mV not on Afterburner VF grid (use multiples of 6.25 mV, e.g., 800, 825, 850, 875).\n",
                target_mv);
        return 1;
    }

    float saved_target = live_target_mhz - thermal_comp_mhz;
    if (saved_target <= pt700.base_mhz) {
        fprintf(stderr, "ERROR: Adjusted target %.1f MHz must exceed 700 mV stock %.1f MHz.\n",
                saved_target, pt700.base_mhz);
        return 1;
    }

    uint8_t new_vf[VF_BYTES];
    memcpy(new_vf, p1->vf_bytes, VF_BYTES);
    float prev_total = -1.0f;
    for (uint32_t i = 0; i < p1->vf_count; ++i) {
        float mv = p1->pts[i].mv;
        float mhz = p1->pts[i].base_mhz;
        float delta = 0.0f;
        if (mv <= 700.0f) {
            delta = 0.0f;
        } else if (mv < target_mv) {
            float interp = pt700.base_mhz + (saved_target - pt700.base_mhz) * (mv - 700.0f) / (target_mv - 700.0f);
            delta = interp - mhz;
        } else {
            delta = saved_target - mhz;
        }
        float total = mhz + delta;
        if (!isfinite(total) || total + 0.01f < prev_total) {
            fprintf(stderr, "ERROR: Curve monotonicity check failed at %.2f mV\n", mv);
            return 1;
        }
        prev_total = total;
        memcpy(new_vf + 12 + 12 * i + 8, &delta, 4);
    }

    char vf_hex[VF_BYTES * 2 + 1];
    bytes_to_hex_upper(new_vf, p1->vf_len, vf_hex);

    char slot_name[32];
    snprintf(slot_name, sizeof(slot_name), "Profile%d", slot);
    const cfg_section_t *existing = find_section(secs, sec_cnt, slot_name);

    int has_crlf = (strstr((const char *)raw, "\r\n") != NULL);
    const char *nl = has_crlf ? "\r\n" : "\n";

    char new_section[VF_BYTES * 2 + 256];
    int sec_len = snprintf(new_section, sizeof(new_section),
        "[%s]%sFormat=2%sCoreClkBoost=0%sVFCurve=%s%sMemClkBoost=%d%s",
        slot_name, nl, nl, nl, vf_hex, nl, mem_mhz * 1000, nl);

    size_t out_cap = raw_len + (size_t)sec_len + 16;
    uint8_t *out_buf = (uint8_t *)malloc(out_cap);
    if (!out_buf) return 1;

    size_t out_pos = 0;
    if (existing) {
        memcpy(out_buf + out_pos, raw, existing->start_off);
        out_pos += existing->start_off;
        memcpy(out_buf + out_pos, new_section, (size_t)sec_len);
        out_pos += (size_t)sec_len;
        if (existing->end_off < raw_len) {
            memcpy(out_buf + out_pos, raw + existing->end_off, raw_len - existing->end_off);
            out_pos += raw_len - existing->end_off;
        }
    } else {
        memcpy(out_buf, raw, raw_len);
        out_pos = raw_len;
        if (out_pos > 0 && out_buf[out_pos - 1] != '\n') {
            memcpy(out_buf + out_pos, nl, strlen(nl));
            out_pos += strlen(nl);
        }
        memcpy(out_buf + out_pos, new_section, (size_t)sec_len);
        out_pos += (size_t)sec_len;
    }

    out_buf[out_pos] = 0; /* Numeric fields may end at EOF during validation. */
    *result = out_buf;
    *length = out_pos;
    return 0;
}

#endif
