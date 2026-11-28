/*
 * SPDX-License-Identifier: MIT
 * WPO First-Party Bootloader Core — Generic In-Memory FDT v17 Patcher
 * Patches /memory (reg) and /chosen (bootargs, linux,initrd-start/end).
 */
#ifndef WPO_FDT_H
#define WPO_FDT_H

#include "wpo_boot_types.h"

#define FDT_MAGIC       0xD00DFEEDU
#define FDT_BEGIN_NODE  1U
#define FDT_END_NODE    2U
#define FDT_PROP        3U
#define FDT_NOP         4U
#define FDT_END         9U

static inline u32 rd_be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

static inline void wr_be32(u8 *p, u32 v)
{
    p[0] = (u8)((v >> 24) & 0xFFU);
    p[1] = (u8)((v >> 16) & 0xFFU);
    p[2] = (u8)((v >> 8)  & 0xFFU);
    p[3] = (u8)(v & 0xFFU);
}

static inline u32 align4(u32 v) { return (v + 3U) & ~3U; }

typedef struct {
    u8 *buf;
    u32 cap;
    u32 len;
} fdt_writer;

static void fw_u32(fdt_writer *w, u32 v)
{
    if (w->len + 4U <= w->cap) wr_be32(w->buf + w->len, v);
    w->len += 4U;
}

static void fw_bytes_aligned(fdt_writer *w, const u8 *src, u32 n)
{
    u32 al = align4(n);
    if (w->len + al <= w->cap) {
        wpo_memcpy(w->buf + w->len, src, n);
        for (u32 i = n; i < al; i++) w->buf[w->len + i] = 0;
    }
    w->len += al;
}

static u32 fdt_find_or_add_str(u8 *strs, u32 *str_len, u32 str_cap, const char *name)
{
    u32 off = 0;
    while (off < *str_len) {
        if (wpo_streq((const char *)(strs + off), name))
            return off;
        off += wpo_strlen((const char *)(strs + off)) + 1U;
    }
    u32 nlen = wpo_strlen(name) + 1U;
    if (*str_len + nlen > str_cap) return 0U;
    u32 res = *str_len;
    wpo_memcpy(strs + res, name, nlen);
    *str_len += nlen;
    return res;
}

static void fdt_emit_prop(fdt_writer *w, u8 *strs, u32 *str_len, u32 str_cap,
                          const char *name, const u8 *val, u32 vlen)
{
    u32 noff = fdt_find_or_add_str(strs, str_len, str_cap, name);
    fw_u32(w, FDT_PROP);
    fw_u32(w, vlen);
    fw_u32(w, noff);
    fw_bytes_aligned(w, val, vlen);
}

static i32 fdt_name_is(const char *node_name, const char *prefix)
{
    u32 i = 0;
    while (prefix[i]) {
        if (node_name[i] != prefix[i]) return 0;
        i++;
    }
    return (node_name[i] == 0 || node_name[i] == '@');
}

