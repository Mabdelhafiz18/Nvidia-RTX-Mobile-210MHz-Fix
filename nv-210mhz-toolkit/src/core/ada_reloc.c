#include "vbios.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    size_t   start;
    size_t   length;
    uint8_t  type;
    uint16_t sig;
    size_t   ds;
    size_t   npde;
    int      has_npde;
    int      last;
} ada_rom_img_t;

typedef struct {
    size_t off;
    int    is_m;
} ada_ptr_site_t;

static uint32_t ada_reloc_addr(
    uint32_t val,
    uint32_t low0, uint32_t low1,
    uint32_t vfe0, uint32_t vfe1,
    uint32_t tail0, uint32_t tail1,
    uint32_t dest_low, uint32_t dest_tail
) {
    if (val >= low0 && val < low1) return val - low0 + dest_low;
    if (val >= vfe0 && val < vfe1) return val - (vfe0 - low0);
    if (val >= tail0 && val < tail1) return val - tail0 + dest_tail;
    return val;
}

static int ada_has_rom_hdr(const uint8_t *buf, size_t len, size_t at, uint16_t sig) {
    if (at + 0x1Au > len) return 0;
    size_t rel = rd_u16(buf + at + 0x18u);
    if (at + rel + 4u > len) return 0;
    if (sig == 0xAA55u) return memcmp(buf + at + rel, "PCIR", 4) == 0;
    return (memcmp(buf + at + rel, "PCIR", 4) == 0 || memcmp(buf + at + rel, "NPDS", 4) == 0);
}

