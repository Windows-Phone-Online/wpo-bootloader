/*
 * SPDX-License-Identifier: MIT
 * WPO Board Profile: Generic Windows Phone 8 / 8.1 / 10 Mobile ARM32 UEFI Device
 * Auto-detects usable RAM from UEFI GetMemoryMap() and GPT partitions from BlockIo.
 */
#ifndef WPO_BOARD_PROFILE_H
#define WPO_BOARD_PROFILE_H

#include "wpo_boot_types.h"

static inline void wpo_get_board_profile(wpo_board_profile *p)
{
    p->board_name        = "Generic Windows Phone (ARM32 UEFI)";
    p->product_usb_name  = "WPO Bootloader (ARM32 UEFI)";
    p->serial_usb_name   = "WPO-GENERIC-001";
    p->write_allowlist   = "Data";
    p->ram_base_override = 0U; /* Auto-detect from UEFI GetMemoryMap() */
    p->ram_size_override = 0U;
    p->zimage_load_addr  = 0U;
    p->dtb_load_addr     = 0U;
    p->initrd_load_addr  = 0U;
    p->usb_mode_scancode = 0x0002U; /* Volume Down */
}

#endif /* WPO_BOARD_PROFILE_H */
