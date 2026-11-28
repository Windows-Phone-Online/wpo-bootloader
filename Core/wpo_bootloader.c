/*
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * WPO First-Party Multi-Device ARM32 UEFI Bootloader Core
 *
 * Device-agnostic core supporting Windows Phone 8, 8.1, and 10 Mobile ARM32 UEFI
 * handsets (selected via -DWPO_BOARD_HEADER="../Boards/wpo_board_<model>.h").
 * Zero BootShim.efi, zero lk1st, zero third-party bootloader dependencies.
 */

#include "wpo_uefi.h"
#include "wpo_disk_ext2.h"
#include "wpo_fdt.h"
#include "wpo_usb_usbfn.h"

#if defined(WPO_BOARD_HEADER)
#include WPO_BOARD_HEADER
#else
#include "../Boards/wpo_board_generic.h"
#endif

/* Freestanding compiler-required intrinsics for -nostdlib builds */
__attribute__((used))
void *memset(void *dst, int val, unsigned int n)
{
    u8 *b = (u8 *)dst;
    for (unsigned int i = 0; i < n; i++) b[i] = (u8)val;
    return dst;
}

__attribute__((used))
void *memcpy(void *dst, const void *src, unsigned int n)
{
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (unsigned int i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

/* Minimal 5x7 ASCII bitmap font (32..95) for resolution-independent GOP UI */
static const u8 g_font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00},
    {0x00,0x07,0x00,0x07,0x00}, {0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00}, {0x00,0x41,0x22,0x1C,0x00},
    {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08},
    {0x00,0x60,0x60,0x00,0x00}, {0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E},
    {0x00,0x36,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E}, {0x7E,0x11,0x11,0x11,0x7E},
    {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41},
    {0x7F,0x09,0x09,0x09,0x01}, {0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x02,0x0C,0x02,0x7F},
    {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E},
    {0x7F,0x09,0x19,0x29,0x46}, {0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63}, {0x07,0x08,0x70,0x08,0x07},
    {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00},
    {0x04,0x02,0x01,0x02,0x04}, {0x40,0x40,0x40,0x40,0x40},
};

static EFI_GRAPHICS_OUTPUT_PROTOCOL *g_gop = (EFI_GRAPHICS_OUTPUT_PROTOCOL *)0;
static u32 *g_fb = (u32 *)0;
static u32  g_fb_w = 0;
static u32  g_fb_h = 0;
static u32  g_fb_stride = 0;
static u32  g_ui_scale = 2;
static u32  g_log_y = 160;
static u32  g_bg_color = 0xFF0A0F18U;
static u32  g_accent_color = 0xFF0078D7U;
static i32  g_quiet_mode = 0;
static i32  g_ui_header_drawn = 0;
static const char *g_board_label = (const char *)0;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL g_blt_row[2048];

static u32 wpo_udiv_small(u32 num, u32 den)
{
    if (den == 0U) return 0U;
    u32 q = 0U;
    while (num >= den) {
        num -= den;
        q++;
    }
    return q;
}

typedef struct {
    i32  mode;          /* 0 = verbose/normal, 1 = fast/quiet (logo only), 2 = usb */
    char logo_path[128];
    u32  bg_color;      /* 0xFFRRGGBB */
    u32  accent_color;  /* 0xFFRRGGBB */
    u32  text_scale;    /* 0 = auto, 1..4 = explicit */
    u32  usb_wait_ms;   /* 0..5000 ms */
} wpo_boot_cfg;

/* NOTE: Do NOT run per-line DCCMVAC (fb_flush_dcache) over the live 0x00400000
 * framebuffer while UEFI DisplayDxe / MDP5 command-mode auto-refresh is active;
 * doing so stalls MDP5 PINGPONG_0_DONE on MSM8974 warm reboots. The ARMv7
 * set/way cache clean in wpo_arm_deinit_and_jump() flushes everything safely
 * after ExitBootServices(). */
static void fb_flush_dcache(u32 y, u32 h)
{
    (void)y;
    (void)h;
}

static void fb_rect(u32 x, u32 y, u32 w, u32 h, u32 argb)
{
    if (!g_fb || x >= g_fb_w || y >= g_fb_h) return;
    u32 max_w = (x + w <= g_fb_w) ? w : (g_fb_w - x);
    u32 max_h = (y + h <= g_fb_h) ? h : (g_fb_h - y);
    if (g_gop && g_gop->Blt) {
        EFI_GRAPHICS_OUTPUT_BLT_PIXEL px;
        px.Blue     = (u8)(argb & 0xFFU);
        px.Green    = (u8)((argb >> 8) & 0xFFU);
        px.Red      = (u8)((argb >> 16) & 0xFFU);
        px.Reserved = 0xFFU;
        g_gop->Blt(g_gop, &px, EfiBltVideoFill, 0, 0, x, y, max_w, max_h, 0);
        return;
    }
    for (u32 j = 0; j < max_h; j++) {
        u32 *row = g_fb + (y + j) * g_fb_stride + x;
        for (u32 i = 0; i < max_w; i++)
            row[i] = argb;
    }
}

static void fb_char(u32 x, u32 y, char ch, u32 scale, u32 argb)
{
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ch < 32 || ch > 95) ch = ' ';
    const u8 *glyph = g_font5x7[ch - 32];
    for (u32 col = 0; col < 5U; col++) {
        u8 bits = glyph[col];
        for (u32 row = 0; row < 7U; row++) {
            if (bits & (1U << row))
                fb_rect(x + col * scale, y + row * scale, scale, scale, argb);
        }
    }
}

static void fb_text(u32 x, u32 y, const char *s, u32 scale, u32 argb)
{
    if (!g_fb || !s || scale == 0U) return;
    u32 cx = x;
    u32 char_w = 6U * scale;
    while (*s) {
        if (cx + char_w > g_fb_w) break; /* Never draw past right edge of screen */
        fb_char(cx, y, *s++, scale, argb);
        cx += char_w;
    }
}

static void ui_draw_verbose_header(void)
{
    if (!g_fb) return;
    u32 margin = (g_fb_w >= 720U) ? 32U : 16U;
    u32 hdr_scale = g_ui_scale + 1U;
    if (margin * 2U + 18U * 6U * hdr_scale > g_fb_w && hdr_scale > 1U)
        hdr_scale--;
    u32 hdr_h = hdr_scale * 24U + g_ui_scale * 16U + 24U;
    fb_rect(0, 0, g_fb_w, g_fb_h, g_bg_color);
    fb_rect(0, 0, g_fb_w, hdr_h,  g_accent_color);
    fb_text(margin, 16U, "WPO BOOTLOADER 1.8", hdr_scale, 0xFFFFFFFFU);
    fb_text(margin, 16U + hdr_scale * 9U + 8U, g_board_label ? g_board_label : "WPO Device", g_ui_scale, 0xFFD0EAFFU);
    fb_flush_dcache(0U, g_fb_h);
    g_log_y = hdr_h + 24U;
    g_ui_header_drawn = 1;
}

