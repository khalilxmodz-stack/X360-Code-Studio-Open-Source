# KIX X360 USB Flasher

A native Xbox 360 homebrew utility for writing raw **.iso** and **.img** images to an external USB mass-storage device.

Built for RGH/JTAG consoles and launched as an unsigned XEX through Aurora. This repository replaces the former X360 Code Studio editor prototype.

## Supported image files

| Extension | Supported |
|---|---:|
| `.iso` | Yes |
| `.img` | Yes |
| Any other extension | No |

The extension check is case-insensitive. Files such as `.bin`, `.zip`, `.img.gz` and `.iso.gz` are rejected.

## Current implementation

- Native PowerPC Xbox 360 XEX application using the open-source XSDK toolchain.
- Controller-driven file browser for images stored on the Xbox internal HDD.
- External USB target discovery for `Mass0`, `Mass1` and `Mass2`.
- Target capacity and sector-size checks before writing.
- Two-stage confirmation; hold **A** for three seconds to start.
- Raw byte-for-byte writing from offset zero, streamed in 64 KiB chunks.
- Read-back verification of every written chunk.
- Internal HDD is source-only and is never offered as a write target.
- Unsupported kernel builds are placed in safe mode before any USB device is opened or changed.

## Important compatibility note

The first low-level writer is intentionally restricted to Xbox kernel build **17559**. The raw device-object offsets used to dismount and lock a USB volume are version-specific. On another kernel build the application refuses to access USB devices for writing. More kernel versions can be added only after their layouts and raw I/O path are independently validated.

This is an initial hardware-targeted implementation. A successful GitHub Actions build verifies that the XEX compiles and packages; it does not replace a real-console test on the user's RGH Xbox 360.

## How to use

1. Build the XEX from the GitHub Actions workflow.
2. Copy `KIXFlasher.xex` to the console and launch it from Aurora.
3. Copy the desired `.iso` or `.img` to the Xbox internal HDD, for example with Aurora FTP.
4. In the app, browse to the image on the internal HDD.
5. Select the external USB device and carefully check its label and capacity.
6. Read the warning, then hold **A** for three seconds to begin.
7. Keep the console powered on and do not remove the USB drive until writing and verification finish.

The image must fit on the target and its byte size must be a multiple of the USB device's logical sector size. If the write fails, the target may contain a partial image and must not be treated as bootable.

## What raw writing means

The application copies the image bytes exactly as stored, starting at byte zero of the USB device. It does not extract an ISO, convert Windows installation media, create a boot menu, or make a non-bootable image bootable. The selected ISO/IMG must already be suitable for direct raw USB writing. Bytes after the end of a smaller image are not deliberately erased.

## Build

The GitHub Actions workflow:

- Checks out this repository and the public `xenosworks/xsdk` project.
- Builds the XSDK PowerPC cross-toolchain when the cache is cold.
- Caches the installed compiler, its build work directory, and the SDK library.
- Reuses the cached toolchain on subsequent builds when the XSDK revision and toolchain sources match.
- Runs host-side tests for extension filtering and image-size validation.
- Builds and uploads `KIXFlasher.xex` as a workflow artifact.

The first build can take longer because the Xbox 360 cross-compiler is built from verified upstream source archives. Later builds should skip those toolchain stages while the cache remains valid.

## Controls

| Button | Action |
|---|---|
| D-pad Up/Down | Move through files or USB devices |
| A | Open a folder / select an image / select a target |
| Hold A for 3 seconds | Confirm destructive USB write |
| B | Go to parent folder / return to previous screen |
| X or START | Refresh the current HDD folder |
| BACK | Exit |

## Safety

- **Writing destroys existing data on the selected external USB device.**
- Only external USB mass-storage devices are offered as targets.
- The internal HDD is used only to read the source image.
- Always verify the selected USB label and capacity before confirming.
- Never unplug the target or power off the console during a write.
- A successful read-back check proves that the bytes match; it does not prove that the image is bootable.

## Project status

**Early development.** Host validation and XEX build are automated. Real-console flashing, read-back verification under Aurora, and compatibility testing across other kernel builds remain hardware test tasks.

Made by **Khalil Xmodz™**.