int relocate_ada_mobile_to_512k(
    const uint8_t *raw, size_t raw_len,
    const vbios_analysis_t *info,
    uint8_t **out_buf, size_t *out_len,
    char *err, size_t err_sz
) {
    *out_buf = NULL;
    *out_len = 0;

    /* 1. Walk logical PCI/NPDS/NPDE image chain starting at 0 (EFI GOP already stripped) */
    ada_rom_img_t imgs[8];
    size_t img_cnt = 0;
    size_t at = 0;
    while (img_cnt < 8u) {
        if (at + 0x1Au > raw_len) {
            snprintf(err, err_sz, "Ada reloc: image header outside buffer at 0x%zx", at);
            return 0;
        }
        uint16_t sig = rd_u16(raw + at);
        if (sig != 0xAA55u && sig != 0x4E56u) {
            snprintf(err, err_sz, "Ada reloc: unexpected ROM signature 0x%04X at 0x%zx", sig, at);
            return 0;
        }
        size_t ds = at + rd_u16(raw + at + 0x18u);
        if (ds + 0x18u > raw_len ||
            memcmp(raw + ds, sig == 0xAA55u ? "PCIR" : "NPDS", 4) != 0) {
            snprintf(err, err_sz, "Ada reloc: missing PCIR/NPDS structure at 0x%zx", at);
            return 0;
        }
        uint16_t blocks = rd_u16(raw + ds + 0x10u);
        int last = (raw[ds + 0x15u] & 0x80u) != 0;
        size_t npde = (ds + rd_u16(raw + ds + 0x0Au) + 0xFu) & ~(size_t)0xFu;
        int has_npde = 0;
        if (npde + 0x0Cu <= raw_len && memcmp(raw + npde, "NPDE", 4) == 0) {
            uint16_t rev = rd_u16(raw + npde + 4u);
            if (rev == 0x0100u || rev == 0x0101u) {
                has_npde = 1;
                blocks = rd_u16(raw + npde + 8u);
                if (rd_u16(raw + npde + 6u) >= 0x0Bu) {
                    last = (raw[npde + 0x0Au] & 0x80u) != 0;
                }
            }
        }
        size_t ilen = (size_t)blocks * 512u;
        if (ilen == 0 || at + ilen > raw_len) {
            snprintf(err, err_sz, "Ada reloc: invalid image length %zu at 0x%zx", ilen, at);
            return 0;
        }
        imgs[img_cnt].start    = at;
        imgs[img_cnt].length   = ilen;
        imgs[img_cnt].type     = raw[ds + 0x14u];
        imgs[img_cnt].sig      = sig;
        imgs[img_cnt].ds       = ds;
        imgs[img_cnt].npde     = npde;
        imgs[img_cnt].has_npde = has_npde;
        imgs[img_cnt].last     = last;
        img_cnt++;
        at += ilen;
        if (last) break;
    }

    if (img_cnt < 3u || imgs[0].type != 0x00u || imgs[0].sig != 0xAA55u || imgs[0].length != info->legacy_len) {
        snprintf(err, err_sz, "Ada reloc: unexpected ROM chain (count=%zu, first_type=0x%02X)",
                 img_cnt, img_cnt ? imgs[0].type : 0xFFu);
        return 0;
    }
    for (size_t i = 1; i < img_cnt; ++i) {
        if (imgs[i].type != 0xE0u || imgs[i].sig != 0x4E56u) {
            snprintf(err, err_sz, "Ada reloc: expansion image %zu is not NVIDIA 0xE0/NPDS", i);
            return 0;
        }
    }
    const ada_rom_img_t *last_img = &imgs[img_cnt - 1u];
    if (!last_img->has_npde) {
        snprintf(err, err_sz, "Ada reloc: final NPDS image missing NPDE header");
        return 0;
    }
    size_t view_len = at;
    size_t legacy_len = imgs[0].length;

    /* 2. Parse BIT tokens & collect all 32-bit pointer sites */
    size_t bit_off = info->bit_offset - info->legacy_base;
    static const uint8_t bit_sig[6] = {0xFF, 0xB8, 'B', 'I', 'T', 0x00};
    if (bit_off + 12u > legacy_len || memcmp(raw + bit_off, bit_sig, 6) != 0) {
        snprintf(err, err_sz, "Ada reloc: BIT header mismatch at 0x%zx", bit_off);
        return 0;
    }
    uint8_t b_hs = raw[bit_off + 8u];
    uint8_t b_ts = raw[bit_off + 9u];
    uint8_t b_cnt = raw[bit_off + 10u];
    size_t p_off = 0, p_sz = 0, c_off = 0, c_sz = 0, m_off = 0, m_sz = 0;
    size_t flcn_tok_off = 0, flcn_tok_sz = 0, i_off = 0, i_sz = 0;
    size_t tok_data[64];
    size_t tok_data_cnt = 0;
    for (uint8_t k = 0; k < b_cnt; ++k) {
        const uint8_t *t = raw + bit_off + b_hs + (size_t)k * b_ts;
        uint8_t tid = t[0], tver = t[1];
        uint16_t tsz = rd_u16(t + 2u);
        uint16_t td  = rd_u16(t + 4u);
        if (td > 0 && tok_data_cnt < 64u) tok_data[tok_data_cnt++] = td;
        if (tid == 'P' && tver == 2u) { p_off = td; p_sz = tsz; }
        else if (tid == 'C' && tver == 2u) { c_off = td; c_sz = tsz; }
        else if (tid == 'M' && tver == 2u) { m_off = td; m_sz = tsz; }
        else if (tid == 'p' && tver == 2u) { flcn_tok_off = td; flcn_tok_sz = tsz; }
        else if (tid == 'i' && tver == 2u) { i_off = td; i_sz = tsz; }
    }
    if (!p_off || p_sz < 0xECu || !c_off || c_sz < 4u || !m_off || m_sz < 9u ||
        !flcn_tok_off || flcn_tok_sz != 4u || !i_off || i_sz < 0x6Eu ||
        p_off + p_sz > legacy_len || c_off + c_sz > legacy_len ||
        m_off + m_sz > legacy_len || i_off + i_sz > legacy_len) {
        snprintf(err, err_sz, "Ada reloc: required BIT v2 tokens (P/C/M/p/i) missing or unexpected");
        return 0;
    }

    ada_ptr_site_t sites[256];
    size_t site_cnt = 0;
    for (size_t o = 0; o + 4u <= p_sz && site_cnt < 256u; o += 4u) {
        sites[site_cnt++] = (ada_ptr_site_t){p_off + o, 0};
    }
    for (size_t o = 0; o + 4u <= c_sz && site_cnt < 256u; o += 4u) {
        sites[site_cnt++] = (ada_ptr_site_t){c_off + o, 0};
    }
    for (size_t o = 5; o + 4u <= m_sz && site_cnt < 256u; o += 4u) {
        sites[site_cnt++] = (ada_ptr_site_t){m_off + o, 1};
    }
    if (site_cnt + 3u <= 256u) {
        sites[site_cnt++] = (ada_ptr_site_t){flcn_tok_off, 0};
        sites[site_cnt++] = (ada_ptr_site_t){i_off + 0x60u, 0};
        sites[site_cnt++] = (ada_ptr_site_t){i_off + 0x6Au, 0};
    }

    /* 3. Derive r_low, vfe, and r_tail dynamically from table headers */
    uint32_t rammap     = rd_u32(raw + p_off + 0x04u);
    uint32_t tweak      = rd_u32(raw + p_off + 0x08u);
    uint32_t vfe_s      = rd_u32(raw + p_off + 0x20u);
    uint32_t after_vfe  = rd_u32(raw + p_off + 0x28u);
    uint32_t before_vfe = rd_u32(raw + p_off + 0xE8u);
    if (rammap + 6u > view_len || raw[rammap] != 0x11u) {
        snprintf(err, err_sz, "Ada reloc: memory clock table header mismatch at 0x%x", rammap);
        return 0;
    }
    uint32_t rm_end = rammap + raw[rammap + 1u] +
        (uint32_t)raw[rammap + 5u] * ((uint32_t)raw[rammap + 2u] + (uint32_t)raw[rammap + 4u] * (uint32_t)raw[rammap + 3u]);
    if (rm_end != tweak || tweak >= vfe_s || before_vfe + 4u > view_len) {
        snprintf(err, err_sz, "Ada reloc: memory clock table does not end at tweak table (0x%x vs 0x%x)", rm_end, tweak);
        return 0;
    }
    uint32_t bv_end = before_vfe + raw[before_vfe + 1u] + (uint32_t)raw[before_vfe + 2u] * (uint32_t)raw[before_vfe + 3u];
    if (bv_end != vfe_s || vfe_s + 8u > view_len || after_vfe <= vfe_s || after_vfe >= view_len) {
        snprintf(err, err_sz, "Ada reloc: pre-VFE/VFE boundary mismatch");
        return 0;
    }
    if (raw[vfe_s] != 0x30u || raw[vfe_s + 2u] != 0x19u || raw[vfe_s + 4u] != 0x19u ||
        ((after_vfe - vfe_s - raw[vfe_s + 1u]) % 0x19u) != 0) {
        snprintf(err, err_sz, "Ada reloc: VFE v3 header/entry alignment mismatch");
        return 0;
    }

    size_t content_end = view_len - 1u;
    while (content_end > (size_t)after_vfe && raw[content_end - 1u] == 0xFFu) content_end--;
    size_t tail_pad = (view_len - 1u - content_end < 0x40u) ? (view_len - 1u - content_end) : 0x40u;
    size_t tail_copy_end = content_end + tail_pad;
    size_t r_low_sz  = (size_t)(vfe_s - tweak);
    size_t vfe_sz    = (size_t)(after_vfe - vfe_s);
    size_t r_tail_sz = tail_copy_end - (size_t)after_vfe;

    /* 4. Anchor legacy zero area on BIT[M] zero tables */
    uint32_t min_m_zero = UINT32_MAX;
    for (size_t k = 0; k < site_cnt; ++k) {
        if (!sites[k].is_m) continue;
        uint32_t t = rd_u32(raw + sites[k].off);
        if (t > 0 && t < legacy_len && raw[t] == 0 && t < min_m_zero) min_m_zero = t;
    }
    if (min_m_zero == UINT32_MAX) {
        snprintf(err, err_sz, "Ada reloc: no BIT[M] zero table found in legacy ROM");
        return 0;
    }
    size_t z0 = min_m_zero, z1 = min_m_zero;
    while (z0 > 0 && raw[z0 - 1u] == 0) z0--;
    while (z1 < legacy_len && raw[z1] == 0) z1++;
    uint32_t max_res = min_m_zero;
    for (size_t k = 0; k < site_cnt; ++k) {
        if (!sites[k].is_m) continue;
        uint32_t t = rd_u32(raw + sites[k].off);
        if (t >= z0 && t < z1 && t > max_res) max_res = t;
    }
    const size_t DEST_GAP = 0x16D7u;
    const size_t DEST_END_MARGIN = 0x80u;
    size_t dest_low = (size_t)max_res + DEST_GAP;
    if (dest_low + r_low_sz + DEST_END_MARGIN > z1) {
        snprintf(err, err_sz, "Ada reloc: r_low (%zu B) does not fit legacy zero area (%zu B free)",
                 r_low_sz, (z1 > dest_low + DEST_END_MARGIN) ? (z1 - DEST_END_MARGIN - dest_low) : 0u);
        return 0;
    }

    /* 5. Locate dead FWSEC_DBG (app_id=0x45) slot in BIT[p] Falcon Ucode Table
     *    (skipped unconditionally on production silicon; FWSEC_PROD 0x85 stays untouched). */
    uint32_t falcon_ptr = rd_u32(raw + flcn_tok_off);
    if ((size_t)falcon_ptr + 6u > view_len) {
        snprintf(err, err_sz, "Ada reloc: BIT[p] Falcon table pointer out of range (0x%x)", falcon_ptr);
        return 0;
    }
    uint8_t f_hsz = raw[falcon_ptr + 1u];
    uint8_t f_esz = raw[falcon_ptr + 2u];
    uint8_t f_cnt = raw[falcon_ptr + 3u];
    if (f_hsz < 6u || f_esz < 6u || f_cnt == 0 || f_cnt > 64u ||
        (size_t)falcon_ptr + f_hsz + (size_t)f_cnt * f_esz > view_len) {
        snprintf(err, err_sz, "Ada reloc: invalid BIT[p] Falcon table header");
        return 0;
    }

    int dbg_idx = -1, prod_idx = -1;
    uint32_t dbg_start = 0, prod_start = 0;
    uint32_t desc_ptrs[64];
    size_t desc_cnt = 0;
    uint32_t min_desc = UINT32_MAX, max_desc = 0;
    for (uint8_t k = 0; k < f_cnt; ++k) {
        size_t eo = (size_t)falcon_ptr + f_hsz + (size_t)k * f_esz;
        uint8_t aid = raw[eo];
        uint32_t dp = rd_u32(raw + eo + 2u);
        if (aid != 0 && dp != 0) {
            if (dp >= tweak && dp < content_end) {
                snprintf(err, err_sz, "Ada reloc: Falcon app 0x%02X descriptor 0x%x lies inside moved region", aid, dp);
                return 0;
            }
            desc_ptrs[desc_cnt++] = dp;
            if (dp < min_desc) min_desc = dp;
            if (dp > max_desc) max_desc = dp;
        }
        if (aid == 0x45u) { dbg_idx = (int)k; dbg_start = dp; }
        else if (aid == 0x85u) { prod_idx = (int)k; prod_start = dp; }
    }
    if (dbg_idx < 0 || prod_idx < 0 || dbg_start < legacy_len || prod_start < legacy_len) {
        snprintf(err, err_sz, "Ada reloc: missing FWSEC_DBG (0x45) or FWSEC_PROD (0x85) in BIT[p]");
        return 0;
    }

    uint32_t dbg_end = UINT32_MAX;
    for (size_t k = 0; k < desc_cnt; ++k) {
        if (desc_ptrs[k] > dbg_start && desc_ptrs[k] < dbg_end) dbg_end = desc_ptrs[k];
    }
    if (dbg_end == UINT32_MAX || dbg_end > MAX_REG_VBIOS_SIZE || dbg_start + 0x2Cu > dbg_end) {
        snprintf(err, err_sz, "Ada reloc: invalid FWSEC_DBG bounds [0x%x..0x%x)", dbg_start, dbg_end);
        return 0;
    }
    uint32_t dbg_hdr_dw = rd_u32(raw + dbg_start);
    uint32_t dbg_stored = rd_u32(raw + dbg_start + 4u);
    if ((dbg_hdr_dw & 1u) == 0 || ((dbg_hdr_dw >> 8u) & 0xFFu) != 3u ||
        (size_t)dbg_start + 0x2Cu + dbg_stored > (size_t)dbg_end) {
        snprintf(err, err_sz, "Ada reloc: FWSEC_DBG descriptor is not a valid V3 ucode inside [0x%x..0x%x)",
                 dbg_start, dbg_end);
        return 0;
    }
    size_t dbg_avail = (size_t)(dbg_end - dbg_start);
    if (r_tail_sz > dbg_avail) {
        snprintf(err, err_sz, "Ada reloc: r_tail (%zu B) exceeds FWSEC_DBG capacity (%zu B)", r_tail_sz, dbg_avail);
        return 0;
    }
    size_t dest_tail = (size_t)dbg_start;

    /* 6. Verify VFE slide brings final NPDS image <= 512 KiB (0x80000) */
    size_t vfe_new_end = (size_t)tweak + vfe_sz;
    size_t last_logical = last_img->start;
    if (vfe_new_end + 1u <= last_logical) {
        snprintf(err, err_sz, "Ada reloc: VFE end 0x%zx precedes final NPDS start 0x%zx", vfe_new_end, last_logical);
        return 0;
    }
    size_t new_end = last_logical + (((vfe_new_end + 1u - last_logical) + 511u) & ~(size_t)511u);
    if (new_end > MAX_REG_VBIOS_SIZE) {
        snprintf(err, err_sz, "Ada reloc: relocated chain end 0x%zx still exceeds 512 KiB", new_end);
        return 0;
    }

    /* 7. Strict destination-window & unexplained-reference audit */
    for (size_t k = 0; k < tok_data_cnt; ++k) {
        size_t td = tok_data[k];
        if ((td >= dest_low && td < dest_low + r_low_sz) || (td >= dest_tail && td < dbg_end)) {
            snprintf(err, err_sz, "Ada reloc: BIT token data 0x%zx collides with destination window", td);
            return 0;
        }
    }
    uint32_t moved_starts[300];
    size_t moved_start_cnt = 0;
    moved_starts[moved_start_cnt++] = tweak;
    moved_starts[moved_start_cnt++] = vfe_s;
    moved_starts[moved_start_cnt++] = after_vfe;
    moved_starts[moved_start_cnt++] = (uint32_t)content_end;
    uint32_t ucode_hi = UINT32_MAX;
    for (size_t k = 0; k < site_cnt; ++k) {
        uint32_t t = rd_u32(raw + sites[k].off);
        if (!t) continue;
        if ((t >= dest_low && t < dest_low + r_low_sz) || (t >= dest_tail && t < dbg_end)) {
            snprintf(err, err_sz, "Ada reloc: BIT pointer 0x%x collides with destination window", t);
            return 0;
        }
        if (t > max_desc && t < ucode_hi) ucode_hi = t;
        if (t >= tweak && t < (uint32_t)content_end && moved_start_cnt < 300u) {
            moved_starts[moved_start_cnt++] = t;
        }
    }
    if (ucode_hi == UINT32_MAX) ucode_hi = tweak;

    /* Scan for any unexplained 32-bit reference to moved table starts (absolute or expansion-relative) */
    uint8_t *site_map = (uint8_t *)calloc(view_len, 1);
    if (!site_map) { snprintf(err, err_sz, "Out of memory"); return 0; }
    for (size_t k = 0; k < site_cnt; ++k) {
        if (sites[k].off < view_len) site_map[sites[k].off] = 1;
    }
    size_t npds1_s = imgs[1].start;
    size_t npds1_e = imgs[1].start + imgs[1].length;
    for (size_t pos = 0; pos + 4u <= view_len; ++pos) {
        if (site_map[pos]) continue;
        if (pos >= min_desc && pos < ucode_hi) continue;
        uint32_t v = rd_u32(raw + pos);
        if (v >= tweak && v < (uint32_t)content_end) {
            for (size_t m = 0; m < moved_start_cnt; ++m) {
                if (v == moved_starts[m]) {
                    free(site_map);
                    snprintf(err, err_sz, "Ada reloc: unexplained reference at 0x%zx -> 0x%x", pos, v);
                    return 0;
                }
            }
        }
        uint32_t v_rel = v + (uint32_t)legacy_len;
        if (v_rel >= tweak && v_rel < (uint32_t)content_end && !(pos >= npds1_s && pos < npds1_e)) {
            for (size_t m = 0; m < moved_start_cnt; ++m) {
                if (v_rel == moved_starts[m]) {
                    free(site_map);
                    snprintf(err, err_sz, "Ada reloc: unexplained expansion-relative ref at 0x%zx -> 0x%x", pos, v_rel);
                    return 0;
                }
            }
        }
    }
    free(site_map);

    /* 8. Render <= 512 KiB relocated image */
    uint8_t *out = (uint8_t *)malloc(new_end);
    if (!out) { snprintf(err, err_sz, "Out of memory"); return 0; }
    memcpy(out, raw, new_end);

    memset(out + dbg_start, 0xFF, dbg_avail);
    memcpy(out + dest_low, raw + tweak, r_low_sz);
    memcpy(out + dest_tail, raw + after_vfe, r_tail_sz);
    memcpy(out + tweak, raw + vfe_s, vfe_sz);
    memset(out + vfe_new_end, 0xFF, new_end - vfe_new_end);

    for (size_t k = 0; k < site_cnt; ++k) {
        uint32_t old_v = rd_u32(raw + sites[k].off);
        if (!old_v) continue;
        uint32_t new_v = ada_reloc_addr(
            old_v, tweak, vfe_s, vfe_s, after_vfe, after_vfe, (uint32_t)content_end,
            (uint32_t)dest_low, (uint32_t)dest_tail);
        if (new_v != old_v) wr_u32(out + sites[k].off, new_v);
    }

    /* Clear dead 0x45 (FWSEC_DBG) slot in relocated BIT[p] table; confirm 0x85 (FWSEC_PROD) untouched */
    uint32_t new_falcon_ptr = rd_u32(out + flcn_tok_off);
    size_t dbg_eo_new = (size_t)new_falcon_ptr + f_hsz + (size_t)dbg_idx * f_esz;
    size_t prod_eo_new = (size_t)new_falcon_ptr + f_hsz + (size_t)prod_idx * f_esz;
    if (dbg_eo_new + f_esz > new_end || prod_eo_new + f_esz > new_end ||
        out[dbg_eo_new] != 0x45u || rd_u32(out + dbg_eo_new + 2u) != dbg_start ||
        out[prod_eo_new] != 0x85u || rd_u32(out + prod_eo_new + 2u) != prod_start) {
        free(out);
        snprintf(err, err_sz, "Ada reloc: post-move BIT[p] verification failed");
        return 0;
    }
    memset(out + dbg_eo_new, 0, f_esz);

    /* Update final NPDS + NPDE 512-byte block length */
    uint16_t new_blocks = (uint16_t)((new_end - last_logical) / 512u);
    wr_u16(out + last_img->ds + 0x10u, new_blocks);
    wr_u16(out + last_img->npde + 0x08u, new_blocks);

    /* Recompute 8-bit checksums for Legacy (0..legacy_len) and final NPDS (last_logical..new_end) */
    size_t sum_ranges[2][2] = { {0, legacy_len}, {last_logical, new_end} };
    for (int r = 0; r < 2; ++r) {
        size_t s0 = sum_ranges[r][0], s1 = sum_ranges[r][1];
        out[s1 - 1u] = 0;
        uint32_t acc = 0;
        for (size_t k = s0; k < s1 - 1u; ++k) acc += out[k];
        out[s1 - 1u] = (uint8_t)((0u - acc) & 0xFFu);
    }

    /* 9. Final self-verification: checksums, unique BIT, no accidental 512B-aligned 55AA/VN headers */
    for (size_t i = 0; i < img_cnt; ++i) {
        size_t is0 = imgs[i].start;
        size_t is1 = (i + 1u == img_cnt) ? new_end : (imgs[i].start + imgs[i].length);
        uint32_t acc = 0;
        for (size_t k = is0; k < is1; ++k) acc += out[k];
        if ((acc & 0xFFu) != 0) {
            free(out);
            snprintf(err, err_sz, "Ada reloc: image %zu checksum non-zero (0x%02X)", i, acc & 0xFFu);
            return 0;
        }
    }
    int bit_hits = 0;
    for (size_t k = 0; k + 6u <= new_end; ++k) {
        if (memcmp(out + k, bit_sig, 6) == 0) bit_hits++;
    }
    if (bit_hits != 1) {
        free(out);
        snprintf(err, err_sz, "Ada reloc: expected unique BIT signature, found %d", bit_hits);
        return 0;
    }
    for (size_t o = 0x200u; o < new_end; o += 0x200u) {
        int is_start = 0;
        for (size_t i = 0; i < img_cnt; ++i) {
            if (imgs[i].start == o) { is_start = 1; break; }
        }
        if (is_start) continue;
        uint16_t s = rd_u16(out + o);
        if (s != 0xAA55u && s != 0x4E56u) continue;
        int preexisting_ok = (rd_u16(raw + o) == s &&
                              (s == 0xAA55u || o < legacy_len) &&
                              !ada_has_rom_hdr(raw, view_len, o, s) &&
                              !ada_has_rom_hdr(out, new_end, o, s));
        if (!preexisting_ok) {
            free(out);
            snprintf(err, err_sz, "Ada reloc: unexpected ROM signature 0x%04X at 0x%zx", s, o);
            return 0;
        }
    }

    *out_buf = out;
    *out_len = new_end;
    return 1;
}