/* Pure-integer bitwise square root (zero libgcc / soft-float dependency) */
static u32 wpo_isqrt(u32 n)
{
    u32 res = 0U;
    u32 bit = 1U << 30;
    while (bit > n) bit >>= 2;
    while (bit != 0U) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static u32 wpo_blend_rgb(u32 dst, u32 src, u32 alpha)
{
    if (alpha == 0U) return dst;
    if (alpha >= 255U) return 0xFF000000U | (src & 0x00FFFFFFU);
    u32 ia = 255U - alpha;
    u32 dr = (dst >> 16) & 0xFFU, dg = (dst >> 8) & 0xFFU, db = dst & 0xFFU;
    u32 sr = (src >> 16) & 0xFFU, sg = (src >> 8) & 0xFFU, sb = src & 0xFFU;
    u32 r = (sr * alpha + dr * ia + 128U) >> 8;
    u32 g = (sg * alpha + dg * ia + 128U) >> 8;
    u32 b = (sb * alpha + db * ia + 128U) >> 8;
    return 0xFF000000U | (r << 16) | (g << 8) | b;
}

static void fb_blit_row(u32 x, u32 y, u32 w)
{
    if (!g_fb || y >= g_fb_h || x >= g_fb_w || w == 0U) return;
    u32 max_w = (x + w <= g_fb_w) ? w : (g_fb_w - x);
    if (max_w > 2048U) max_w = 2048U;
    if (g_gop && g_gop->Blt) {
        g_gop->Blt(g_gop, g_blt_row, EfiBltBufferToVideo, 0, 0, x, y, max_w, 1, 0);
    } else {
        u32 *dst = g_fb + y * g_fb_stride + x;
        for (u32 i = 0U; i < max_w; i++) {
            dst[i] = 0xFF000000U
                   | ((u32)g_blt_row[i].Red << 16)
                   | ((u32)g_blt_row[i].Green << 8)
                   | (u32)g_blt_row[i].Blue;
        }
    }
}

static void fb_row_set(u32 idx, u32 argb)
{
    g_blt_row[idx].Blue     = (u8)(argb & 0xFFU);
    g_blt_row[idx].Green    = (u8)((argb >> 8) & 0xFFU);
    g_blt_row[idx].Red      = (u8)((argb >> 16) & 0xFFU);
    g_blt_row[idx].Reserved = 0xFFU;
}

/* Exact integer signed distance to a centered rounded rectangle (coordinates in subpixel units) */
static i32 wpo_sdf_round_rect(i32 px, i32 py, i32 hw, i32 hh, i32 cr)
{
    i32 ax = (px < 0 ? -px : px) - (hw - cr);
    i32 ay = (py < 0 ? -py : py) - (hh - cr);
    if (ax > 0 && ay > 0) {
        return (i32)wpo_isqrt((u32)(ax * ax + ay * ay)) - cr;
    }
    return ((ax > ay) ? ax : ay) - cr;
}

static i32 wpo_tri_edge(i32 px, i32 py, i32 ax, i32 ay, i32 bx, i32 by)
{
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

static i32 wpo_pt_in_tri(i32 px, i32 py, i32 x0, i32 y0, i32 x1, i32 y1, i32 x2, i32 y2)
{
    i32 e0 = wpo_tri_edge(px, py, x0, y0, x1, y1);
    i32 e1 = wpo_tri_edge(px, py, x1, y1, x2, y2);
    i32 e2 = wpo_tri_edge(px, py, x2, y2, x0, y0);
    i32 has_neg = (e0 < 0) || (e1 < 0) || (e2 < 0);
    i32 has_pos = (e0 > 0) || (e1 > 0) || (e2 > 0);
    return !(has_neg && has_pos);
}

/* Background color with subtle midnight slate vignette & soft radial ambient glow behind emblem */
static u32 ui_flash_bg_pixel(i32 x, i32 y, i32 cx, i32 cy, i32 glow_r, u32 accent)
{
    u32 base = 0xFF070A11U;
    i32 dx = x - cx;
    i32 dy = y - cy;
    /* Fast bounding check before integer sqrt */
    if (dx > -glow_r && dx < glow_r && dy > -glow_r && dy < glow_r) {
        u32 d2 = (u32)(dx * dx + dy * dy);
        u32 gr2 = (u32)(glow_r * glow_r);
        if (d2 < gr2) {
            u32 dist = wpo_isqrt(d2);
            u32 rem = (u32)glow_r - dist;
            /* Smooth quadratic falloff: alpha in 0..42 */
            u32 frac = wpo_udiv_small(rem * 255U, (u32)glow_r);
            u32 a = (frac * frac * 42U) >> 16;
            base = wpo_blend_rgb(base, accent, a);
        }
    }
    return base;
}

static void ui_draw_aa_pill(u32 px, u32 py, u32 pw, u32 ph, u32 fill_col, u32 border_col, i32 cx_bg, i32 cy_bg, i32 glow_r, u32 accent)
{
    if (!g_fb || pw == 0U || ph == 0U || pw > 2048U) return;
    i32 hw = (i32)(pw * 2U);      /* half-width in 4x subpixels */
    i32 hh = (i32)(ph * 2U);      /* half-height in 4x subpixels */
    i32 cr = hh;                  /* full capsule radius */
    i32 pcx = (i32)px + (i32)(pw >> 1);
    i32 pcy = (i32)py + (i32)(ph >> 1);

    for (u32 row = 0U; row < ph; row++) {
        i32 sy = (i32)(py + row);
        if ((u32)sy >= g_fb_h) break;
        i32 dy4 = (sy - pcy) * 4;
        for (u32 col = 0U; col < pw; col++) {
            i32 sx = (i32)(px + col);
            u32 bg = ui_flash_bg_pixel(sx, sy, cx_bg, cy_bg, glow_r, accent);
            i32 dx4 = (sx - pcx) * 4;
            i32 d = wpo_sdf_round_rect(dx4, dy4, hw, hh, cr);
            u32 out = bg;
            if (d <= -6) {
                out = fill_col;
            } else if (d < 4) {
                /* 1.5px crisp anti-aliased capsule rim */
                u32 rim_col = (d <= 0) ? border_col : wpo_blend_rgb(bg, border_col, (u32)((4 - d) * 63));
                if (d < -2) {
                    out = wpo_blend_rgb(fill_col, border_col, (u32)((d + 6) * 63));
                } else {
                    out = rim_col;
                }
            }
            fb_row_set(col, out);
        }
        fb_blit_row(px, (u32)sy, pw);
    }
}

static void ui_draw_usb_flash_mode(void)
{
    if (!g_fb || g_fb_w == 0U || g_fb_h == 0U) return;
    g_quiet_mode = 0;

    u32 accent = (g_accent_color & 0x00FFFFFFU) ? g_accent_color : 0xFF0078D7U;
    u32 accent_hi = wpo_blend_rgb(accent, 0xFF4CE0FFU, 130U);
    i32 cx = (i32)(g_fb_w >> 1);
    /* Emblem scale radius S: 176px on 1080p, 124px on 720p, 84px on 480p */
    i32 S = (g_fb_w >= 900U) ? 176 : ((g_fb_w >= 640U) ? 124 : 84);
    i32 cy = (g_fb_h >= 1200U) ? (i32)(g_fb_h * 7U / 24U) : (i32)(g_fb_h * 3U / 11U);
    i32 glow_r = S * 2 + (S >> 1);

    /* 1. Clear full canvas to deep midnight slate + paint smooth top accent bar */
    fb_rect(0U, 0U, g_fb_w, g_fb_h, 0xFF070A11U);
    u32 top_bar_h = (g_fb_h >= 1200U) ? 6U : 4U;
    for (u32 y = 0U; y < top_bar_h; y++) {
        for (u32 x = 0U; x < g_fb_w && x < 2048U; x++) {
            i32 dist_c = (i32)x - cx;
            if (dist_c < 0) dist_c = -dist_c;
            u32 shine = (dist_c < (cx >> 1)) ? (u32)wpo_udiv_small((u32)((cx >> 1) - dist_c) * 180U, (u32)(cx >> 1) + 1U) : 0U;
            fb_row_set(x, wpo_blend_rgb(accent, accent_hi, shine));
        }
        fb_blit_row(0U, y, g_fb_w);
    }

    /* 2. Render anti-aliased atmospheric halo + precision medallion + Lumia handset + vector bolt + USB cable */
    i32 box_half = glow_r;
    i32 x0 = cx - box_half;
    i32 x1 = cx + box_half;
    i32 y0 = cy - glow_r;
    i32 y1 = cy + S + (S * 78 / 100);
    if (x0 < 0) x0 = 0;
    if (x1 > (i32)g_fb_w) x1 = (i32)g_fb_w;
    if (y0 < (i32)top_bar_h) y0 = (i32)top_bar_h;
    if (y1 > (i32)g_fb_h) y1 = (i32)g_fb_h;
    u32 box_w = (u32)(x1 - x0);

    /* Subpixel (4x) geometry constants for crisp anti-aliased SDF rendering */
    i32 ring_r4     = S * 4;
    i32 ring_in4    = (S - ((S >= 120) ? 5 : 4)) * 4;
    i32 inner_rim4  = (S - ((S >= 120) ? 14 : 10)) * 4;
    i32 halo_out4   = (S + (S * 28 / 100)) * 4;
    i32 phone_cy4   = -(S * 12 / 100) * 4;
    i32 phone_hw4   = (S * 38 / 100) * 4;
    i32 phone_hh4   = (S * 60 / 100) * 4;
    i32 phone_cr4   = (S * 10 / 100) * 4;
    i32 scr_hw4     = (S * 31 / 100) * 4;
    i32 scr_hh4     = (S * 46 / 100) * 4;
    i32 scr_cr4     = (S * 4 / 100) * 4;
    i32 bolt_cy4    = phone_cy4;

    /* Razor-sharp 2-triangle vector lightning bolt vertices (relative to medallion center in 4x subpixels) */
    i32 b_top_x =  (S * 7 / 100) * 4,  b_top_y = bolt_cy4 - (S * 30 / 100) * 4;
    i32 b_ml_x  = -(S * 17 / 100) * 4, b_ml_y  = bolt_cy4 + (S * 2 / 100) * 4;
    i32 b_mc1_x =  (S * 2 / 100) * 4,  b_mc1_y = bolt_cy4 + (S * 2 / 100) * 4;
    i32 b_mc2_x = -(S * 2 / 100) * 4,  b_mc2_y = bolt_cy4 - (S * 2 / 100) * 4;
    i32 b_mr_x  =  (S * 17 / 100) * 4, b_mr_y  = bolt_cy4 - (S * 2 / 100) * 4;
    i32 b_bot_x = -(S * 7 / 100) * 4,  b_bot_y = bolt_cy4 + (S * 30 / 100) * 4;

    /* USB plug & cable below Lumia handset */
    i32 plug_cy4   = (S * 66 / 100) * 4;
    i32 plug_hw4   = (S * 13 / 100) * 4;
    i32 plug_hh4   = (S * 10 / 100) * 4;
    i32 plug_cr4   = (S * 4 / 100) * 4;
    i32 tip_cy4    = (S * 53 / 100) * 4;
    i32 tip_hw4    = (S * 8 / 100) * 4;
    i32 tip_hh4    = (S * 5 / 100) * 4;
    i32 collar_cy4 = (S * 82 / 100) * 4;
    i32 collar_hw4 = (S * 7 / 100) * 4;
    i32 collar_hh4 = (S * 8 / 100) * 4;
    i32 cable_hw4  = (S * 3 / 100) * 4;
    if (cable_hw4 < 6) cable_hw4 = 6;
    i32 cable_y0   = cy + (S * 86 / 100);
    i32 cable_y1   = y1;

    for (i32 sy = y0; sy < y1; sy++) {
        i32 ry = sy - cy;
        i32 ry4 = ry * 4;
        for (u32 col = 0U; col < box_w && col < 2048U; col++) {
            i32 sx = x0 + (i32)col;
            i32 rx = sx - cx;
            i32 rx4 = rx * 4;
            u32 px_col = ui_flash_bg_pixel(sx, sy, cx, cy, glow_r, accent);

            u32 d2_4 = (u32)(rx4 * rx4 + ry4 * ry4);
            i32 dist4 = (i32)wpo_isqrt(d2_4);

            /* Subtle diagonal 2-tone ring tint (accent top-left -> cyan-sky bottom-right) */
            i32 diag = rx + ry + S;
            u32 grad_t = (diag <= 0) ? 0U : ((diag >= S * 2) ? 255U : wpo_udiv_small((u32)diag * 255U, (u32)(S * 2)));
            u32 ring_col = wpo_blend_rgb(accent, accent_hi, grad_t);

            /* A. Soft glowing outer halo outside precision ring */
            if (dist4 > ring_r4 - 4 && dist4 < halo_out4) {
                u32 rem = (u32)(halo_out4 - dist4);
                u32 span = (u32)(halo_out4 - ring_r4 + 4);
                u32 f = wpo_udiv_small(rem * 255U, span);
                u32 ha = (f * f * 88U) >> 16;
                px_col = wpo_blend_rgb(px_col, ring_col, ha);
            }

            /* B. Dark sapphire-obsidian medallion glass interior */
            if (dist4 <= ring_r4 + 4) {
                i32 v_t = ry + S;
                u32 vg = (v_t <= 0) ? 0U : ((v_t >= S * 2) ? 255U : wpo_udiv_small((u32)v_t * 255U, (u32)(S * 2)));
                u32 glass = wpo_blend_rgb(0xFF0E1626U, 0xFF080D17U, vg);
                if (dist4 <= ring_r4 - 2) {
                    px_col = glass;
                } else if (dist4 < ring_r4 + 4) {
                    u32 cov = (u32)((ring_r4 + 4 - dist4) * 42);
                    px_col = wpo_blend_rgb(px_col, glass, cov);
                }

                /* Subtle inner hairline ring */
                i32 d_inrim = dist4 - inner_rim4;
                if (d_inrim < 0) d_inrim = -d_inrim;
                if (d_inrim < 5) {
                    px_col = wpo_blend_rgb(px_col, 0xFF283A56U, (u32)((5 - d_inrim) * 44));
                }

                /* Crisp anti-aliased 2-tone outer bezel ring */
                if (dist4 >= ring_in4 - 4 && dist4 <= ring_r4 + 4) {
                    u32 cov_in = (dist4 >= ring_in4 + 2) ? 255U : ((dist4 <= ring_in4 - 4) ? 0U : (u32)((dist4 - (ring_in4 - 4)) * 42));
                    u32 cov_out = (dist4 <= ring_r4 - 2) ? 255U : ((dist4 >= ring_r4 + 4) ? 0U : (u32)((ring_r4 + 4 - dist4) * 42));
                    u32 rcov = (cov_in < cov_out) ? cov_in : cov_out;
                    px_col = wpo_blend_rgb(px_col, ring_col, rcov);
                }
            }

            /* C. Sleek Lumia smartphone silhouette inside medallion */
            i32 d_phone = wpo_sdf_round_rect(rx4, ry4 - phone_cy4, phone_hw4, phone_hh4, phone_cr4);
            if (d_phone < 4) {
                u32 body_col = (ry4 < phone_cy4) ? 0xFF313F57U : 0xFF212B3DU;
                u32 edge_hi  = 0xFF5D7294U;
                u32 p_cov = (d_phone <= -3) ? 255U : (u32)((4 - d_phone) * 36);
                u32 final_body = (d_phone > -10) ? wpo_blend_rgb(body_col, edge_hi, (u32)((d_phone + 10) * 18)) : body_col;
                px_col = wpo_blend_rgb(px_col, final_body, p_cov);

                /* Obsidian glass screen inset */
                i32 d_scr = wpo_sdf_round_rect(rx4, ry4 - phone_cy4, scr_hw4, scr_hh4, scr_cr4);
                if (d_scr < 4) {
                    u32 scr_col = 0xFF070B13U;
                    /* Subtle bolt ambient glow on glass */
                    i32 bdx = rx;
                    i32 bdy = ry - (phone_cy4 >> 2);
                    u32 bd2 = (u32)(bdx * bdx + bdy * bdy);
                    u32 bg_r = (u32)(S * 34 / 100);
                    if (bd2 < bg_r * bg_r) {
                        u32 bd = wpo_isqrt(bd2);
                        u32 bf = wpo_udiv_small((bg_r - bd) * 255U, bg_r + 1U);
                        scr_col = wpo_blend_rgb(scr_col, accent_hi, (bf * bf * 70U) >> 16);
                    }
                    u32 s_cov = (d_scr <= -3) ? 255U : (u32)((4 - d_scr) * 36);
                    px_col = wpo_blend_rgb(px_col, scr_col, s_cov);
                }

                /* Subtle top speaker slit */
                i32 spk_y4 = phone_cy4 - (S * 53 / 100) * 4;
                i32 d_spk = wpo_sdf_round_rect(rx4, ry4 - spk_y4, (S * 9 / 100) * 4, 6, 4);
                if (d_spk < 3) {
                    px_col = wpo_blend_rgb(px_col, 0xFF566884U, (d_spk <= -2) ? 220U : (u32)((3 - d_spk) * 44));
                }

                /* Three tiny iconic Lumia capacitive nav dots along lower bezel */
                i32 nav_y4 = phone_cy4 + (S * 53 / 100) * 4;
                i32 nav_sp4 = (S * 16 / 100) * 4;
                for (i32 k = -1; k <= 1; k++) {
                    i32 ndx = rx4 - k * nav_sp4;
                    i32 ndy = ry4 - nav_y4;
                    i32 nd = (i32)wpo_isqrt((u32)(ndx * ndx + ndy * ndy));
                    if (nd < 11) {
                        u32 na = (nd <= 6) ? 185U : (u32)((11 - nd) * 37);
                        px_col = wpo_blend_rgb(px_col, (k == 0) ? 0xFFDCE8FAU : 0xFF8C9BB4U, na);
                    }
                }
            }

            /* D. 2x2 supersampled anti-aliased precision diagonal vector lightning bolt */
            if (rx > -(S * 24 / 100) && rx < (S * 24 / 100) &&
                ry > (bolt_cy4 >> 2) - (S * 34 / 100) && ry < (bolt_cy4 >> 2) + (S * 34 / 100)) {
                u32 top_hits = 0U;
                u32 bot_hits = 0U;
                for (i32 sy_s = -1; sy_s <= 1; sy_s += 2) {
                    for (i32 sx_s = -1; sx_s <= 1; sx_s += 2) {
                        i32 px4 = rx4 + sx_s;
                        i32 py4 = ry4 + sy_s;
                        if (wpo_pt_in_tri(px4, py4, b_top_x, b_top_y, b_ml_x, b_ml_y, b_mc1_x, b_mc1_y))
                            top_hits++;
                        else if (wpo_pt_in_tri(px4, py4, b_mc2_x, b_mc2_y, b_mr_x, b_mr_y, b_bot_x, b_bot_y))
                            bot_hits++;
                    }
                }
                u32 total_hits = top_hits + bot_hits;
                if (total_hits > 0U) {
                    u32 bolt_col = (top_hits >= bot_hits) ? 0xFFFFFFFFU : accent_hi;
                    px_col = wpo_blend_rgb(px_col, bolt_col, (total_hits == 4U) ? 255U : (total_hits * 64U));
                }
            }

            /* E. Sleek contoured USB plug, metallic connector tip, strain-relief collar & fading cable */
            i32 d_tip = wpo_sdf_round_rect(rx4, ry4 - tip_cy4, tip_hw4, tip_hh4, 4);
            if (d_tip < 4) {
                u32 metal = (rx < 0) ? 0xFFC5D0E0U : 0xFF93A1B8U;
                px_col = wpo_blend_rgb(px_col, metal, (d_tip <= -2) ? 255U : (u32)((4 - d_tip) * 42));
            }
            i32 d_plug = wpo_sdf_round_rect(rx4, ry4 - plug_cy4, plug_hw4, plug_hh4, plug_cr4);
            if (d_plug < 4) {
                u32 housing = (rx < 0) ? 0xFF3C4B66U : 0xFF283347U;
                if (d_plug > -8) housing = wpo_blend_rgb(housing, 0xFF6B80A2U, 110U);
                px_col = wpo_blend_rgb(px_col, housing, (d_plug <= -2) ? 255U : (u32)((4 - d_plug) * 42));
            }
            i32 d_col = wpo_sdf_round_rect(rx4, ry4 - collar_cy4, collar_hw4, collar_hh4, 6);
            if (d_col < 4) {
                px_col = wpo_blend_rgb(px_col, 0xFF222C3DU, (d_col <= -2) ? 255U : (u32)((4 - d_col) * 42));
            }
            if (sy >= cable_y0 && sy < cable_y1) {
                i32 abs_rx4 = (rx4 < 0) ? -rx4 : rx4;
                if (abs_rx4 < cable_hw4 + 4) {
                    u32 edge_a = (abs_rx4 <= cable_hw4 - 2) ? 255U : (u32)((cable_hw4 + 4 - abs_rx4) * 42);
                    u32 fade_rem = (u32)(cable_y1 - sy);
                    u32 fade_span = (u32)(cable_y1 - cable_y0) + 1U;
                    u32 fade_a = wpo_udiv_small(fade_rem * 220U, fade_span);
                    u32 ca = (edge_a * fade_a) >> 8;
                    px_col = wpo_blend_rgb(px_col, 0xFF445572U, ca);
                }
            }

            fb_row_set(col, px_col);
        }
        fb_blit_row((u32)x0, (u32)sy, box_w);
    }

    /* 3. Refined Modern Typography & Glowing Status Pill */
    u32 tscale = (g_fb_w >= 900U) ? 4U : ((g_fb_w >= 640U) ? 3U : 2U);
    const char *title = "WPO USB FLASH";
    u32 tw = 13U * 6U * tscale;
    u32 tx = (g_fb_w > tw) ? ((g_fb_w - tw) / 2U) : 16U;
    u32 ty = (u32)y1 + ((g_fb_h >= 1200U) ? 32U : 18U);
    fb_text(tx, ty, title, tscale, 0xFFF4F8FFU);

    u32 sscale = (g_fb_w >= 900U) ? 2U : 1U;
    const char *sub1 = "READY FOR PC CONNECTION  (1209:5750)";
    u32 s1w = 36U * 6U * sscale;
    u32 dot_pad = (g_fb_w >= 900U) ? 38U : 22U;
    u32 pill_pad_x = (g_fb_w >= 900U) ? 36U : 20U;
    u32 pill_w = s1w + dot_pad + pill_pad_x * 2U;
    if (pill_w > g_fb_w - 32U) pill_w = g_fb_w - 32U;
    u32 pill_h = sscale * 7U + ((g_fb_w >= 900U) ? 32U : 18U);
    u32 pill_x = (g_fb_w > pill_w) ? ((g_fb_w - pill_w) / 2U) : 16U;
    u32 pill_y = ty + tscale * 7U + ((g_fb_h >= 1200U) ? 32U : 18U);

    ui_draw_aa_pill(pill_x, pill_y, pill_w, pill_h, 0xFF101826U, 0xFF283A55U, cx, cy, glow_r, accent);

    /* Anti-aliased glowing emerald-cyan live status indicator dot inside pill */
    i32 dot_cx = (i32)(pill_x + pill_pad_x + 8U);
    i32 dot_cy = (i32)(pill_y + (pill_h >> 1));
    i32 dot_r  = (g_fb_w >= 900U) ? 7 : 4;
    i32 dot_box = dot_r + 6;
    for (i32 dy = -dot_box; dy <= dot_box; dy++) {
        i32 sy = dot_cy + dy;
        if (sy < 0 || (u32)sy >= g_fb_h) continue;
        for (i32 dx = -dot_box; dx <= dot_box; dx++) {
            i32 d4 = (i32)wpo_isqrt((u32)((dx * 4) * (dx * 4) + (dy * 4) * (dy * 4)));
            u32 pcol = 0xFF101826U;
            if (d4 <= dot_r * 4) {
                pcol = 0xFF2EE6A0U;
            } else if (d4 < dot_box * 4) {
                u32 ga = wpo_udiv_small((u32)(dot_box * 4 - d4) * 140U, (u32)((dot_box - dot_r) * 4) + 1U);
                pcol = wpo_blend_rgb(pcol, 0xFF2EE6A0U, ga);
            }
            fb_row_set((u32)(dx + dot_box), pcol);
        }
        fb_blit_row((u32)(dot_cx - dot_box), (u32)sy, (u32)(dot_box * 2 + 1));
    }

    u32 s1x = pill_x + pill_pad_x + dot_pad;
    u32 s1y = pill_y + ((pill_h - sscale * 7U) >> 1);
    fb_text(s1x, s1y, sub1, sscale, 0xFFE6F2FFU);

    /* Subtle hardware & bootloader version line */
    char sub2[128];
    sub2[0] = '\0';
    wpo_str_cat(sub2, sizeof(sub2), g_board_label ? g_board_label : "WPO Device");
    wpo_str_cat(sub2, sizeof(sub2), "  -  WPO BOOTLOADER 1.8");
    u32 s2len = 0U;
    while (sub2[s2len]) s2len++;
    u32 s2w = s2len * 6U * sscale;
    u32 s2x = (g_fb_w > s2w) ? ((g_fb_w - s2w) / 2U) : 16U;
    u32 s2y = pill_y + pill_h + ((g_fb_h >= 1200U) ? 24U : 14U);
    fb_text(s2x, s2y, sub2, sscale, 0xFF8392AAU);

    /* Soft center-lit horizontal divider rule above live USB servicing console log */
    u32 div_y = s2y + sscale * 7U + ((g_fb_h >= 1200U) ? 38U : 22U);
    u32 margin = (g_fb_w >= 720U) ? 48U : 20U;
    u32 div_w = (g_fb_w > margin * 2U) ? (g_fb_w - margin * 2U) : g_fb_w;
    i32 div_half = (i32)(div_w >> 1);
    for (u32 i = 0U; i < div_w && i < 2048U; i++) {
        i32 d = (i32)i - div_half;
        if (d < 0) d = -d;
        u32 a = (div_half > 0) ? wpo_udiv_small((u32)(div_half - d) * 200U, (u32)div_half) : 160U;
        fb_row_set(i, wpo_blend_rgb(0xFF070A11U, 0xFF304462U, a));
    }
    fb_blit_row(margin, div_y, div_w);
    fb_blit_row(margin, div_y + 1U, div_w);

    fb_flush_dcache(0U, g_fb_h);
    g_log_y = div_y + 26U;
    g_ui_header_drawn = 1;
}

static void ui_draw_builtin_logo(u32 bg, u32 accent)
{
    if (!g_fb) return;
    fb_rect(0, 0, g_fb_w, g_fb_h, bg);
    /* Crisp centered 2x2 Windows Phone Metro tile emblem + WPO wordmark */
    u32 tile = (g_fb_w >= 900U) ? 120U : ((g_fb_w >= 640U) ? 84U : 56U);
    u32 gap  = tile / 8U;
    u32 tot  = tile * 2U + gap;
    u32 ox   = (g_fb_w > tot) ? ((g_fb_w - tot) / 2U) : 0U;
    u32 oy   = (g_fb_h > tot + 120U) ? ((g_fb_h - tot) / 2U - 40U) : 40U;

    fb_rect(ox,              oy,              tile, tile, accent);
    fb_rect(ox + tile + gap, oy,              tile, tile, accent);
    fb_rect(ox,              oy + tile + gap, tile, tile, accent);
    fb_rect(ox + tile + gap, oy + tile + gap, tile, tile, 0xFFFFFFFFU);

    u32 tscale = (g_fb_w >= 900U) ? 3U : 2U;
    const char *label = "WINDOWS PHONE ONLINE";
    u32 lw = 20U * 6U * tscale;
    u32 lx = (g_fb_w > lw) ? ((g_fb_w - lw) / 2U) : 16U;
    fb_text(lx, oy + tot + 48U, label, tscale, 0xFFD8E4F0U);
    fb_flush_dcache(0U, g_fb_h);
}

static i32 ui_draw_bmp_logo(EFI_BOOT_SERVICES *bs, const u8 *bmp, u32 len, u32 bg)
{
    if (!g_fb || !bmp || len < 54U || bmp[0] != 'B' || bmp[1] != 'M')
        return -1;
    u32 px_off = (u32)bmp[10] | ((u32)bmp[11] << 8) | ((u32)bmp[12] << 16) | ((u32)bmp[13] << 24);
    u32 hdr_sz = (u32)bmp[14] | ((u32)bmp[15] << 8) | ((u32)bmp[16] << 16) | ((u32)bmp[17] << 24);
    i32 bw = (i32)((u32)bmp[18] | ((u32)bmp[19] << 8) | ((u32)bmp[20] << 16) | ((u32)bmp[21] << 24));
    i32 bh = (i32)((u32)bmp[22] | ((u32)bmp[23] << 8) | ((u32)bmp[24] << 16) | ((u32)bmp[25] << 24));
    u32 bpp = (u32)bmp[28] | ((u32)bmp[29] << 8);
    u32 comp = (u32)bmp[30] | ((u32)bmp[31] << 8) | ((u32)bmp[32] << 16) | ((u32)bmp[33] << 24);
    if (bw <= 0 || bh == 0 || px_off >= len)
        return -2;

    i32 top_down = (bh < 0);
    u32 w = (u32)bw;
    u32 h = (u32)(top_down ? -bh : bh);
    u32 ox = (g_fb_w > w) ? ((g_fb_w - w) / 2U) : 0U;
    u32 oy = (g_fb_h > h) ? ((g_fb_h - h) / 2U) : 0U;
    u32 draw_w = (w < g_fb_w) ? w : g_fb_w;
    u32 draw_h = (h < g_fb_h) ? h : g_fb_h;

    /* Allocate a single contiguous staging buffer so DisplayDxe commits the entire logo
     * in ONE atomic g_gop->Blt(EfiBltBufferToVideo) call — eliminating BOTH per-row Blt
     * storms AND partial CPU D-cache line streaks across the center of the boot screen! */
    EFI_PHYSICAL_ADDRESS blt_addr = 0ULL;
    u32 blt_pages = 0U;
    u32 *target_base = (u32 *)0;
    u32 target_stride = 0U;
    i32 use_single_blt = 0;

    if (bs && g_gop && g_gop->Blt && draw_w > 0U && draw_h > 0U && draw_w <= 2048U && draw_h <= 2048U) {
        u32 bytes = draw_w * draw_h * 4U;
        blt_pages = (bytes + 4095U) >> 12;
        if (!EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, blt_pages, &blt_addr))) {
            target_base = (u32 *)(UINTN)blt_addr;
            target_stride = draw_w;
            u32 bg_px = 0xFF000000U | (bg & 0x00FFFFFFU);
            u32 total_px = draw_w * draw_h;
            for (u32 i = 0U; i < total_px; i++)
                target_base[i] = bg_px;
            use_single_blt = 1;
        }
    }

    if (!use_single_blt) {
        target_base = g_fb + oy * g_fb_stride + ox;
        target_stride = g_fb_stride;
    }

    i32 rc = 0;
    if (bpp == 8U && (comp == 0U || comp == 1U)) {
        u32 pal_off = 14U + hdr_sz;
        if (pal_off + 256U * 4U > len) {
            rc = -3;
        } else {
            const u8 *pal = bmp + pal_off;
            fb_rect(0, 0, g_fb_w, g_fb_h, bg);

            if (comp == 0U) {
                u32 row_stride = (w + 3U) & ~3U;
                if (px_off + row_stride * h > len) {
                    rc = -4;
                } else {
                    for (u32 dy = 0; dy < draw_h; dy++) {
                        u32 sy = top_down ? dy : (h - 1U - dy);
                        const u8 *src = bmp + px_off + sy * row_stride;
                        u32 *dst = target_base + dy * target_stride;
                        for (u32 dx = 0; dx < draw_w; dx++) {
                            u32 ci = (u32)src[dx] * 4U;
                            dst[dx] = 0xFF000000U | ((u32)pal[ci + 2U] << 16) | ((u32)pal[ci + 1U] << 8) | (u32)pal[ci + 0U];
                        }
                    }
                }
            } else {
                /* Standard Windows BI_RLE8 compressed 8-bit palette BMP */
                u32 pos = px_off;
                u32 x = 0U, y = 0U;
                while (pos + 2U <= len && y < h) {
                    u8 cnt = bmp[pos++];
                    u8 val = bmp[pos++];
                    if (cnt > 0U) {
                        u32 ci = (u32)val * 4U;
                        u32 px = 0xFF000000U | ((u32)pal[ci + 2U] << 16) | ((u32)pal[ci + 1U] << 8) | (u32)pal[ci + 0U];
                        u32 dy = top_down ? y : (h - 1U - y);
                        u32 *dst = (dy < draw_h) ? (target_base + dy * target_stride) : (u32 *)0;
                        for (u32 k = 0; k < cnt && x < w; k++, x++) {
                            if (dst && x < draw_w)
                                dst[x] = px;
                        }
                    } else if (val == 0U) {
                        x = 0U;
                        y++;
                    } else if (val == 1U) {
                        break;
                    } else if (val == 2U) {
                        if (pos + 2U > len) break;
                        x += bmp[pos++];
                        y += bmp[pos++];
                    } else {
                        u32 dy = top_down ? y : (h - 1U - y);
                        u32 *dst = (dy < draw_h) ? (target_base + dy * target_stride) : (u32 *)0;
                        for (u32 k = 0; k < val && pos < len; k++) {
                            u8 idx = bmp[pos++];
                            if (dst && x < draw_w) {
                                u32 ci = (u32)idx * 4U;
                                dst[x] = 0xFF000000U | ((u32)pal[ci + 2U] << 16) | ((u32)pal[ci + 1U] << 8) | (u32)pal[ci + 0U];
                            }
                            if (x < w) x++;
                        }
                        if (val & 1U) pos++; /* RLE8 absolute mode 2-byte alignment pad */
                    }
                }
            }
        }
    } else if (comp == 0U && (bpp == 24U || bpp == 32U)) {
        u32 bpp_bytes = bpp / 8U;
        u32 row_stride = (w * bpp_bytes + 3U) & ~3U;
        if (px_off + row_stride * h > len) {
            rc = -3;
        } else {
            fb_rect(0, 0, g_fb_w, g_fb_h, bg);
            for (u32 dy = 0; dy < draw_h; dy++) {
                u32 sy = top_down ? dy : (h - 1U - dy);
                const u8 *src = bmp + px_off + sy * row_stride;
                u32 *dst = target_base + dy * target_stride;
                for (u32 dx = 0; dx < draw_w; dx++) {
                    u8 b = src[dx * bpp_bytes + 0U];
                    u8 g = src[dx * bpp_bytes + 1U];
                    u8 r = src[dx * bpp_bytes + 2U];
                    dst[dx] = 0xFF000000U | ((u32)r << 16) | ((u32)g << 8) | (u32)b;
                }
            }
        }
    } else {
        rc = -2;
    }

    if (use_single_blt) {
        if (rc == 0) {
            g_gop->Blt(g_gop, (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)target_base,
                       EfiBltBufferToVideo, 0, 0, ox, oy, draw_w, draw_h, 0);
        }
        if (bs->FreePages)
            bs->FreePages(blt_addr, blt_pages);
    }

    return rc;
}

