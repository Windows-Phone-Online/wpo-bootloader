/*
 * SPDX-License-Identifier: MIT
 * WPO First-Party Bootloader Core — Generic EFI_USBFN_IO_PROTOCOL USB Server
 *
 * Full USB 2.0 Chapter 9 + Microsoft OS 1.0 WCID (inbox WinUSB, zero drivers):
 *   VID 0x1209 / PID 0x5750
 *   DeviceInterfaceGUID = {7A5B9D1E-4C2F-4E8A-9B3C-1F6E8A2D4C5E}
 *
 * Key invariants verified on Qualcomm UsbfnDxe (WP 8 / 8.1 / 10 Mobile):
 *   1. All descriptor table pointers are bound at runtime (0 relocations) & NULL-terminated.
 *   2. EP1 IN and EP1 OUT are NEVER queued concurrently (strict half-duplex state machine).
 *   3. EP1 Bulk OUT transfer sizes are always rounded up to a 512-byte multiple.
 *   4. FLASH:<part>:<len> streams directly to eMMC in 64 KiB blocks (zero RAM limit — works
 *      even on 512 MB RAM devices like Lumia 520) under strict board->write_allowlist checks.
 */
#ifndef WPO_USB_USBFN_H
#define WPO_USB_USBFN_H

#include "wpo_disk_ext2.h"

static void ui_log(const char *msg);
static void ui_log_hex(const char *prefix, u32 val);
static i32  wpo_boot_linux_from_ram(
    EFI_HANDLE img_handle, EFI_SYSTEM_TABLE *st,
    const wpo_board_profile *board,
    const u8 *zimage, u32 zimage_len,
    const u8 *dtb, u32 dtb_len,
    const u8 *initrd, u32 initrd_len,
    const char *cmdline);

static EFI_USB_DEVICE_DESCRIPTOR g_usb_dev_desc = {
    18, 1, 0x0200, 0xFF, 0x42, 0x03, 64,
    0x1209, 0x5750, 0x0100, 1, 2, 3, 1
};

static EFI_USB_CONFIG_DESCRIPTOR g_usb_cfg_desc = {
    9, 2, 32, 1, 1, 0, 0xC0, 250
};

static EFI_USB_INTERFACE_DESCRIPTOR g_usb_if_desc = {
    9, 4, 0, 0, 2, 0xFF, 0x42, 0x03, 0
};

static EFI_USB_ENDPOINT_DESCRIPTOR g_usb_ep_out = {
    7, 5, 0x01, 0x02, 512, 0
};

static EFI_USB_ENDPOINT_DESCRIPTOR g_usb_ep_in = {
    7, 5, 0x81, 0x02, 512, 0
};

static const u8 g_usb_dev_qual_desc[10] = {
    10, 0x06, 0x00, 0x02, 0xFF, 0x42, 0x03, 64, 1, 0
};

#define WPO_MS_VENDOR_CODE 0x20U

static const u8 g_ms_os_str_desc[18] = {
    18, 0x03,
    'M',0,'S',0,'F',0,'T',0,'1',0,'0',0,'0',0,
    WPO_MS_VENDOR_CODE, 0x00
};

static const u8 g_ms_compat_id_desc[40] = {
    40,0,0,0, 0x00,0x01, 0x04,0x00, 1, 0,0,0,0,0,0,0,
    0, 1,
    'W','I','N','U','S','B',0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,
};

/* DeviceInterfaceGUID = "{7A5B9D1E-4C2F-4E8A-9B3C-1F6E8A2D4C5E}" (142 bytes) */
static const u8 g_ms_ext_prop_desc[142] = {
    142,0,0,0, 0x00,0x01, 0x05,0x00, 1,0,
    132,0,0,0, 1,0,0,0, 40,0,
    'D',0,'e',0,'v',0,'i',0,'c',0,'e',0,'I',0,'n',0,'t',0,'e',0,
    'r',0,'f',0,'a',0,'c',0,'e',0,'G',0,'U',0,'I',0,'D',0,0,0,
    78,0,0,0,
    '{',0,'7',0,'A',0,'5',0,'B',0,'9',0,'D',0,'1',0,'E',0,'-',0,
    '4',0,'C',0,'2',0,'F',0,'-',0,'4',0,'E',0,'8',0,'A',0,'-',0,
    '9',0,'B',0,'3',0,'C',0,'-',0,'1',0,'F',0,'6',0,'E',0,'8',0,
    'A',0,'2',0,'D',0,'4',0,'C',0,'5',0,'E',0,'}',0,0,0
};

