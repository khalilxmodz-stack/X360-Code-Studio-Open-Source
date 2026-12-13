# KIX X360 USB Flasher

A native Xbox 360 homebrew utility for writing raw **.iso** and **.img** disk images to an external USB mass-storage device.

Built for RGH/JTAG consoles and launched as an unsigned XEX through Aurora. The existing release is a USB image writer. The new Windows ISO preparation engine is being built in staged, testable modules.

## Windows 95, Windows 98 and Windows XP

KIX writes a complete disk image byte-for-byte. It does **not** turn a Windows CD ISO into a bootable USB installer, extract installation files, create partitions, format FAT/NTFS, or install Windows boot files.

For a PC to boot the USB as a Legacy BIOS / USB-HDD device, prepare the installer media first and then flash a **whole-disk .IMG image**:

| Windows version | Required prepared media | Important compatibility detail |
|---|---|---|
| Windows 95 | DOS-bootable MBR USB image with an active FAT16 partition and the Windows 95 setup files copied onto it | Windows 95 RTM does not support FAT32. Windows 95 OSR2 supports FAT32. |
| Windows 98 / 98 SE | DOS-bootable MBR USB image with an active FAT16 or FAT32 partition and the complete `WIN98` setup directory | Boot DOS from USB, then run `SETUP.EXE` from the copied setup directory. |
| Windows XP | USB installer prepared with an XP-aware tool such as [WinSetupFromUSB](https://www.winsetupfromusb.com/faq/) | XP setup needs special USB preparation; a plain XP CD ISO written raw is not an XP USB installer. |

### Preparation references

- [Windows 98 QuickInstall](https://github.com/oerg866/win98-quickinstall) provides prebuilt USB disk images for supported Windows 98 / 98 SE / ME installation flows. Its upstream project explicitly does not support Windows 95.
- [WinSetupFromUSB FAQ](https://www.winsetupfromusb.com/faq/) lists Windows XP support and describes the extra XP/2003 USB preparation option.
- For Windows 95/98, use DOS boot media and FAT16/FAT32 as supported by the exact Windows release. Windows 95 RTM requires FAT16; Windows 95 OSR2 and Windows 98 can use FAT32.

If using KIX to reproduce a USB prepared by another tool, first create a **sector-by-sector whole-device .IMG backup** of that prepared USB. Copy that .IMG to the Xbox internal HDD and flash it with KIX. Do not select a partition-only backup.

### Legacy-BIOS boot-layout validation

Before showing the USB target screen and again immediately before writing, KIX checks the image's first 512-byte sector for:

- An MBR boot-code area and the `0x55AA` boot signature.
- Exactly one active primary partition.
- A supported FAT12, FAT16, FAT32 or NTFS partition type.
- A non-empty partition whose LBA range stays within the image file.

A normal Windows installation CD ISO normally has an El Torito CD boot layout rather than a USB-HDD MBR layout, so it will be rejected with an explanation. Use a prepared whole-disk IMG instead.

**Important:** Passing the MBR check is not proof that the media will boot. The validator cannot execute the boot code, inspect every filesystem boot sector, verify that all Windows setup files are present, or test a particular PC BIOS. The only definitive compatibility test is booting the finished USB on the target computer.

## Windows ISO preparation engine (development)

The first preparer milestone adds an ISO 9660 reader and source detector for:

- Windows 95 discs containing a `WIN95/SETUP.EXE` source tree.
- Windows 98 discs containing a `WIN98/SETUP.EXE` source tree.
- Windows XP discs containing `I386/SETUPLDR.BIN`, `TXTSETUP.SIF` and `NTDETECT.COM`.

It also reads the El Torito boot catalog and reports whether the ISO contains floppy-emulation or no-emulation boot media. ISO 9660 primary-volume file identifiers are supported; Joliet/UDF-only names and Rock Ridge extensions are not yet supported.

**The next backend milestone now adds a testable FAT16 formatter/writer.** It creates a DOS BPB/VBR from a Windows 9x El Torito floppy boot sector, an active MBR partition and FAT16 directory/file structures. The ISO parser can enumerate files and detect Windows sources. The current XEX UI still uses the raw image path; the end-to-end ISO-to-USB workflow and DOS boot-file extraction/copy are not yet wired into the app. XP still needs a separate text-mode setup strategy. Do not treat these backend modules as a finished installer until integration and real PC boot tests are complete.

## Supported image files

| Extension | Accepted |
|---|---:|
| `.iso` | Yes, only when it already contains a compatible raw USB disk layout |
| `.img` | Yes, after Legacy-BIOS MBR validation |
| Any other extension | No |

The extension check is case-insensitive. Files such as `.bin`, `.zip`, `.img.gz` and `.iso.gz` are rejected.

## Current implementation

- Native PowerPC Xbox 360 XEX application using the open-source XSDK toolchain.
- Controller-driven file browser for images stored on the Xbox internal HDD.
- External USB target discovery for `Mass0`, `Mass1` and `Mass2`.
- Target capacity and sector-size checks before writing.
- Legacy-BIOS MBR validation before the target-selection screen and again before writing.
- Two-stage confirmation; hold **A** for three seconds to start.
- Raw byte-for-byte writing from offset zero, streamed in 64 KiB chunks.
- Read-back verification of every written chunk.
- Internal HDD is source-only and is never offered as a write target.
- Unsupported kernel builds are placed in safe mode before any USB device is opened or changed.

## Important compatibility note

The first low-level writer is intentionally restricted to Xbox kernel build **17559**. The raw device-object offsets used to dismount and lock a USB volume are version-specific. On another kernel build the application refuses to access USB devices for writing. More kernel versions can be added only after their layouts and raw I/O path are independently validated.

This is an initial hardware-targeted implementation. A successful GitHub Actions build verifies that the XEX compiles and packages; it does not replace a real-console test on the user's RGH Xbox 360 or a boot test on the target PC.

## How to use

1. Prepare a **whole-disk, Legacy-BIOS bootable .IMG** for the Windows version you want. Do not use an ordinary Windows CD ISO as a raw USB-HDD image.
2. Build the XEX from the GitHub Actions workflow.
3. Copy `KIXFlasher.xex` to the console and launch it from Aurora.
4. Copy the prepared `.img` to the Xbox internal HDD, for example with Aurora FTP.
5. In the app, browse to the image on the internal HDD. KIX checks its MBR and active partition before continuing.
6. Select the external USB device and carefully check its label and capacity.
7. Read the warning, then hold **A** for three seconds to begin.
8. Keep the console powered on and do not remove the USB drive until writing and verification finish.
9. On the PC, enable Legacy BIOS / CSM and select the USB-HDD device in the boot menu.

The image must fit on the target and its byte size must be a multiple of the USB device's logical sector size. If the write fails, the target may contain a partial image and must not be treated as bootable.

## What raw writing means

The application copies the image bytes exactly as stored, starting at byte zero of the USB device. It does not extract an ISO, convert Windows installation media, create a boot menu, or make a non-bootable image bootable. The selected ISO/IMG must already be suitable for direct raw USB writing. Bytes after the end of a smaller image are not deliberately erased.

## Build

The GitHub Actions workflow:

- Checks out this repository and the public `xenosworks/xsdk` project.
- Builds the XSDK PowerPC cross-toolchain when the cache is cold.
- Caches the installed compiler, its build work directory, and the SDK library.
- Reuses the cached toolchain on subsequent builds when the XSDK revision and toolchain sources match.
- Runs host-side tests for extension filtering, image-size validation, Legacy-BIOS MBR inspection, ISO 9660 parsing/source detection, and FAT16 partition/file-system generation.
- Builds and uploads `KIXFlasher.xex` as a workflow artifact.

The first build can take longer because the Xbox 360 cross-compiler is built from verified upstream source archives. Later builds should skip those toolchain stages while the cache remains valid.

## Controls

| Button | Action |
|---|---|
| D-pad Up/Down | Move through files or USB devices |
| A | Open a folder / select an image / select a target |
| Hold A for 3 seconds | Confirm destructive USB write |
| B | Go to parent folder / return to previous screen |
| X or START | Refresh the current HDD folder / rescan USB |
| BACK | Exit |

## Safety

- **Writing destroys existing data on the selected external USB device.**
- Only external USB mass-storage devices are offered as targets.
- The internal HDD is used only to read the source image.
- Always verify the selected USB label and capacity before confirming.
- Never unplug the target or power off the console during a write.
- A successful read-back check proves that the bytes match. It does not prove that the PC BIOS will boot the media or that Windows Setup will work on that computer.

## Project status

**Early development.** Host validation and XEX build are automated. Real-console flashing, read-back verification under Aurora, and compatibility testing across other kernel builds remain hardware test tasks. PC boot validation also needs to be performed on the target hardware.

Made by **Khalil Xmodz™**.