static void ui_init_gop(EFI_BOOT_SERVICES *bs, const wpo_board_profile *board)
{
    g_board_label = board->board_name;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = (EFI_GRAPHICS_OUTPUT_PROTOCOL *)0;
    EFI_GUID guid = gEfiGraphicsOutputProtocolGuid;
    if (EFI_ERROR(bs->LocateProtocol(&guid, (void *)0, (void **)&gop)) || !gop || !gop->Mode || !gop->Mode->Info)
        return;

    g_gop       = gop;
    g_fb        = (u32 *)(UINTN)gop->Mode->FrameBufferBase;
    g_fb_w      = gop->Mode->Info->HorizontalResolution;
    g_fb_h      = gop->Mode->Info->VerticalResolution;
    g_fb_stride = gop->Mode->Info->PixelsPerScanLine;
    g_ui_scale  = (g_fb_w >= 900U) ? 2U : 1U;
}

static void ui_apply_scale(u32 requested_scale)
{
    u32 margin = (g_fb_w >= 720U) ? 32U : 16U;
    u32 sc = requested_scale ? requested_scale : ((g_fb_w >= 900U) ? 2U : 1U);
    if (sc < 1U) sc = 1U;
    if (sc > 4U) sc = 4U;
    /* Guarantee at least 36 columns fit horizontally on any screen */
    while (sc > 1U && g_fb_w > margin * 2U && wpo_udiv_small(g_fb_w - margin * 2U, 6U * sc) < 36U)
        sc--;
    g_ui_scale = sc;
}