static const u8 g_str_lang[4] = { 4, 3, 0x09, 0x04 };
static const char g_str_mfg[] = "Windows Phone Online";

static u32 wpo_build_usb_str(u8 *dst, const char *ascii)
{
    u32 n = wpo_strlen(ascii);
    if (n > 60U) n = 60U;
    dst[0] = (u8)(2U + n * 2U);
    dst[1] = 0x03U;
    for (u32 i = 0; i < n; i++) {
        dst[2U + i * 2U] = (u8)ascii[i];
        dst[3U + i * 2U] = 0U;
    }
    return 2U + n * 2U;
}

static u32 wpo_parse_u32(const char *s, const char **next)
{
    u32 v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10U + (u32)(*s - '0'); s++; }
    if (next) *next = s;
    return v;
}

static u64 wpo_parse_u64(const char *s, const char **next)
{
    u64 v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10ULL + (u64)(*s - '0'); s++; }
    if (next) *next = s;
    return v;
}

typedef enum {
    WPO_USB_IDLE = 0,
    WPO_USB_RX_BOOT = 1,
    WPO_USB_RX_FLASH = 2
} wpo_usb_state;

#define WPO_USB_XFER_CHUNK (65536U)

static EFI_STATUS wpo_usb_send_text(EFI_USBFN_IO_PROTOCOL *usbfn, u8 *tx_buf, const char *msg)
{
    UINTN len = wpo_strlen(msg);
    if (len > WPO_USB_XFER_CHUNK) len = WPO_USB_XFER_CHUNK;
    wpo_memcpy(tx_buf, msg, len);
    if (len > 0U && (len & 511U) == 0U && len < WPO_USB_XFER_CHUNK)
        tx_buf[len++] = '\n';
    return usbfn->Transfer(usbfn, 1, EfiUsbEndpointDirectionHostIn, &len, tx_buf);
}

static EFI_STATUS wpo_usb_arm_rx(EFI_USBFN_IO_PROTOCOL *usbfn, u8 *rx_buf, u32 size)
{
    UINTN sz = (size + 511U) & ~511U;
    if (sz == 0U) sz = 512U;
    if (sz > WPO_USB_XFER_CHUNK) sz = WPO_USB_XFER_CHUNK;
    return usbfn->Transfer(usbfn, 1, EfiUsbEndpointDirectionHostOut, &sz, rx_buf);
}

