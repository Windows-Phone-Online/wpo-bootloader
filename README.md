# WPO-Bootloader

Freestanding ARMv7 Thumb-2 PIE UEFI bootloader for ARM UEFI mobile devices. Loads Linux kernels, Device Trees, and initramfs images directly from an `ext2` data partition without `BootShim.efi` or `lk1st`.

[![License: GPL-2.0-only](https://img.shields.io/badge/License-GPL--2.0--only-blue.svg)](LICENSE)

<p>
  <img src="docs/media/bootloader-flow.png" alt="WPO-Bootloader UEFI boot chain" width="100%" />
</p>

---

## Contents

1. [Overview](#1-overview)
2. [Boot Modes](#2-boot-modes)
3. [Configuration (`/wpo-boot.cfg`)](#3-configuration-wpo-bootcfg)
4. [Custom Boot Logo (`/bootlogo.bmp`)](#4-custom-boot-logo-bootlogobmp)
5. [Entering `WPO USB FLASH`](#5-entering-wpo-usb-flash)
6. [Building](#6-building)
7. [Companion Repositories](#7-companion-repositories)
8. [License](#8-license)

---

## 1. Overview

`WPO-Bootloader` (`Core/wpo_bootloader.c`) is hardware-agnostic. Each device repository provides a board header (`wpo_board_<model>.h`) defining the display panel, keys, and partition layout at compile time.

- Loads Linux `zImage`, `.dtb`, and `initramfs` directly from the `ext2` `Data` partition across full eMMC capacity.
- Displays a centered custom BMP splash logo (`/bootlogo.bmp`) or a built-in emblem before handing off to Linux.
- Includes **`WPO USB FLASH`** (`1209:5750`) for raw partition flashing, RAM booting, and partition readback with `WPO-Tools`.
- Adapts log font scaling and word wrapping automatically to the active UEFI display width (480p through 1440p).

---

## 2. Boot Modes

| Mode (`mode=`) | Behavior |
| --- | --- |
| **`fast`** *(or `quiet`)* | Clears to `bg_color`, displays the splash logo, hides boot logs, and boots Linux directly. |
| **`verbose`** *(or `normal`)* | Displays the header bar and wrapped startup diagnostics (GPT, kernel/DTB/initrd sizes, memory layout). |
| **`usb`** | Enters `WPO USB FLASH` (`1209:5750`) immediately. |

### Safety Overrides

Active in all modes, including `fast`:

- **Volume Down** during `usb_wait_ms`: enters `WPO USB FLASH` (`1209:5750`).
- **Volume Up** during `usb_wait_ms`: forces one verbose diagnostic boot.
- **Boot error** (missing config, kernel, DTB, or load failure): switches out of quiet mode, prints the error, and falls back to `WPO USB FLASH`.

---

## 3. Configuration (`/wpo-boot.cfg`)

Place a `key=value` file at `/wpo-boot.cfg` on the `Data` partition (visible at `/data/wpo-boot.cfg` in Linux):

```ini
# Boot mode: fast (quiet), verbose (normal), usb
mode=fast

# Optional splash logo path on the Data partition
logo=/bootlogo.bmp

# Background and accent RGB hex colors
bg_color=000000
accent_color=07A3A1

# Verbose font scale: 0 = auto, or 1..4
text_scale=0

# Key-polling window in milliseconds (0..5000)
usb_wait_ms=600
```

Configuration and logos can be updated live over USB without reflashing the bootloader:

```sh
WPO-Linux push my-logo.bmp /data/bootlogo.bmp
WPO-Linux push wpo-boot.cfg /data/wpo-boot.cfg
```

---

## 4. Custom Boot Logo (`/bootlogo.bmp`)

- **Supported formats:** 8-bit RLE (`BI_RLE8`, recommended), 8-bit paletted (`BI_RGB`), 24-bit BGR, and 32-bit BGRA, in both bottom-up and top-down layouts.
- **Size guidance:** Keep `/bootlogo.bmp` under 128 KiB and cropped to the emblem. Oversized allocations before `ExitBootServices()` can disrupt display handoff on some UEFI devices.
- **Placement:** Centered automatically over `bg_color`.

---

## 5. Entering `WPO USB FLASH`

On devices where UEFI key input is edge-triggered, holding Volume Down from power-off is consumed before the boot window opens:

1. Trigger a hardware reset (see your device repository's `README.md`).
2. As soon as the boot logo appears, tap **Volume Down** repeatedly until `WPO USB FLASH` appears.

---

## 6. Building

**Prerequisites:** [WPO-Builder](https://github.com/Windows-Phone-Online/wpo-builder) with .NET 11 SDK, or `arm-none-eabi-gcc` and `WPO-Boot` from [WPO-Tools](https://github.com/Windows-Phone-Online/wpo-tools).

```sh
# Recommended: build via WPO-Builder
WPO-Build bootloader --device <device-repo>

# Manual build (zero-relocation ELF, then convert with WPO-Boot build-efi)
arm-none-eabi-gcc -mcpu=cortex-a7 -mthumb -fPIE -fno-builtin -ffreestanding \
  -fno-stack-protector -fno-asynchronous-unwind-tables -O2 -Wall -Wextra -Werror \
  -DWPO_WINDOWS_BOOT_APP=1 -I<device-repo>/Bootloader -DWPO_BOARD_HEADER='"wpo_board_<model>.h"' \
  -nostdlib -Wl,-pie -Wl,-T,wpo_bootloader.ld -Wl,--gc-sections \
  -o WPO-Bootloader.elf Core/wpo_bootloader.c -lgcc
WPO-Boot build-efi WPO-Bootloader.elf WPO-Bootloader.efi
```

---

## 7. Companion Repositories

- Operating system: [LUMOS](https://github.com/Open-System-Query/lumos)
- Host servicing and flashing tools: [WPO-Tools](https://github.com/Windows-Phone-Online/wpo-tools)
- Shared Linux early userspace: [WPO-Linux-Core](https://github.com/Windows-Phone-Online/wpo-linux-core)
- Cross-platform builder: [WPO-Builder](https://github.com/Windows-Phone-Online/wpo-builder)
- Reference device BSP: [WPO-Device-Nokia-Lumia-1520](https://github.com/Windows-Phone-Online/wpo-device-nokia-lumia-1520)

---

## 8. License

GPL-2.0-only. See [LICENSE](LICENSE).