static void ui_force_verbose(void)
{
    g_quiet_mode = 0;
    if (!g_ui_header_drawn)
        ui_draw_verbose_header();
}

static void ui_log_color(const char *msg, u32 argb)
{
    if (!g_fb || !msg || g_quiet_mode) return;
    if (!g_ui_header_drawn)
        ui_draw_verbose_header();

    u32 margin = (g_fb_w >= 720U) ? 32U : 16U;
    u32 char_w = 6U * g_ui_scale;
    u32 step   = g_ui_scale * 11U;
    u32 avail_w = (g_fb_w > margin * 2U) ? (g_fb_w - margin * 2U) : g_fb_w;
    u32 max_cols = wpo_udiv_small(avail_w, char_w);
    if (max_cols < 8U) max_cols = 8U;

    const char *p = msg;
    while (*p) {
        if (g_log_y + step >= g_fb_h) {
            ui_draw_verbose_header();
        }
        /* Word-wrap within max_cols so text NEVER falls off screen */
        u32 n = 0, last_sp = 0;
        while (p[n] && p[n] != '\n' && n < max_cols) {
            if (p[n] == ' ') last_sp = n;
            n++;
        }
        u32 take = n;
        if (p[n] && p[n] != '\n' && last_sp > 0U)
            take = last_sp;
        if (take == 0U && p[0]) take = 1U;

        u32 cx = margin;
        for (u32 i = 0; i < take; i++) {
            fb_char(cx, g_log_y, p[i], g_ui_scale, argb);
            cx += char_w;
        }
        fb_flush_dcache(g_log_y, step);
        g_log_y += step;
        p += take;
        if (*p == ' ' || *p == '\n') p++;
    }
}