static i32 wpo_usb_handle_setup(
    EFI_USBFN_IO_PROTOCOL *usbfn,
    const wpo_board_profile *board,
    u8 *ep0_buf,
    const EFI_USB_DEVICE_REQUEST *req)
{
    u8 rtype = req->RequestType & 0x60U;

    if (rtype == 0x00U) {
        if (req->Request == 0x06U) { /* GET_DESCRIPTOR */
            u8 dtype = (u8)(req->Value >> 8);
            u8 didx  = (u8)(req->Value & 0xFFU);
            UINTN len = 0;

            if (dtype == 0x01U) {
                wpo_memcpy(ep0_buf, &g_usb_dev_desc, sizeof(g_usb_dev_desc));
                len = sizeof(g_usb_dev_desc);
            } else if (dtype == 0x02U) {
                wpo_memcpy(ep0_buf + 0,  &g_usb_cfg_desc, 9U);
                wpo_memcpy(ep0_buf + 9,  &g_usb_if_desc,  9U);
                wpo_memcpy(ep0_buf + 18, &g_usb_ep_out,   7U);
                wpo_memcpy(ep0_buf + 25, &g_usb_ep_in,    7U);
                len = 32U;
            } else if (dtype == 0x06U) {
                wpo_memcpy(ep0_buf, g_usb_dev_qual_desc, sizeof(g_usb_dev_qual_desc));
                len = sizeof(g_usb_dev_qual_desc);
            } else if (dtype == 0x03U) {
                if (didx == 0x00U)      { wpo_memcpy(ep0_buf, g_str_lang, 4U); len = 4U; }
                else if (didx == 0x01U) { len = wpo_build_usb_str(ep0_buf, g_str_mfg); }
                else if (didx == 0x02U) { len = wpo_build_usb_str(ep0_buf, board->product_usb_name); }
                else if (didx == 0x03U) { len = wpo_build_usb_str(ep0_buf, board->serial_usb_name); }
                else if (didx == 0xEEU) { wpo_memcpy(ep0_buf, g_ms_os_str_desc, sizeof(g_ms_os_str_desc)); len = sizeof(g_ms_os_str_desc); }
                else return -1;
            } else {
                return -1;
            }

            if (len > req->Length) len = req->Length;
            usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostIn, &len, ep0_buf);
            return 0;
        }
        if (req->Request == 0x00U) { /* GET_STATUS */
            ep0_buf[0] = 0x01U;
            ep0_buf[1] = 0x00U;
            UINTN len = req->Length < 2U ? req->Length : 2U;
            usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostIn, &len, ep0_buf);
            return 0;
        }
        if (req->Request == 0x08U) { /* GET_CONFIGURATION */
            ep0_buf[0] = 0x01U;
            UINTN len = req->Length < 1U ? req->Length : 1U;
            usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostIn, &len, ep0_buf);
            return 0;
        }
        if (req->Request == 0x09U || req->Request == 0x0BU) { /* SET_CONFIGURATION / SET_INTERFACE */
            UINTN z = 0;
            usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostIn, &z, ep0_buf);
            return 1;
        }
        if (req->Request == 0x01U || req->Request == 0x03U || req->Request == 0x05U) {
            UINTN z = 0;
            usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostIn, &z, ep0_buf);
            return 2;
        }
        return -1;
    }

    if (rtype == 0x40U && req->Request == WPO_MS_VENDOR_CODE) {
        UINTN len = 0;
        if (req->Index == 0x0004U) {
            len = sizeof(g_ms_compat_id_desc);
            wpo_memcpy(ep0_buf, g_ms_compat_id_desc, len);
        } else if (req->Index == 0x0005U) {
            len = sizeof(g_ms_ext_prop_desc);
            wpo_memcpy(ep0_buf, g_ms_ext_prop_desc, len);
        } else {
            return -1;
        }
        if (len > req->Length) len = req->Length;
        usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostIn, &len, ep0_buf);
        return 0;
    }

    return -1;
}

static i32 wpo_flash_flush_buf(
    const wpo_disk_info *disk,
    const wpo_gpt_part *pt,
    u64 *lba_cur,
    u8 *fbuf,
    u32 *fused)
{
    u32 n = *fused;
    if (n == 0U) return 0;
    if ((n & 511U) != 0U) return -1;
    u64 secs = (u64)(n >> 9);
    if (*lba_cur < pt->first_lba || (*lba_cur + secs - 1ULL) > pt->last_lba)
        return -2;
    if (EFI_ERROR(disk->bio->WriteBlocks(disk->bio, disk->media_id, *lba_cur, n, fbuf)))
        return -3;
    *lba_cur += secs;
    *fused = 0U;
    return 0;
}