static i32 wpo_fdt_patch(
    const u8 *src, u32 src_len,
    u8 *dst, u32 dst_cap,
    u32 mem_base, u32 mem_size,
    const char *cmdline,
    u32 initrd_start, u32 initrd_end,
    u32 *out_len)
{
    if (src_len < 40U || rd_be32(src) != FDT_MAGIC)
        return -1;

    u32 off_struct  = rd_be32(src + 8);
    u32 off_strings = rd_be32(src + 12);
    u32 off_rsvmap  = rd_be32(src + 16);
    u32 sz_strings  = rd_be32(src + 32);
    u32 sz_struct   = rd_be32(src + 36);
    if (off_struct + sz_struct > src_len || off_strings + sz_strings > src_len)
        return -2;

    static u8 tmp_struct[131072];
    static u8 tmp_strings[32768];
    if (sz_strings + 512U > sizeof(tmp_strings) || sz_struct + 4096U > sizeof(tmp_struct))
        return -3;

    wpo_memcpy(tmp_strings, src + off_strings, sz_strings);
    u32 str_len = sz_strings;

    /* Assign field-by-field so no optimization level (-Os/-O2) emits a pointer literal into .data */
    fdt_writer w;
    w.buf = tmp_struct;
    w.cap = sizeof(tmp_struct);
    w.len = 0U;

    u8 mem_reg[8];
    wr_be32(mem_reg + 0, mem_base);
    wr_be32(mem_reg + 4, mem_size);
    u8 initrd_s_be[4], initrd_e_be[4];
    wr_be32(initrd_s_be, initrd_start);
    wr_be32(initrd_e_be, initrd_end);

    u32 pos = 0;
    i32 depth = 0;
    i32 in_chosen = 0;
    i32 in_memory = 0;
    i32 saw_chosen = 0;
    i32 saw_memory = 0;

    while (pos + 4U <= sz_struct) {
        u32 tok = rd_be32(src + off_struct + pos);
        pos += 4U;

        if (tok == FDT_BEGIN_NODE) {
            const char *name = (const char *)(src + off_struct + pos);
            u32 nlen = wpo_strlen(name) + 1U;
            pos += align4(nlen);
            depth++;
            fw_u32(&w, FDT_BEGIN_NODE);
            fw_bytes_aligned(&w, (const u8 *)name, nlen);
            if (depth == 2 && fdt_name_is(name, "chosen")) {
                in_chosen = 1; saw_chosen = 1;
                /* Emit injected properties BEFORE any existing props or child nodes (FDT v17 spec!) */
                if (cmdline && cmdline[0])
                    fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                  "bootargs", (const u8 *)cmdline, wpo_strlen(cmdline) + 1U);
                if (initrd_end > initrd_start) {
                    fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                  "linux,initrd-start", initrd_s_be, 4U);
                    fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                  "linux,initrd-end", initrd_e_be, 4U);
                }
            } else if (depth == 2 && fdt_name_is(name, "memory")) {
                in_memory = 1; saw_memory = 1;
                fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                              "device_type", (const u8 *)"memory", 7U);
                fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                              "reg", mem_reg, 8U);
            }
        } else if (tok == FDT_PROP) {
            u32 plen = rd_be32(src + off_struct + pos);
            u32 noff = rd_be32(src + off_struct + pos + 4U);
            const u8 *pval = src + off_struct + pos + 8U;
            pos += 8U + align4(plen);
            const char *pname = (const char *)(src + off_strings + noff);

            if (in_chosen && depth == 2 &&
                (wpo_streq(pname, "bootargs") ||
                 wpo_streq(pname, "linux,initrd-start") ||
                 wpo_streq(pname, "linux,initrd-end")))
                continue;
            if (in_memory && depth == 2 &&
                (wpo_streq(pname, "reg") || wpo_streq(pname, "device_type")))
                continue;

            fw_u32(&w, FDT_PROP);
            fw_u32(&w, plen);
            fw_u32(&w, noff);
            fw_bytes_aligned(&w, pval, plen);
        } else if (tok == FDT_END_NODE) {
            if (in_chosen && depth == 2) {
                in_chosen = 0;
            } else if (in_memory && depth == 2) {
                in_memory = 0;
            } else if (depth == 1) {
                if (!saw_memory) {
                    fw_u32(&w, FDT_BEGIN_NODE);
                    fw_bytes_aligned(&w, (const u8 *)"memory", 7U);
                    fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                  "device_type", (const u8 *)"memory", 7U);
                    fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                  "reg", mem_reg, 8U);
                    fw_u32(&w, FDT_END_NODE);
                }
                if (!saw_chosen) {
                    fw_u32(&w, FDT_BEGIN_NODE);
                    fw_bytes_aligned(&w, (const u8 *)"chosen", 7U);
                    if (cmdline && cmdline[0])
                        fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                      "bootargs", (const u8 *)cmdline, wpo_strlen(cmdline) + 1U);
                    if (initrd_end > initrd_start) {
                        fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                      "linux,initrd-start", initrd_s_be, 4U);
                        fdt_emit_prop(&w, tmp_strings, &str_len, sizeof(tmp_strings),
                                      "linux,initrd-end", initrd_e_be, 4U);
                    }
                    fw_u32(&w, FDT_END_NODE);
                }
            }
            depth--;
            fw_u32(&w, FDT_END_NODE);
        } else if (tok == FDT_NOP) {
            fw_u32(&w, FDT_NOP);
        } else if (tok == FDT_END) {
            fw_u32(&w, FDT_END);
            break;
        }
    }

    u32 rsv_len = 16U;
    while (off_rsvmap + rsv_len <= src_len) {
        u64 a = rd_u64le(src + off_rsvmap + rsv_len - 16U);
        u64 s = rd_u64le(src + off_rsvmap + rsv_len - 8U);
        if (a == 0ULL && s == 0ULL) break;
        rsv_len += 16U;
    }

    u32 new_rsv_off = 40U;
    u32 new_str_struct_off = (new_rsv_off + rsv_len + 7U) & ~7U;
    u32 new_strings_off = new_str_struct_off + w.len;
    u32 total = align4(new_strings_off + str_len);
    if (total > dst_cap) return -4;

    wpo_memzero(dst, total);
    wpo_memcpy(dst, src, 40U);
    wr_be32(dst + 4,  total);
    wr_be32(dst + 8,  new_str_struct_off);
    wr_be32(dst + 12, new_strings_off);
    wr_be32(dst + 16, new_rsv_off);
    wr_be32(dst + 32, str_len);
    wr_be32(dst + 36, w.len);

    wpo_memcpy(dst + new_rsv_off, src + off_rsvmap, rsv_len);
    wpo_memcpy(dst + new_str_struct_off, tmp_struct, w.len);
    wpo_memcpy(dst + new_strings_off, tmp_strings, str_len);

    if (out_len) *out_len = total;
    return 0;
}

#endif /* WPO_FDT_H */