static void ui_log(const char *msg)
{
    ui_log_color(msg, 0xFFE6EDF3U);
}

static void ui_err(const char *msg)
{
    ui_force_verbose();
    ui_log_color(msg, 0xFFFF6B6BU);
}

static void ui_log_hex(const char *prefix, u32 val)
{
    char buf[96];
    static const char hex[] = "0123456789ABCDEF";
    u32 i = 0;
    while (prefix[i] && i < 70U) { buf[i] = prefix[i]; i++; }
    buf[i++] = '0'; buf[i++] = 'X';
    for (i32 s = 28; s >= 0; s -= 4)
        buf[i++] = hex[(val >> s) & 0xFU];
    buf[i] = 0;
    ui_log(buf);
}

/* Dynamically discover usable RAM base & size from UEFI GetMemoryMap() when board profile leaves 0 */
static void wpo_detect_ram_bounds(EFI_BOOT_SERVICES *bs, const wpo_board_profile *board, u32 *out_base, u32 *out_size)
{
    if (board->ram_size_override != 0U) {
        *out_base = board->ram_base_override;
        *out_size = board->ram_size_override;
        return;
    }

    static u8 mm[32768] __attribute__((aligned(64)));
    UINTN sz = sizeof(mm), key = 0, dsz = 0;
    u32 ver = 0;
    u64 lo = 0xFFFFFFFFULL, hi = 0ULL;

    if (!EFI_ERROR(bs->GetMemoryMap(&sz, (EFI_MEMORY_DESCRIPTOR *)mm, &key, &dsz, &ver)) && dsz >= sizeof(EFI_MEMORY_DESCRIPTOR)) {
        for (UINTN off = 0; off + dsz <= sz; off += dsz) {
            const EFI_MEMORY_DESCRIPTOR *d = (const EFI_MEMORY_DESCRIPTOR *)(mm + off);
            if (d->Type == EfiConventionalMemory || d->Type == EfiLoaderCode ||
                d->Type == EfiLoaderData || d->Type == EfiBootServicesCode || d->Type == EfiBootServicesData) {
                u64 s = d->PhysicalStart;
                u64 e = s + (d->NumberOfPages << 12);
                if (s >= 0x08000000ULL && e <= 0xFFFFFFFFULL) {
                    if (s < lo) lo = s;
                    if (e > hi) hi = e;
                }
            }
        }
    }

    if (hi > lo) {
        u32 base = (u32)(lo & 0xF0000000ULL);
        u32 size = (u32)((hi - base + 0x0FFFFFFFULL) & 0xF0000000ULL);
        *out_base = base;
        *out_size = size;
    } else {
        *out_base = 0x10000000U;
        *out_size = 0x20000000U;
    }
}