static void wpo_usb_server_run(
    EFI_HANDLE img_handle,
    EFI_SYSTEM_TABLE *st,
    const wpo_board_profile *board,
    const wpo_disk_info *disk,
    u32 gop_w, u32 gop_h)
{
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_USBFN_IO_PROTOCOL *usbfn = (EFI_USBFN_IO_PROTOCOL *)0;
    EFI_GUID guid = gEfiUsbFnIoProtocolGuid;

    if (EFI_ERROR(bs->LocateProtocol(&guid, (void *)0, (void **)&usbfn)) || !usbfn) {
        ui_log("USB: EFI_USBFN_IO_PROTOCOL not available on this firmware.");
        return;
    }

    ui_log("USB: Found EFI_USBFN_IO_PROTOCOL");
    ui_log_hex("USB: Revision = ", usbfn->Revision);

    /* Build NULL-terminated descriptor pointer tree at runtime (0 relocations) */
    EFI_USB_ENDPOINT_DESCRIPTOR *ep_table[3];
    ep_table[0] = &g_usb_ep_out;
    ep_table[1] = &g_usb_ep_in;
    ep_table[2] = (EFI_USB_ENDPOINT_DESCRIPTOR *)0;

    EFI_USB_INTERFACE_INFO if_info;
    if_info.InterfaceDescriptor     = &g_usb_if_desc;
    if_info.EndpointDescriptorTable = ep_table;

    EFI_USB_INTERFACE_INFO *if_table[2];
    if_table[0] = &if_info;
    if_table[1] = (EFI_USB_INTERFACE_INFO *)0;

    EFI_USB_CONFIG_INFO cfg_info;
    cfg_info.ConfigDescriptor   = &g_usb_cfg_desc;
    cfg_info.InterfaceInfoTable = if_table;

    EFI_USB_CONFIG_INFO *cfg_table[2];
    cfg_table[0] = &cfg_info;
    cfg_table[1] = (EFI_USB_CONFIG_INFO *)0;

    EFI_USB_DEVICE_INFO dev_info;
    dev_info.DeviceDescriptor = &g_usb_dev_desc;
    dev_info.ConfigInfoTable  = cfg_table;

    void *ep0_raw = (void *)0;
    void *rx_raw  = (void *)0;
    void *tx_raw  = (void *)0;
    if (EFI_ERROR(usbfn->AllocateTransferBuffer(usbfn, 4096U, &ep0_raw)) ||
        EFI_ERROR(usbfn->AllocateTransferBuffer(usbfn, WPO_USB_XFER_CHUNK, &rx_raw)) ||
        EFI_ERROR(usbfn->AllocateTransferBuffer(usbfn, WPO_USB_XFER_CHUNK, &tx_raw))) {
        ui_log("USB: AllocateTransferBuffer failed.");
        return;
    }
    u8 *ep0_buf = (u8 *)ep0_raw;
    u8 *rx_buf  = (u8 *)rx_raw;
    u8 *tx_buf  = (u8 *)tx_raw;

    if (usbfn->Revision >= 0x00010001U && usbfn->StartController)
        usbfn->StartController(usbfn);

    EFI_STATUS cfg_st = usbfn->ConfigureEnableEndpoints(usbfn, &dev_info);
    if (EFI_ERROR(cfg_st)) {
        ui_log_hex("USB: ConfigureEnableEndpoints failed: ", cfg_st);
        return;
    }

    ui_log("USB: WPO-USB Ready (VID 1209 / PID 5750, Inbox WinUSB WCID)");
    ui_log("USB: Waiting for WPO-Boot host commands...");

    wpo_usb_state state = WPO_USB_IDLE;

    /* RAM-boot staging state */
    u8  *boot_buf   = (u8 *)0;
    u32  boot_pages = 0;
    u32  boot_total = 0;
    u32  boot_got   = 0;
    u32  boot_klen  = 0;
    u32  boot_dlen  = 0;
    u32  boot_ilen  = 0;
    char boot_cmd[256];
    wpo_memzero(boot_cmd, sizeof(boot_cmd));

    /* Streaming eMMC flash state (zero dynamic RAM!) */
    static u8 flash_buf[WPO_USB_XFER_CHUNK] __attribute__((aligned(64)));
    const wpo_gpt_part *flash_pt = (const wpo_gpt_part *)0;
    u64  flash_total   = 0ULL;
    u64  flash_got     = 0ULL;
    u64  flash_lba_cur = 0ULL;
    u32  flash_used    = 0U;
    i32  flash_err     = 0;

    /* Streaming eMMC read state */
    i32  tx_streaming = 0;
    const wpo_gpt_part *read_part = (const wpo_gpt_part *)0;
    wpo_gpt_part mmc_whole;
    mmc_whole.first_lba = 0ULL;
    mmc_whole.last_lba  = disk->last_lba;
    u64  read_off = 0ULL;
    u32  read_rem = 0U;

    /* Strict half-duplex EP1 state (never overlap EP1 IN and EP1 OUT!) */
    i32 rx_armed              = 0;
    i32 tx_in_flight          = 0;
    u32 pending_rx_size       = 0U;
    i32 tx_post_action        = 0; /* 0=none, 1=reboot, 2=poweroff, 3=boot_ram */
    i32 configured            = 0;
    i32 speed_seen            = 0;
    u32 idle_ticks            = 0U;
    i32 ep0_expect_status_out = 0;
    i32 ep0_config_done       = 0;

    while (1) {
        u32 msg = EfiUsbMsgNone;
        EFI_USBFN_MESSAGE_PAYLOAD pay;
        UINTN pay_sz = sizeof(pay);
        wpo_memzero(&pay, sizeof(pay));

        EFI_STATUS es = usbfn->EventHandler(usbfn, &msg, &pay_sz, &pay);
        if (EFI_ERROR(es) || msg == EfiUsbMsgNone) {
            if ((configured || speed_seen) && !rx_armed && !tx_in_flight && !tx_streaming && tx_post_action == 0) {
                idle_ticks++;
                if (configured || idle_ticks >= 300U) {
                    u32 want = pending_rx_size ? pending_rx_size : 512U;
                    if (!EFI_ERROR(wpo_usb_arm_rx(usbfn, rx_buf, want))) {
                        rx_armed = 1;
                        pending_rx_size = 0U;
                    }
                }
            }
            bs->Stall(1000U);
            continue;
        }

        if (msg == EfiUsbMsgBusEventReset || msg == EfiUsbMsgBusEventDetach) {
            ep0_expect_status_out = 0;
            ep0_config_done       = 0;
            rx_armed              = 0;
            tx_in_flight          = 0;
            pending_rx_size       = 0U;
            tx_post_action        = 0;
            tx_streaming          = 0;
            configured            = 0;
            speed_seen            = 0;
            idle_ticks            = 0U;
            state                 = WPO_USB_IDLE;
        } else if (msg == EfiUsbMsgBusEventSpeed) {
            speed_seen = 1;
            idle_ticks = 0U;
        } else if (msg == EfiUsbMsgSetupPacket) {
            i32 r = wpo_usb_handle_setup(usbfn, board, ep0_buf, &pay.udr);
            if (r < 0) {
                ep0_expect_status_out = 0;
                ep0_config_done       = 0;
                usbfn->SetEndpointStallState(usbfn, 0, EfiUsbEndpointDirectionHostIn, 1);
            } else if (r == 0) {
                ep0_expect_status_out = 1;
            } else {
                ep0_expect_status_out = 0;
                if (r == 1) {
                    configured      = 1;
                    ep0_config_done = 1;
                }
            }
        } else if (msg == EfiUsbMsgEndpointStatusChangedTx) {
            if (pay.utr.EndpointIndex == 0) {
                if (ep0_expect_status_out) {
                    ep0_expect_status_out = 0;
                    UINTN z = 0;
                    usbfn->Transfer(usbfn, 0, EfiUsbEndpointDirectionHostOut, &z, ep0_buf);
                }
                if (ep0_config_done) {
                    ep0_config_done = 0;
                    if (!rx_armed && !tx_in_flight) {
                        if (!EFI_ERROR(wpo_usb_arm_rx(usbfn, rx_buf, 512U))) {
                            rx_armed = 1;
                            ui_log("USB: Host connected -> WPO-USB active!");
                        }
                    }
                }
            } else if (pay.utr.EndpointIndex == 1) {
                tx_in_flight = 0;

                if (tx_post_action == 1) {
                    bs->Stall(50000U);
                    st->RuntimeServices->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, (void *)0);
                } else if (tx_post_action == 2) {
                    bs->Stall(50000U);
                    st->RuntimeServices->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, (void *)0);
                } else if (tx_post_action == 3) {
                    tx_post_action = 0;
                    bs->Stall(50000U);
                    if (usbfn->Revision >= 0x00010001U && usbfn->StopController)
                        usbfn->StopController(usbfn);
                    wpo_boot_linux_from_ram(
                        img_handle, st, board,
                        boot_buf, boot_klen,
                        boot_buf + boot_klen, boot_dlen,
                        boot_buf + boot_klen + boot_dlen, boot_ilen,
                        boot_cmd);
                    pending_rx_size = 512U;
                } else if (tx_streaming) {
                    if (read_rem > 0U) {
                        u32 chunk = read_rem > WPO_USB_XFER_CHUNK ? WPO_USB_XFER_CHUNK : read_rem;
                        if (wpo_part_read(disk, read_part, read_off, chunk, tx_buf) != 0) {
                            tx_streaming = 0;
                            pending_rx_size = 512U;
                            if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILread_error")))
                                tx_in_flight = 1;
                        } else {
                            read_off += chunk;
                            read_rem -= chunk;
                            UINTN sz = chunk;
                            if (!EFI_ERROR(usbfn->Transfer(usbfn, 1, EfiUsbEndpointDirectionHostIn, &sz, tx_buf)))
                                tx_in_flight = 1;
                        }
                    } else {
                        tx_streaming = 0;
                        pending_rx_size = 512U;
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "OKAY")))
                            tx_in_flight = 1;
                    }
                } else if (pending_rx_size > 0U && !rx_armed) {
                    if (!EFI_ERROR(wpo_usb_arm_rx(usbfn, rx_buf, pending_rx_size))) {
                        rx_armed = 1;
                        pending_rx_size = 0U;
                    }
                }
            }
        } else if (msg == EfiUsbMsgEndpointStatusChangedRx && pay.utr.EndpointIndex == 1) {
            rx_armed = 0;
            if (pay.utr.TransferStatus != UsbTransferStatusComplete) {
                pending_rx_size = (state == WPO_USB_IDLE) ? 512U : WPO_USB_XFER_CHUNK;
                continue;
            }
            u32 got = (u32)pay.utr.BytesTransferred;

            if (state == WPO_USB_IDLE) {
                char cmd[512];
                u32 clen = got < 511U ? got : 511U;
                wpo_memcpy(cmd, rx_buf, clen);
                cmd[clen] = 0;
                while (clen > 0U && (cmd[clen - 1U] == '\r' || cmd[clen - 1U] == '\n'))
                    cmd[--clen] = 0;

                if (wpo_streq(cmd, "INFO")) {
                    static char info[4096];
                    char nbuf[32];
                    info[0] = 0;
                    wpo_str_cat(info, sizeof(info), "OKAYversion=WPO-Bootloader-1.9\n");
                    wpo_str_cat(info, sizeof(info), "board=");
                    wpo_str_cat(info, sizeof(info), board->board_name);
                    wpo_str_cat(info, sizeof(info), "\ngop=");
                    wpo_fmt_u64(nbuf, gop_w); wpo_str_cat(info, sizeof(info), nbuf);
                    wpo_str_cat(info, sizeof(info), "x");
                    wpo_fmt_u64(nbuf, gop_h); wpo_str_cat(info, sizeof(info), nbuf);
                    wpo_str_cat(info, sizeof(info), "\nmmc_bytes=");
                    wpo_fmt_u64(nbuf, (disk->last_lba + 1ULL) * 512ULL);
                    wpo_str_cat(info, sizeof(info), nbuf);
                    wpo_str_cat(info, sizeof(info), "\nwrite_allowlist=");
                    wpo_str_cat(info, sizeof(info), board->write_allowlist);
                    wpo_str_cat(info, sizeof(info), "\n");
                    for (u32 i = 0; i < disk->part_count; i++) {
                        wpo_str_cat(info, sizeof(info), "part:");
                        wpo_str_cat(info, sizeof(info), disk->parts[i].name);
                        wpo_str_cat(info, sizeof(info), "=");
                        wpo_fmt_u64(nbuf, disk->parts[i].first_lba);
                        wpo_str_cat(info, sizeof(info), nbuf);
                        wpo_str_cat(info, sizeof(info), "..");
                        wpo_fmt_u64(nbuf, disk->parts[i].last_lba);
                        wpo_str_cat(info, sizeof(info), nbuf);
                        wpo_str_cat(info, sizeof(info), "\n");
                    }
                    pending_rx_size = 512U;
                    if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, info)))
                        tx_in_flight = 1;
                } else if (wpo_streq(cmd, "REBOOT")) {
                    tx_post_action = 1;
                    if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "OKAY")))
                        tx_in_flight = 1;
                } else if (wpo_streq(cmd, "POWEROFF")) {
                    tx_post_action = 2;
                    if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "OKAY")))
                        tx_in_flight = 1;
                } else if (cmd[0]=='R'&&cmd[1]=='E'&&cmd[2]=='A'&&cmd[3]=='D'&&cmd[4]==':') {
                    char pname[40];
                    const char *p = cmd + 5;
                    u32 k = 0;
                    while (*p && *p != ':' && k + 1U < sizeof(pname)) pname[k++] = *p++;
                    pname[k] = 0;
                    if (*p == ':') p++;
                    u64 off = wpo_parse_u64(p, &p);
                    if (*p == ':') p++;
                    u32 rlen = wpo_parse_u32(p, &p);

                    const wpo_gpt_part *pt = wpo_streq(pname, "mmc") ? &mmc_whole : wpo_find_part(disk, pname);
                    if (!pt || rlen == 0U) {
                        pending_rx_size = 512U;
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILinvalid_read_target")))
                            tx_in_flight = 1;
                    } else {
                        read_part    = pt;
                        read_off     = off;
                        read_rem     = rlen;
                        tx_streaming = 1;
                        char hdr[48];
                        char nbuf[24];
                        hdr[0]='D'; hdr[1]='A'; hdr[2]='T'; hdr[3]='A'; hdr[4]=0;
                        wpo_fmt_u64(nbuf, rlen);
                        wpo_str_cat(hdr, sizeof(hdr), nbuf);
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, hdr)))
                            tx_in_flight = 1;
                    }
                } else if (cmd[0]=='B'&&cmd[1]=='O'&&cmd[2]=='O'&&cmd[3]=='T'&&cmd[4]==':') {
                    const char *p = cmd + 5;
                    boot_klen = wpo_parse_u32(p, &p);
                    if (*p == ':') p++;
                    boot_dlen = wpo_parse_u32(p, &p);
                    if (*p == ':') p++;
                    boot_ilen = wpo_parse_u32(p, &p);
                    if (*p == ':') p++;
                    u32 c = 0;
                    while (p[c] && c + 1U < sizeof(boot_cmd)) { boot_cmd[c] = p[c]; c++; }
                    boot_cmd[c] = 0;

                    u32 tot = boot_klen + boot_dlen + boot_ilen;
                    if (boot_klen == 0U || boot_dlen == 0U || tot > (96U * 1024U * 1024U)) {
                        pending_rx_size = 512U;
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILinvalid_boot_sizes")))
                            tx_in_flight = 1;
                    } else {
                        if (boot_buf) { bs->FreePages((EFI_PHYSICAL_ADDRESS)(UINTN)boot_buf, boot_pages); boot_buf = (u8 *)0; }
                        boot_pages = (tot + 4095U) >> 12;
                        EFI_PHYSICAL_ADDRESS addr = 0ULL;
                        if (EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiLoaderData, boot_pages, &addr))) {
                            pending_rx_size = 512U;
                            if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILoom")))
                                tx_in_flight = 1;
                        } else {
                            boot_buf        = (u8 *)(UINTN)addr;
                            boot_total      = tot;
                            boot_got        = 0U;
                            state           = WPO_USB_RX_BOOT;
                            pending_rx_size = tot > WPO_USB_XFER_CHUNK ? WPO_USB_XFER_CHUNK : tot;
                            ui_log("USB: Receiving RAM-only Linux boot image...");
                            char hdr[48];
                            char nbuf[24];
                            hdr[0]='D'; hdr[1]='A'; hdr[2]='T'; hdr[3]='A'; hdr[4]=0;
                            wpo_fmt_u64(nbuf, tot);
                            wpo_str_cat(hdr, sizeof(hdr), nbuf);
                            if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, hdr)))
                                tx_in_flight = 1;
                        }
                    }
                } else if (cmd[0]=='F'&&cmd[1]=='L'&&cmd[2]=='A'&&cmd[3]=='S'&&cmd[4]=='H'&&cmd[5]==':') {
                    char pname[40];
                    const char *p = cmd + 6;
                    u32 k = 0;
                    while (*p && *p != ':' && k + 1U < sizeof(pname)) pname[k++] = *p++;
                    pname[k] = 0;
                    if (*p == ':') p++;
                    u64 flen = wpo_parse_u64(p, &p);
                    const wpo_gpt_part *allow_pt = wpo_find_part(disk, board->write_allowlist);

                    if (!wpo_streq(pname, board->write_allowlist) || !allow_pt) {
                        pending_rx_size = 512U;
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILpartition_protected_by_allowlist")))
                            tx_in_flight = 1;
                    } else if (flen == 0ULL || (flen & 511ULL) != 0ULL ||
                               flen > (allow_pt->last_lba - allow_pt->first_lba + 1ULL) * 512ULL) {
                        pending_rx_size = 512U;
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILinvalid_flash_size")))
                            tx_in_flight = 1;
                    } else {
                        flash_pt        = allow_pt;
                        flash_total     = flen;
                        flash_got       = 0ULL;
                        flash_lba_cur   = allow_pt->first_lba;
                        flash_used      = 0U;
                        flash_err       = 0;
                        state           = WPO_USB_RX_FLASH;
                        pending_rx_size = flen > WPO_USB_XFER_CHUNK ? WPO_USB_XFER_CHUNK : (u32)flen;
                        ui_log("USB: Streaming allowlisted OS partition image...");
                        char hdr[48];
                        char nbuf[24];
                        hdr[0]='D'; hdr[1]='A'; hdr[2]='T'; hdr[3]='A'; hdr[4]=0;
                        wpo_fmt_u64(nbuf, flen);
                        wpo_str_cat(hdr, sizeof(hdr), nbuf);
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, hdr)))
                            tx_in_flight = 1;
                    }
                } else {
                    pending_rx_size = 512U;
                    if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILunknown_command")))
                        tx_in_flight = 1;
                }
            } else if (state == WPO_USB_RX_BOOT) {
                u32 rem  = boot_total - boot_got;
                u32 take = got > rem ? rem : got;
                wpo_memcpy(boot_buf + boot_got, rx_buf, take);
                boot_got += take;

                if (boot_got < boot_total) {
                    u32 left = boot_total - boot_got;
                    if (!EFI_ERROR(wpo_usb_arm_rx(usbfn, rx_buf, left > WPO_USB_XFER_CHUNK ? WPO_USB_XFER_CHUNK : left)))
                        rx_armed = 1;
                    else
                        pending_rx_size = left > WPO_USB_XFER_CHUNK ? WPO_USB_XFER_CHUNK : left;
                } else {
                    state          = WPO_USB_IDLE;
                    tx_post_action = 3;
                    ui_log("USB: RAM image complete! Handing off to Linux...");
                    if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "OKAY")))
                        tx_in_flight = 1;
                }
            } else if (state == WPO_USB_RX_FLASH) {
                u64 rem  = flash_total - flash_got;
                u32 take = (u64)got > rem ? (u32)rem : got;
                u32 src_off = 0U;
                while (src_off < take) {
                    u32 space = WPO_USB_XFER_CHUNK - flash_used;
                    u32 cp    = (take - src_off) < space ? (take - src_off) : space;
                    wpo_memcpy(flash_buf + flash_used, rx_buf + src_off, cp);
                    flash_used += cp;
                    src_off    += cp;
                    if (flash_used == WPO_USB_XFER_CHUNK && !flash_err) {
                        if (wpo_flash_flush_buf(disk, flash_pt, &flash_lba_cur, flash_buf, &flash_used) != 0)
                            flash_err = 1;
                    }
                }
                flash_got += take;

                if (flash_got < flash_total) {
                    u64 left = flash_total - flash_got;
                    u32 next = left > WPO_USB_XFER_CHUNK ? WPO_USB_XFER_CHUNK : (u32)left;
                    if (!EFI_ERROR(wpo_usb_arm_rx(usbfn, rx_buf, next)))
                        rx_armed = 1;
                    else
                        pending_rx_size = next;
                } else {
                    state = WPO_USB_IDLE;
                    if (!flash_err && flash_used > 0U) {
                        if (wpo_flash_flush_buf(disk, flash_pt, &flash_lba_cur, flash_buf, &flash_used) != 0)
                            flash_err = 1;
                    }
                    if (!flash_err && disk->bio->FlushBlocks)
                        disk->bio->FlushBlocks(disk->bio);

                    pending_rx_size = 512U;
                    if (!flash_err) {
                        ui_log("USB: Allowlisted OS partition flashed cleanly!");
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "OKAY")))
                            tx_in_flight = 1;
                    } else {
                        ui_log("USB: Partition flash error!");
                        if (!EFI_ERROR(wpo_usb_send_text(usbfn, tx_buf, "FAILwrite_failed")))
                            tx_in_flight = 1;
                    }
                }
            }
        }
    }
}

#endif /* WPO_USB_USBFN_H */
