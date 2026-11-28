/*
 * SPDX-License-Identifier: MIT
 * WPO First-Party Bootloader Core — Generic Types & Board Profile Contract
 * Shared across all Windows Phone 8 / 8.1 / 10 Mobile (ARM32 UEFI) and
 * future Windows Phone 7 (bare-metal HAL) targets.
 */
#ifndef WPO_BOOT_TYPES_H
#define WPO_BOOT_TYPES_H

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef int                i32;

typedef struct {
    const char *board_name;          /* e.g. "Nokia Lumia 1520 (RM-940)" */
    const char *product_usb_name;    /* e.g. "WPO Bootloader (RM-940)" */
    const char *serial_usb_name;     /* e.g. "WPO-RM940-001" */
    const char *write_allowlist;     /* Strictly allowlisted flash partition (e.g. "Data") */
    u32         ram_base_override;   /* 0 = auto-detect from UEFI GetMemoryMap() */
    u32         ram_size_override;   /* 0 = auto-detect from UEFI GetMemoryMap() */
    u32         zimage_load_addr;    /* Preferred safe RAM address for ARM32 zImage */
    u32         dtb_load_addr;       /* Preferred safe RAM address for patched DTB */
    u32         initrd_load_addr;    /* Preferred safe RAM address for initramfs */
    u16         usb_mode_scancode;   /* UEFI ScanCode to enter WPO-USB (0x02 = Volume Down) */
} wpo_board_profile;

static inline void wpo_memzero(void *p, u32 n)
{
    u8 *b = (u8 *)p;
    for (u32 i = 0; i < n; i++) b[i] = 0;
}

static inline void wpo_memcpy(void *dst, const void *src, u32 n)
{
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0; i < n; i++) d[i] = s[i];
}

static inline u32 wpo_strlen(const char *s)
{
    u32 n = 0;
    while (s && s[n]) n++;
    return n;
}

static inline i32 wpo_streq(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

static inline i32 wpo_streq_n(const char *a, const char *b, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        if (a[i] != b[i]) return 0;
        if (a[i] == 0) return 1;
    }
    return a[n] == 0;
}

static inline u16 rd_u16le(const u8 *p) { return (u16)(p[0] | ((u16)p[1] << 8)); }
static inline u32 rd_u32le(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static inline u64 rd_u64le(const u8 *p) { return (u64)rd_u32le(p) | ((u64)rd_u32le(p + 4) << 32); }

static inline void wpo_fmt_u64(char *out, u64 v)
{
    char tmp[24];
    u32 p = 0;
    if (v == 0ULL) { out[0] = '0'; out[1] = 0; return; }
    while (v > 0ULL && p < 22U) {
        u64 q = 0ULL;
        u32 r = 0U;
        for (i32 bit = 63; bit >= 0; bit--) {
            r = (r << 1) | (u32)((v >> bit) & 1ULL);
            if (r >= 10U) { r -= 10U; q |= (1ULL << bit); }
        }
        tmp[p++] = (char)('0' + r);
        v = q;
    }
    u32 i = 0;
    while (p > 0U) out[i++] = tmp[--p];
    out[i] = 0;
}

static inline void wpo_str_cat(char *dst, u32 cap, const char *src)
{
    u32 d = wpo_strlen(dst);
    u32 i = 0;
    while (src && src[i] && d + i + 1U < cap) {
        dst[d + i] = src[i];
        i++;
    }
    if (d + i < cap) dst[d + i] = 0;
}

#endif /* WPO_BOOT_TYPES_H */