__attribute__((target("arm"), naked, noinline))
static void wpo_arm_deinit_and_jump(
    __attribute__((unused)) u32 zimage_addr,
    __attribute__((unused)) u32 dtb_addr)
{
    __asm__ volatile(
        "mov r10, r0\n"
        "mov r11, r1\n"
        "cpsid if\n"
        "dsb sy\n"
        "isb sy\n"
        "mrc p15, 0, r0, c1, c0, 0\n"
        "bic r0, r0, #0x800\n"
        "mcr p15, 0, r0, c1, c0, 0\n"
        "dsb sy\n"
        "isb sy\n"
        "mrc p15, 1, r6, c0, c0, 1\n"
        "ands r3, r6, #0x07000000\n"
        "mov r3, r3, lsr #23\n"
        "beq 5f\n"
        "mov r8, #0\n"
        "1:\n"
        "add r2, r8, r8, lsr #1\n"
        "mov r1, r6, lsr r2\n"
        "and r1, r1, #7\n"
        "cmp r1, #2\n"
        "blt 4f\n"
        "mcr p15, 2, r8, c0, c0, 0\n"
        "isb sy\n"
        "mrc p15, 1, r1, c0, c0, 0\n"
        "and r2, r1, #7\n"
        "add r2, r2, #4\n"
        "movw r4, #0x3ff\n"
        "ands r4, r4, r1, lsr #3\n"
        "clz r5, r4\n"
        "movw r7, #0x7fff\n"
        "ands r7, r7, r1, lsr #13\n"
        "2:\n"
        "mov r9, r4\n"
        "3:\n"
        "orr r0, r8, r9, lsl r5\n"
        "orr r0, r0, r7, lsl r2\n"
        "mcr p15, 0, r0, c7, c14, 2\n"
        "subs r9, r9, #1\n"
        "bge 3b\n"
        "subs r7, r7, #1\n"
        "bge 2b\n"
        "4:\n"
        "add r8, r8, #2\n"
        "cmp r3, r8\n"
        "bgt 1b\n"
        "5:\n"
        "dsb sy\n"
        "mov r0, #0\n"
        "mcr p15, 0, r0, c7, c5, 0\n"
        "dsb sy\n"
        "isb sy\n"
        "mrc p15, 0, r0, c1, c0, 0\n"
        "bic r0, r0, #0x0005\n"
        "bic r0, r0, #0x3800\n"
        "bic r0, r0, #0x40000000\n"
        "mcr p15, 0, r0, c1, c0, 0\n"
        "dsb sy\n"
        "isb sy\n"
        "mov r0, #0\n"
        "mcr p15, 0, r0, c8, c7, 0\n"
        "mcr p15, 0, r0, c7, c5, 6\n"
        "dsb sy\n"
        "isb sy\n"
        "mrs r3, cpsr\n"
        "and r3, r3, #0x1f\n"
        "cmp r3, #0x1a\n"
        "beq 6f\n"
        "cps #0x13\n"
        "6:\n"
        "mov r0, #0\n"
        "mvn r1, #0\n"
        "mov r2, r11\n"
        "bx r10\n"
    );
}

static i32 wpo_alloc_in_window(
    EFI_BOOT_SERVICES *bs,
    u32 preferred,
    u32 win_min,
    u32 win_max,
    u32 pages,
    EFI_PHYSICAL_ADDRESS *out_addr)
{
    u32 bytes = pages << 12;
    if (preferred >= win_min && preferred + bytes <= win_max) {
        EFI_PHYSICAL_ADDRESS a = preferred;
        if (!EFI_ERROR(bs->AllocatePages(AllocateAddress, EfiLoaderData, pages, &a))) {
            *out_addr = a;
            return 0;
        }
    }
    for (u32 cand = win_min; cand + bytes <= win_max; cand += 0x00100000U) {
        EFI_PHYSICAL_ADDRESS a = cand;
        if (!EFI_ERROR(bs->AllocatePages(AllocateAddress, EfiLoaderData, pages, &a))) {
            *out_addr = a;
            return 0;
        }
    }
    EFI_PHYSICAL_ADDRESS lim = win_max;
    if (!EFI_ERROR(bs->AllocatePages(AllocateMaxAddress, EfiLoaderData, pages, &lim)) && lim >= win_min) {
        *out_addr = lim;
        return 0;
    }
    return -1;
}

/*
 * On Qualcomm MSM8974 command-mode panels (Lumia 1520 Sharp 1080p), pause MDP5
 * PP0_AUTOREFRESH cleanly AFTER ExitBootServices() succeeds (never before, so
 * Qualcomm DisplayDxe's ExitBootServices callback cannot stall waiting on
 * PINGPONG_0_DONE!). The panel keeps holding the crisp WPO logo in its own
 * internal GRAM at 60 Hz with ZERO DSI traffic across cache clean, MMU-off,
 * zImage decompression, and early Linux bringup (eliminating top/center DSI0
 * FIFO underflow lines!). wpo-init resumes PP0_AUTOREFRESH cleanly at (0,0)
 * once storage & remoteproc DMA finish.
 */
static void wpo_mdss_pause_post_ebs(void)
{
#if defined(WPO_BOARD_RM940)
    volatile u32 *mdp  = (volatile u32 *)0xFD900000U;
    volatile u32 *pp0  = (volatile u32 *)0xFD912000U;
    volatile u32 *dsi0 = (volatile u32 *)0xFD922000U;
    u32 ver  = mdp[0x000U / 4U];
    u32 ctrl = dsi0[0x804U / 4U];
    if (ver == 0x10020000U && (ctrl & 0x1F5U) == 0x1F5U) {
        pp0[0xD30U / 4U] = 0x00000000U;
        __asm__ volatile("dsb sy" ::: "memory");
        /* Bounded post-EBS spin (~25 ms max at CPU clock, zero UEFI calls) until DSI0 idle */
        for (u32 w = 0U; w < 2000000U; w++) {
            if ((dsi0[0x808U / 4U] & 0x5U) == 0U)
                break;
            __asm__ volatile("nop");
        }
    }
#endif
}

static i32 wpo_boot_linux_from_ram(
    EFI_HANDLE img_handle, EFI_SYSTEM_TABLE *st,
    const wpo_board_profile *board,
    const u8 *zimage_src, u32 zimage_len,
    const u8 *dtb_src, u32 dtb_len,
    const u8 *initrd_src, u32 initrd_len,
    const char *cmdline)
{
    EFI_BOOT_SERVICES *bs = st->BootServices;

    u32 ram_base = 0U, ram_size = 0U;
    wpo_detect_ram_bounds(bs, board, &ram_base, &ram_size);

    u32 z_pref = board->zimage_load_addr ? board->zimage_load_addr : (ram_base + 0x04000000U);
    u32 d_pref = board->dtb_load_addr    ? board->dtb_load_addr    : (ram_base + 0x06000000U);
    u32 i_pref = board->initrd_load_addr ? board->initrd_load_addr : (ram_base + 0x07000000U);

    u32 z_pages = (zimage_len + 4095U) >> 12;
    u32 d_pages = (dtb_len + 65536U + 4095U) >> 12;
    u32 i_pages = (initrd_len + 4095U) >> 12;

    /* zImage MUST stay in [ram_base + 32 MiB .. ram_base + 120 MiB] for ARM32 AUTO_ZRELADDR */
    EFI_PHYSICAL_ADDRESS z_addr = 0ULL, d_addr = 0ULL, i_addr = 0ULL;
    u32 low_end = ram_base + (ram_size < 0x20000000U ? ram_size : 0x20000000U);
    if (wpo_alloc_in_window(bs, z_pref, ram_base + 0x02000000U, ram_base + 0x07800000U, z_pages, &z_addr) != 0) {
        ui_log("ERR: Failed to allocate AUTO_ZRELADDR RAM for zImage");
        return -1;
    }
    if (wpo_alloc_in_window(bs, d_pref, ram_base + 0x02000000U, low_end, d_pages, &d_addr) != 0) {
        ui_log("ERR: Failed to allocate RAM for DTB");
        return -2;
    }
    if (initrd_len > 0U) {
        if (wpo_alloc_in_window(bs, i_pref, ram_base + 0x02000000U, low_end, i_pages, &i_addr) != 0) {
            ui_log("ERR: Failed to allocate RAM for initramfs");
            return -3;
        }
        wpo_memcpy((u8 *)(UINTN)i_addr, initrd_src, initrd_len);
    }

    wpo_memcpy((u8 *)(UINTN)z_addr, zimage_src, zimage_len);

    u32 patched_dtb_len = 0;
    if (wpo_fdt_patch(
            dtb_src, dtb_len,
            (u8 *)(UINTN)d_addr, d_pages << 12,
            ram_base, ram_size,
            cmdline,
            initrd_len > 0U ? (u32)i_addr : 0U,
            initrd_len > 0U ? (u32)(i_addr + initrd_len) : 0U,
            &patched_dtb_len) != 0)
    {
        ui_log("ERR: FDT patch failed");
        return -4;
    }

    ui_log_hex("BOOT: RAM Base = ", ram_base);
    ui_log_hex("BOOT: RAM Size = ", ram_size);
    ui_log_hex("BOOT: zImage @ ", (u32)z_addr);
    ui_log_hex("BOOT: DTB    @ ", (u32)d_addr);
    ui_log_hex("BOOT: Initrd @ ", (u32)i_addr);
    ui_log("BOOT: Exiting UEFI Boot Services...");

    if (bs->SetWatchdogTimer)
        bs->SetWatchdogTimer(0, 0, 0, (u16 *)0);

    /* Give command-mode panel GRAM one full 60 Hz frame (~25 ms) to latch the WPO logo cleanly */
    if (bs->Stall)
        bs->Stall(25000U);

    static u8 mmap_buf[32768] __attribute__((aligned(64)));
    for (u32 attempt = 0; attempt < 5U; attempt++) {
        UINTN mmap_sz = sizeof(mmap_buf);
        UINTN map_key = 0;
        UINTN desc_sz = 0;
        u32   desc_ver = 0;
        if (EFI_ERROR(bs->GetMemoryMap(&mmap_sz, (EFI_MEMORY_DESCRIPTOR *)mmap_buf, &map_key, &desc_sz, &desc_ver)))
            continue;
        if (!EFI_ERROR(bs->ExitBootServices(img_handle, map_key))) {
            wpo_mdss_pause_post_ebs();
            wpo_arm_deinit_and_jump((u32)z_addr, (u32)d_addr);
        }
    }

    ui_log("ERR: ExitBootServices failed!");
    return -5;
}

static void parse_extlinux(
    const char *txt,
    char *kpath, u32 kcap,
    char *dpath, u32 dcap,
    char *ipath, u32 icap,
    char *cmdline, u32 ccap)
{
    kpath[0] = 0; dpath[0] = 0; ipath[0] = 0; cmdline[0] = 0;
    const char *p = txt;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        const char *line = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        u32 len = (u32)(p - line);
        if (len == 0U || line[0] == '#') continue;

        char key[24];
        u32 kl = 0, i = 0;
        while (i < len && line[i] != ' ' && line[i] != '\t' && kl + 1U < sizeof(key)) {
            char ch = line[i++];
            if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
            key[kl++] = ch;
        }
        key[kl] = 0;
        while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
        const char *val = line + i;
        u32 vlen = len - i;
        while (vlen > 0U && (val[vlen - 1U] == ' ' || val[vlen - 1U] == '\t')) vlen--;

        char *dst = (char *)0;
        u32 cap = 0;
        if (wpo_streq(key, "linux") || wpo_streq(key, "kernel")) { dst = kpath; cap = kcap; }
        else if (wpo_streq(key, "fdt")) { dst = dpath; cap = dcap; }
        else if (wpo_streq(key, "initrd")) { dst = ipath; cap = icap; }
        else if (wpo_streq(key, "append")) { dst = cmdline; cap = ccap; }

        if (dst && cap > 1U) {
            u32 take = vlen < cap - 1U ? vlen : cap - 1U;
            wpo_memcpy(dst, val, take);
            dst[take] = 0;
        }
    }
}

static u32 parse_hex_rgb(const char *s, u32 fallback)
{
    if (!s) return fallback;
    if (*s == '#') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    u32 val = 0;
    u32 digits = 0;
    while (*s && digits < 6U) {
        char c = *s++;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        val = (val << 4) | d;
        digits++;
    }
    return (digits == 6U) ? (0xFF000000U | val) : fallback;
}

static u32 parse_dec_u32(const char *s, u32 fallback)
{
    if (!s || *s < '0' || *s > '9') return fallback;
    u32 v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10U + (u32)(*s - '0');
        s++;
    }
    return v;
}

static void parse_wpo_boot_cfg(const char *txt, wpo_boot_cfg *cfg)
{
    const char *p = txt;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        const char *line = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        u32 len = (u32)(p - line);
        if (len == 0U || line[0] == '#' || line[0] == ';') continue;

        u32 eq = 0;
        while (eq < len && line[eq] != '=') eq++;
        if (eq == 0U || eq >= len) continue;

        char key[24], val[128];
        u32 kl = 0;
        for (u32 i = 0; i < eq && kl + 1U < sizeof(key); i++) {
            char ch = line[i];
            if (ch == ' ' || ch == '\t') continue;
            if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
            key[kl++] = ch;
        }
        key[kl] = 0;

        u32 vi = eq + 1U;
        while (vi < len && (line[vi] == ' ' || line[vi] == '\t')) vi++;
        u32 vend = len;
        while (vend > vi && (line[vend - 1U] == ' ' || line[vend - 1U] == '\t')) vend--;
        u32 vl = (vend - vi) < (sizeof(val) - 1U) ? (vend - vi) : (sizeof(val) - 1U);
        wpo_memcpy(val, line + vi, vl);
        val[vl] = 0;

        if (wpo_streq(key, "mode")) {
            char m0 = val[0];
            if (m0 >= 'A' && m0 <= 'Z') m0 = (char)(m0 + 32);
            if (m0 == 'f' || m0 == 'q') cfg->mode = 1;       /* fast / quiet */
            else if (m0 == 'u') cfg->mode = 2;               /* usb */
            else cfg->mode = 0;                              /* verbose / normal */
        } else if (wpo_streq(key, "logo")) {
            u32 take = vl < sizeof(cfg->logo_path) - 1U ? vl : sizeof(cfg->logo_path) - 1U;
            wpo_memcpy(cfg->logo_path, val, take);
            cfg->logo_path[take] = 0;
        } else if (wpo_streq(key, "bg_color")) {
            cfg->bg_color = parse_hex_rgb(val, cfg->bg_color);
        } else if (wpo_streq(key, "accent_color")) {
            cfg->accent_color = parse_hex_rgb(val, cfg->accent_color);
        } else if (wpo_streq(key, "text_scale")) {
            cfg->text_scale = parse_dec_u32(val, 0U);
        } else if (wpo_streq(key, "usb_wait_ms")) {
            u32 ms = parse_dec_u32(val, cfg->usb_wait_ms);
            cfg->usb_wait_ms = ms > 5000U ? 5000U : ms;
        }
    }
}

static EFI_STATUS wpo_boot_main(EFI_HANDLE img_handle, EFI_SYSTEM_TABLE *st)
{
    EFI_BOOT_SERVICES *bs = st->BootServices;
    wpo_board_profile board;
    wpo_get_board_profile(&board);

    ui_init_gop(bs, &board);

    /* Default configuration: normal/verbose boot unless /wpo-boot.cfg sets mode=fast|quiet */
    wpo_boot_cfg bcfg;
    bcfg.mode = 0;
    wpo_memcpy(bcfg.logo_path, "/bootlogo.bmp", 14U);
    bcfg.bg_color = 0xFF000000U;
    bcfg.accent_color = 0xFF00ABA9U;
    bcfg.text_scale = 0U;
    bcfg.usb_wait_ms = 1000U;

    static wpo_disk_info disk;
    if (wpo_disk_discover(bs, &disk) != 0) {
        ui_apply_scale(0U);
        ui_err("WARN: No GPT eMMC disk found via BlockIo; entering WPO-USB...");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_NOT_FOUND;
    }

    const wpo_gpt_part *os_part = wpo_find_part(&disk, board.write_allowlist);
    wpo_ext2_fs fs;
    i32 have_fs = (os_part && wpo_ext2_mount(&disk, os_part, &fs) == 0) ? 1 : 0;

    if (have_fs) {
        static char bcfg_txt[2048];
        u32 bcfg_len = 0;
        if (wpo_ext2_read_file(&fs, "/wpo-boot.cfg", (u8 *)bcfg_txt, sizeof(bcfg_txt) - 1U, &bcfg_len) == 0) {
            bcfg_txt[bcfg_len] = 0;
            parse_wpo_boot_cfg(bcfg_txt, &bcfg);
        }
    }

    g_bg_color = bcfg.bg_color;
    g_accent_color = bcfg.accent_color;
    ui_apply_scale(bcfg.text_scale);

    /* Poll Volume Down (WPO-USB) or Volume Up (force verbose diagnostic override) */
    i32 enter_usb = (bcfg.mode == 2) ? 1 : 0;
    i32 force_verbose = 0;

    if (bcfg.mode == 1) {
        /* Fast / Quiet Production Boot: render custom /bootlogo.bmp or built-in WPO logo */
        g_quiet_mode = 1;
        i32 logo_drawn = 0;
        if (have_fs && bcfg.logo_path[0]) {
            u32 lsz = 0;
            if (wpo_ext2_file_size(&fs, bcfg.logo_path, &lsz) == 0 && lsz >= 54U && lsz <= 4U * 1024U * 1024U) {
                EFI_PHYSICAL_ADDRESS lbuf = 0ULL;
                u32 lpages = (lsz + 4095U) >> 12;
                if (!EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, lpages, &lbuf))) {
                    u32 got = 0;
                    if (wpo_ext2_read_file(&fs, bcfg.logo_path, (u8 *)(UINTN)lbuf, lsz, &got) == 0 &&
                        ui_draw_bmp_logo(bs, (const u8 *)(UINTN)lbuf, got, bcfg.bg_color) == 0) {
                        logo_drawn = 1;
                    }
                    if (bs->FreePages)
                        bs->FreePages(lbuf, lpages);
                }
            }
        }
        if (!logo_drawn)
            ui_draw_builtin_logo(bcfg.bg_color, bcfg.accent_color);
    } else {
        g_quiet_mode = 0;
        ui_draw_verbose_header();
        ui_log("INIT: UEFI SystemTable verified (100% first-party WPO Core)");
        ui_log_hex("DISK: GPT partitions discovered: ", disk.part_count);
        ui_log("KEY: Hold Volume Down for WPO-USB Mode...");
    }

    u32 ticks = wpo_udiv_small(bcfg.usb_wait_ms, 50U);
    for (u32 t = 0; t < ticks && !enter_usb; t++) {
        if (st->ConIn && st->ConIn->ReadKeyStroke) {
            EFI_INPUT_KEY key = { 0, 0 };
            if (!EFI_ERROR(st->ConIn->ReadKeyStroke(st->ConIn, &key))) {
                if (key.ScanCode == board.usb_mode_scancode || key.UnicodeChar == 'u' || key.UnicodeChar == 'U') {
                    enter_usb = 1;
                    break;
                }
                if (key.ScanCode == 0x01U || key.UnicodeChar == 'v' || key.UnicodeChar == 'V') {
                    force_verbose = 1;
                    ui_force_verbose();
                    ui_log("MODE: Volume Up detected -> Verbose Boot Override");
                    break;
                }
            }
        }
        bs->Stall(50000U);
    }
    (void)force_verbose;

    if (enter_usb) {
        ui_draw_usb_flash_mode();
        ui_log("USB: Waiting for WPO-Boot host commands (INFO / FLASH / BOOT)...");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }

    if (!have_fs) {
        ui_err("INFO: No ext2 OS on allowlisted partition -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }

    static char cfg_txt[4096];
    u32 cfg_len = 0;
    if (wpo_ext2_read_file(&fs, "/extlinux/extlinux.conf", (u8 *)cfg_txt, sizeof(cfg_txt) - 1U, &cfg_len) != 0) {
        ui_err("INFO: /extlinux/extlinux.conf not found -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }
    cfg_txt[cfg_len] = 0;

    char kpath[128], dpath[128], ipath[128], cmdline[256];
    parse_extlinux(cfg_txt, kpath, sizeof(kpath), dpath, sizeof(dpath), ipath, sizeof(ipath), cmdline, sizeof(cmdline));
    if (!kpath[0] || !dpath[0]) {
        ui_err("ERR: extlinux.conf missing kernel/fdt -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }

    ui_log("LOAD: Reading kernel, DTB, and initramfs (read-only)...");

    u32 z_sz = 0, d_sz = 0, i_sz = 0;
    if (wpo_ext2_file_size(&fs, kpath, &z_sz) != 0 || z_sz == 0U ||
        wpo_ext2_file_size(&fs, dpath, &d_sz) != 0 || d_sz == 0U) {
        ui_err("ERR: Kernel or DTB missing on ext2 -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }
    if (ipath[0] && (wpo_ext2_file_size(&fs, ipath, &i_sz) != 0 || i_sz == 0U)) {
        ui_err("ERR: Initramfs missing on ext2 -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }

    EFI_PHYSICAL_ADDRESS tmp_z = 0ULL, tmp_d = 0ULL, tmp_i = 0ULL;
    if (EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, (z_sz + 4095U) >> 12, &tmp_z)) ||
        EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, (d_sz + 4095U) >> 12, &tmp_d)) ||
        (i_sz > 0U && EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, (i_sz + 4095U) >> 12, &tmp_i)))) {
        ui_err("ERR: OOM staging boot files -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }

    u32 z_len = 0, d_len = 0, i_len = 0;
    if (wpo_ext2_read_file(&fs, kpath, (u8 *)(UINTN)tmp_z, z_sz, &z_len) != 0 ||
        wpo_ext2_read_file(&fs, dpath, (u8 *)(UINTN)tmp_d, d_sz, &d_len) != 0) {
        ui_err("ERR: Failed reading kernel or DTB -> WPO-USB Mode");
        wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
        return EFI_SUCCESS;
    }

    ui_log_hex("LOAD: zImage bytes = ", z_len);
    ui_log_hex("LOAD: DTB    bytes = ", d_len);

    if (i_sz > 0U) {
        if (wpo_ext2_read_file(&fs, ipath, (u8 *)(UINTN)tmp_i, i_sz, &i_len) != 0) {
            ui_err("ERR: Failed reading initramfs -> WPO-USB Mode");
            wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
            return EFI_SUCCESS;
        }
        ui_log_hex("LOAD: Initrd bytes = ", i_len);
    }

    wpo_boot_linux_from_ram(
        img_handle, st, &board,
        (const u8 *)(UINTN)tmp_z, z_len,
        (const u8 *)(UINTN)tmp_d, d_len,
        (const u8 *)(UINTN)tmp_i, i_len,
        cmdline);

    ui_force_verbose();
    wpo_usb_server_run(img_handle, st, &board, &disk, g_fb_w, g_fb_h);
    return EFI_SUCCESS;
}

static void wpo_restore_firmware_context(const u8 *fw)
{
    u32 intr_en = *(const u32 *)(fw + 0x38U);
    u32 ttbr0   = *(const u32 *)(fw + 0x28U) | *(const u32 *)(fw + 0x2CU);
    u32 tpidr   = *(const u32 *)(fw + 0x20U);
    u32 sctlr   = *(const u32 *)(fw + 0x10U);
    u32 vbar    = *(const u32 *)(fw + 0x14U);
    u32 zero    = 0U;

    __asm__ volatile(
        "cpsid i\n"
        "mcr p15, 0, %0, c2, c0, 0\n"
        "isb sy\n"
        "mcr p15, 0, %4, c8, c7, 0\n"
        "mcr p15, 0, %4, c7, c5, 6\n"
        "dsb sy\n"
        "isb sy\n"
        "mcr p15, 0, %1, c13, c0, 4\n"
        "dsb sy\n"
        "mcr p15, 0, %2, c1, c0, 0\n"
        "mcr p15, 0, %4, c7, c5, 6\n"
        "dsb sy\n"
        "isb sy\n"
        "mcr p15, 0, %3, c12, c0, 0\n"
        "isb sy\n"
        :
        : "r"(ttbr0), "r"(tpidr), "r"(sctlr), "r"(vbar), "r"(zero)
        : "memory"
    );

    if (intr_en != 0U)
        __asm__ volatile("cpsie i" ::: "memory");
}

#ifndef WPO_WINDOWS_BOOT_APP
#define WPO_WINDOWS_BOOT_APP 1
#endif

__attribute__((section(".text.entry")))
EFI_STATUS _start(void *arg0, __attribute__((unused)) void *arg1)
{
    if (!arg0)
        return 0xC000000DU;

#if WPO_WINDOWS_BOOT_APP
    const u8 *params = (const u8 *)arg0;
    u32 fw_off = *(const u32 *)(params + 0x30U);
    const u8 *fw = params + fw_off;

    wpo_restore_firmware_context(fw);

    EFI_HANDLE        img_handle = *(EFI_HANDLE const *)(fw + 0x08U);
    EFI_SYSTEM_TABLE *sys_table  = *(EFI_SYSTEM_TABLE * const *)(fw + 0x0CU);
    if (!sys_table)
        return 0U;

    return wpo_boot_main(img_handle, sys_table);
#else
    if (!arg1)
        return 0xC000000DU;
    return wpo_boot_main((EFI_HANDLE)arg0, (EFI_SYSTEM_TABLE *)arg1);
#endif
}
