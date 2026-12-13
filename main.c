#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "image_rules.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"

enum {
    SUPPORTED_KERNEL_BUILD = 17559,
    USB_DEVICE_TYPE = 45,
    DEVICE_MOUNTED_OFFSET = 0x0C,
    DEVICE_TYPE_OFFSET = 0x1C,
    DEVICE_MOUNT_LOCK_OFFSET = 0x38,
    IOCTL_DISK_GET_DRIVE_GEOMETRY = 0x70000,
    IOCTL_DISK_GET_PARTITION_INFO = 0x74004,
    IRP_MJ_READ = 2,
    IRP_MJ_WRITE = 3,
    CHUNK_BYTES = 65536,
    PROGRESS_STEP_BYTES = 8 * 1024 * 1024,
    MAX_IMAGE_ENTRIES = 64,
    VISIBLE_ENTRIES = 18,
    PATH_BYTES = 256,
    NAME_BYTES = 96,
    HOLD_CONFIRM_MS = 3000,
    FILETIME_PER_MS = 10000,
    FRAME_TIMEOUT_MS = 5000,
    BACKGROUND_ARGB = 0xFF101827,
    TEXT_ARGB = 0xFFE6EDF7,
    MUTED_ARGB = 0xFF91A4BC,
    BLUE_ARGB = 0xFF55A9FF,
    GREEN_ARGB = 0xFF54D69A,
    YELLOW_ARGB = 0xFFFFC46B,
    RED_ARGB = 0xFFFF7777
};

typedef struct {
    char name[NAME_BYTES];
    bool directory;
    uint64_t bytes;
} ImageEntry;

typedef struct {
    const char *path;
    const char *label;
    uint32_t object;
    uint32_t sector_bytes;
    uint64_t sectors;
    uint64_t capacity_bytes;
} UsbDevice;

typedef enum {
    SCREEN_BROWSER,
    SCREEN_TARGET,
    SCREEN_CONFIRM,
    SCREEN_WRITING,
    SCREEN_DONE,
    SCREEN_UNSUPPORTED
} Screen;

static const char *const usb_paths[] = {
    "\\Device\\Mass0",
    "\\Device\\Mass1",
    "\\Device\\Mass2"
};
static const char *const usb_labels[] = {
    "USB 0",
    "USB 1",
    "USB 2"
};

static ImageEntry entries[MAX_IMAGE_ENTRIES];
static UsbDevice devices[3];
static size_t entry_count;
static size_t selected_entry;
static size_t entry_offset;
static size_t device_count;
static size_t selected_device;
static char current_directory[PATH_BYTES] = "hdd:/";
static char selected_image[PATH_BYTES];
static uint64_t selected_image_bytes;
static ImageBootInfo selected_boot_info;
static char selected_image_report[160] = "No image selected.";
static uint32_t screen_width;
static uint32_t screen_height;
static Screen screen = SCREEN_BROWSER;
static char result_message[180] = "Select an ISO or IMG from the internal HDD.";
static bool flash_succeeded;
static uint32_t last_io_status;

static void draw_at(uint32_t x, uint32_t y, uint32_t color, const char *format, ...)
    __attribute__((format(printf, 4, 5)));

static void draw_at(uint32_t x, uint32_t y, uint32_t color, const char *format, ...)
{
    char buffer[220];
    va_list arguments;

    va_start(arguments, format);
    (void)vsnprintf(buffer, sizeof(buffer), format, arguments);
    va_end(arguments);

    xsdk_text_draw((int32_t)x, (int32_t)y, 1, color, buffer);
}

static uint64_t system_time(void)
{
    uint64_t value = 0;
    KeQuerySystemTime(&value);
    return value;
}

static bool begin_frame(uint32_t *address)
{
    if (!NT_SUCCESS(xsdk_present_begin(address, FRAME_TIMEOUT_MS)))
        return false;

    xsdk_gpu_set_target(screen_width, screen_height);
    return true;
}

static void end_frame(uint32_t address)
{
    xsdk_gpu_resolve(address, screen_width, screen_height, BACKGROUND_ARGB);
    xsdk_present_end();
}

static void draw_header(const char *subtitle)
{
    draw_at(42, 26, BLUE_ARGB, "KIX X360 USB FLASHER");
    draw_at(42, 54, MUTED_ARGB, "%s", subtitle);
    draw_at(42, 84, MUTED_ARGB, "RAW IMAGE WRITER  |  ISO + IMG ONLY");
}

static void format_size(uint64_t bytes, char output[32])
{
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        (void)snprintf(output, 32, "%" PRIu64 " GiB", bytes / (1024ULL * 1024ULL * 1024ULL));
    } else {
        (void)snprintf(output, 32, "%" PRIu64 " MiB", bytes / (1024ULL * 1024ULL));
    }
}

static bool make_path(char output[PATH_BYTES], const char *folder, const char *name)
{
    const size_t length = strlen(folder);
    const char *separator = (length && folder[length - 1] == '/') ? "" : "/";
    const int written = snprintf(output, PATH_BYTES, "%s%s%s", folder, separator, name);
    return written > 0 && written < (int)PATH_BYTES;
}

static bool is_supported_file(const char *name)
{
    return image_kind_from_path(name) != IMAGE_KIND_UNSUPPORTED;
}

static int compare_entries(const void *left_pointer, const void *right_pointer)
{
    const ImageEntry *left = left_pointer;
    const ImageEntry *right = right_pointer;

    if (left->directory != right->directory)
        return left->directory ? -1 : 1;

    return strcasecmp(left->name, right->name);
}

static bool refresh_directory(void)
{
    DIR *directory = opendir(current_directory);
    struct dirent *entry;

    entry_count = 0;
    selected_entry = 0;
    entry_offset = 0;

    if (!directory) {
        (void)snprintf(result_message, sizeof(result_message),
            "Cannot open HDD folder (error %d). Check the HDD path.", errno);
        return false;
    }

    while ((entry = readdir(directory)) != NULL && entry_count < MAX_IMAGE_ENTRIES) {
        char path[PATH_BYTES];
        struct stat information;
        bool is_directory;

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        if (!make_path(path, current_directory, entry->d_name))
            continue;
        if (stat(path, &information) != 0)
            continue;

        is_directory = S_ISDIR(information.st_mode);
        if (!is_directory && !is_supported_file(entry->d_name))
            continue;

        const size_t name_length = strlen(entry->d_name);
        if (name_length >= sizeof(entries[entry_count].name))
            continue;

        memcpy(entries[entry_count].name, entry->d_name, name_length + 1);
        entries[entry_count].directory = is_directory;
        entries[entry_count].bytes = information.st_size > 0 ? (uint64_t)information.st_size : 0;
        ++entry_count;
    }

    (void)closedir(directory);
    qsort(entries, entry_count, sizeof(entries[0]), compare_entries);
    (void)snprintf(result_message, sizeof(result_message),
        "%u item(s). Only .iso and .img files are shown.", (unsigned)entry_count);
    return true;
}

static void move_to_parent(void)
{
    char *last_separator = strrchr(current_directory, '/');

    if (last_separator == current_directory + 4)
        current_directory[5] = '\0';
    else if (last_separator && last_separator > current_directory + 4)
        *last_separator = '\0';

    (void)refresh_directory();
}

static void keep_selection_visible(void)
{
    if (selected_entry < entry_offset)
        entry_offset = selected_entry;

    if (selected_entry >= entry_offset + VISIBLE_ENTRIES)
        entry_offset = selected_entry - VISIBLE_ENTRIES + 1;
}

static void render_browser(void)
{
    uint32_t address;
    if (!begin_frame(&address))
        return;

    draw_header("Choose an image stored on the Xbox internal HDD.");
    draw_at(42, 116, TEXT_ARGB, "Folder: %s", current_directory);
    draw_at(42, 144, MUTED_ARGB, "A: open/select   B: parent folder   X/START: refresh   BACK: exit");

    for (size_t row = 0; row < VISIBLE_ENTRIES; ++row) {
        const size_t index = entry_offset + row;
        const uint32_t y = 190 + (uint32_t)row * 24;

        if (index >= entry_count)
            break;

        const ImageEntry *item = &entries[index];
        const uint32_t color = index == selected_entry ? BLUE_ARGB : TEXT_ARGB;
        char size_text[32];

        if (item->directory) {
            draw_at(54, y, color, "%c [DIR]  %s", index == selected_entry ? '>' : ' ', item->name);
        } else {
            format_size(item->bytes, size_text);
            draw_at(54, y, color, "%c %-44s %s", index == selected_entry ? '>' : ' ', item->name, size_text);
        }
    }

    if (entry_count == 0)
        draw_at(54, 210, YELLOW_ARGB, "No folders or ISO/IMG files found in this directory.");

    draw_at(42, 634, MUTED_ARGB, "%s", result_message);
    draw_at(42, 674, BLUE_ARGB, "Tip: copy images to the HDD with Aurora FTP, then browse to them here.");
    end_frame(address);
}

static void release_devices(void)
{
    for (size_t i = 0; i < device_count; ++i) {
        if (devices[i].object) {
            (void)ObDereferenceObject(devices[i].object);
            devices[i].object = 0;
        }
    }
    device_count = 0;
}

static ANSI_STRING device_name(const char *path)
{
    ANSI_STRING name;
    name.length = (uint16_t)strlen(path);
    name.maximum_length = (uint16_t)(name.length + 1);
    name.pointer = path;
    return name;
}

static bool probe_usb_device(size_t index, UsbDevice *device)
{
    const ANSI_STRING name = device_name(usb_paths[index]);
    uint32_t object = 0;
    uint32_t geometry[2] = {0, 0};
    uint32_t partition[4] = {0, 0, 0, 0};
    NTSTATUS status;

    status = ObReferenceObjectByName(&name, 0, IoDeviceObjectType, NULL, &object);
    if (!NT_SUCCESS(status) || !object)
        return false;

    if (*(volatile const uint8_t *)(uintptr_t)(object + DEVICE_TYPE_OFFSET) != USB_DEVICE_TYPE) {
        (void)ObDereferenceObject(object);
        return false;
    }

    status = IoSynchronousDeviceIoControlRequest(
        IOCTL_DISK_GET_DRIVE_GEOMETRY, object, NULL, 0, geometry, sizeof(geometry), NULL);

    if (!NT_SUCCESS(status) || geometry[1] < 512 || geometry[1] > 4096 ||
        (geometry[1] & (geometry[1] - 1)) != 0 || geometry[0] == 0) {
        (void)ObDereferenceObject(object);
        return false;
    }

    device->sectors = geometry[0];
    if (NT_SUCCESS(IoSynchronousDeviceIoControlRequest(
            IOCTL_DISK_GET_PARTITION_INFO, object, NULL, 0, partition, sizeof(partition), NULL)) &&
        (partition[2] != 0 || partition[3] != 0)) {
        device->sectors = ((uint64_t)partition[2] << 32 | partition[3]) / geometry[1];
    }

    if (device->sectors == 0 || device->sectors > UINT64_MAX / geometry[1]) {
        (void)ObDereferenceObject(object);
        return false;
    }

    device->path = usb_paths[index];
    device->label = usb_labels[index];
    device->object = object;
    device->sector_bytes = geometry[1];
    device->capacity_bytes = device->sectors * device->sector_bytes;

    xsdk_log_write("USB probe %s: %" PRIu64 " bytes, sector %u",
        device->path, device->capacity_bytes, device->sector_bytes);
    return true;
}

static void scan_usb_devices(void)
{
    release_devices();

    for (size_t i = 0; i < 3; ++i) {
        UsbDevice candidate = {0};
        if (probe_usb_device(i, &candidate))
            devices[device_count++] = candidate;
    }

    selected_device = 0;
    if (device_count == 0) {
        (void)snprintf(result_message, sizeof(result_message),
            "No USB mass-storage device with media detected. Connect a USB stick and refresh.");
    }
}

static void render_targets(void)
{
    uint32_t address;
    if (!begin_frame(&address))
        return;

    draw_header("Select the external USB device to overwrite.");
    draw_at(42, 124, YELLOW_ARGB, "Only external USB ports are targets. The internal HDD is never a target.");
    draw_at(42, 154, MUTED_ARGB, "A: choose   B: back to image   X: rescan USB   BACK: exit");

    for (size_t i = 0; i < device_count; ++i) {
        char capacity[32];
        format_size(devices[i].capacity_bytes, capacity);
        draw_at(58, 226 + (uint32_t)i * 52,
            i == selected_device ? BLUE_ARGB : TEXT_ARGB,
            "%c %-12s %s   (%u-byte sectors)",
            i == selected_device ? '>' : ' ',
            devices[i].label,
            capacity,
            devices[i].sector_bytes);
    }

    if (device_count == 0)
        draw_at(58, 228, YELLOW_ARGB, "No compatible USB mass-storage device found.");

    draw_at(42, 540, TEXT_ARGB, "Selected image: %s", selected_image);
    draw_at(42, 574, MUTED_ARGB, "Image size: %" PRIu64 " bytes", selected_image_bytes);
    draw_at(42, 610, GREEN_ARGB, "%s", selected_image_report);
    draw_at(42, 646, YELLOW_ARGB, "%s", result_message);
    end_frame(address);
}

static bool take_usb_device(UsbDevice *device)
{
    const ANSI_STRING name = device_name(device->path);
    void *const mount_lock = (void *)(uintptr_t)(device->object + DEVICE_MOUNT_LOCK_OFFSET);

    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        const NTSTATUS dismount_status = IoDismountVolumeByName(&name);
        const NTSTATUS wait_status = KeWaitForSingleObject(mount_lock, 0, KERNEL_MODE, 0, NULL);

        xsdk_log_write("%s dismount=0x%08X wait=0x%08X",
            device->path, (unsigned)dismount_status, (unsigned)wait_status);

        if (!NT_SUCCESS(wait_status))
            return false;

        if (*(volatile const uint32_t *)(uintptr_t)(device->object + DEVICE_MOUNTED_OFFSET) == 0)
            return true;

        (void)KeSetEvent(mount_lock, 0, 0);
    }

    return false;
}

static void release_usb_device(UsbDevice *device)
{
    void *const mount_lock = (void *)(uintptr_t)(device->object + DEVICE_MOUNT_LOCK_OFFSET);
    (void)KeSetEvent(mount_lock, 0, 0);
}

static bool read_exact(int descriptor, uint8_t *buffer, uint32_t bytes)
{
    uint32_t completed = 0;

    while (completed < bytes) {
        const ssize_t count = read(descriptor, buffer + completed, bytes - completed);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return false;
        completed += (uint32_t)count;
    }

    return true;
}

static bool inspect_image_file(const char *path, uint64_t expected_bytes, ImageBootInfo *info)
{
    int descriptor = -1;
    struct stat information;
    uint8_t mbr[512];
    ImageBootStatus status;

    descriptor = open(path, O_RDONLY);
    if (descriptor < 0) {
        (void)snprintf(result_message, sizeof(result_message),
            "Cannot open image for boot-layout check (error %d).", errno);
        return false;
    }

    if (fstat(descriptor, &information) != 0 || !S_ISREG(information.st_mode) ||
        information.st_size <= 0 || (uint64_t)information.st_size != expected_bytes) {
        (void)snprintf(result_message, sizeof(result_message),
            "Image changed or its file information is invalid. Refresh the HDD folder.");
        (void)close(descriptor);
        return false;
    }

    if (!read_exact(descriptor, mbr, sizeof(mbr))) {
        (void)snprintf(result_message, sizeof(result_message),
            "Could not read the first 512 bytes of the image (error %d).", errno);
        (void)close(descriptor);
        return false;
    }
    (void)close(descriptor);

    status = image_inspect_mbr(mbr, expected_bytes, info);
    if (status != IMAGE_BOOT_OK) {
        (void)snprintf(result_message, sizeof(result_message),
            "Not a Legacy-BIOS USB disk image: %s", image_boot_status_message(status));
        (void)snprintf(selected_image_report, sizeof(selected_image_report),
            "Boot-layout check failed: %s", image_boot_status_message(status));
        return false;
    }

    (void)snprintf(selected_image_report, sizeof(selected_image_report),
        "Active %s partition: LBA %u, %u sectors. MBR structure OK.",
        image_boot_kind_name(info->kind), info->partition_start_lba, info->partition_sectors);
    (void)snprintf(result_message, sizeof(result_message),
        "Legacy-BIOS disk layout passed the structural check. Actual boot still depends on the BIOS.");
    return true;
}

static void render_progress(uint64_t completed, uint64_t total, const char *phase)
{
    uint32_t address;
    if (!begin_frame(&address))
        return;

    const uint64_t percent = total ? (completed * 100ULL) / total : 0;
    char completed_text[32];
    char total_text[32];

    format_size(completed, completed_text);
    format_size(total, total_text);

    draw_header("Do not remove the USB device or power off the console.");
    draw_at(42, 174, YELLOW_ARGB, "%s", phase);
    draw_at(42, 228, TEXT_ARGB, "Progress: %" PRIu64 "%%", percent);
    draw_at(42, 266, TEXT_ARGB, "%s / %s", completed_text, total_text);
    draw_at(42, 330, MUTED_ARGB, "Every written chunk is read back and compared.");
    end_frame(address);
}

static bool flash_raw_image(UsbDevice *device, const char *image_path, uint64_t expected_bytes)
{
    int descriptor = -1;
    struct stat information;
    uint8_t *write_buffer = NULL;
    uint8_t *verify_buffer = NULL;
    bool locked = false;
    bool success = false;
    uint64_t completed = 0;
    uint64_t last_progress = 0;

    if (strncmp(image_path, "hdd:/", 5) != 0) {
        (void)snprintf(result_message, sizeof(result_message),
            "Safety check failed: the source image must be on the internal HDD.");
        goto cleanup;
    }

    descriptor = open(image_path, O_RDONLY);
    if (descriptor < 0) {
        (void)snprintf(result_message, sizeof(result_message),
            "Cannot open image from internal HDD (error %d).", errno);
        goto cleanup;
    }

    if (fstat(descriptor, &information) != 0 || !S_ISREG(information.st_mode) || information.st_size <= 0) {
        (void)snprintf(result_message, sizeof(result_message), "Image file information is invalid.");
        goto cleanup;
    }

    expected_bytes = (uint64_t)information.st_size;
    if (image_kind_from_path(image_path) == IMAGE_KIND_UNSUPPORTED) {
        (void)snprintf(result_message, sizeof(result_message), "Only .iso and .img files are accepted.");
        goto cleanup;
    }

    if (!inspect_image_file(image_path, expected_bytes, &selected_boot_info))
        goto cleanup;

    if (!image_size_is_compatible(expected_bytes, device->capacity_bytes, device->sector_bytes)) {
        (void)snprintf(result_message, sizeof(result_message),
            "Image type, size, or sector alignment is not compatible with this USB device.");
        goto cleanup;
    }

    write_buffer = MmAllocatePhysicalMemoryEx(0, CHUNK_BYTES, PAGE_READWRITE, 0, UINT32_MAX, 0);
    verify_buffer = MmAllocatePhysicalMemoryEx(0, CHUNK_BYTES, PAGE_READWRITE, 0, UINT32_MAX, 0);
    if (!write_buffer || !verify_buffer) {
        (void)snprintf(result_message, sizeof(result_message), "Could not allocate the 64 KiB transfer buffers.");
        goto cleanup;
    }

    render_progress(0, expected_bytes, "Preparing USB device...");
    locked = take_usb_device(device);
    if (!locked) {
        (void)snprintf(result_message, sizeof(result_message),
            "Could not safely dismount or lock this USB device. No image data was written.");
        goto cleanup;
    }

    xsdk_log_write("Starting raw flash: %s -> %s (%" PRIu64 " bytes)",
        image_path, device->path, expected_bytes);

    while (completed < expected_bytes) {
        const uint64_t remaining = expected_bytes - completed;
        const uint32_t chunk = remaining < CHUNK_BYTES ? (uint32_t)remaining : CHUNK_BYTES;
        uint64_t offset = completed;
        NTSTATUS io_status;

        if (!read_exact(descriptor, write_buffer, chunk)) {
            (void)snprintf(result_message, sizeof(result_message),
                "Image read failed at byte %" PRIu64 " (error %d).", completed, errno);
            goto cleanup;
        }

        io_status = IoSynchronousFsdRequest(IRP_MJ_WRITE, device->object, write_buffer, chunk, &offset);
        last_io_status = (uint32_t)io_status;
        if (!NT_SUCCESS(io_status)) {
            (void)snprintf(result_message, sizeof(result_message),
                "USB write failed at byte %" PRIu64 " (status 0x%08X).", completed, (unsigned)io_status);
            goto cleanup;
        }

        offset = completed;
        io_status = IoSynchronousFsdRequest(IRP_MJ_READ, device->object, verify_buffer, chunk, &offset);
        last_io_status = (uint32_t)io_status;
        if (!NT_SUCCESS(io_status) || memcmp(write_buffer, verify_buffer, chunk) != 0) {
            (void)snprintf(result_message, sizeof(result_message),
                "Read-back verification failed at byte %" PRIu64 " (status 0x%08X).",
                completed, (unsigned)io_status);
            goto cleanup;
        }

        completed += chunk;
        if (completed == expected_bytes || completed - last_progress >= PROGRESS_STEP_BYTES) {
            render_progress(completed, expected_bytes, "Writing and verifying raw image...");
            last_progress = completed;
        }
    }

    success = true;
    flash_succeeded = true;
    (void)snprintf(result_message, sizeof(result_message),
        "SUCCESS: %" PRIu64 " bytes written and read-back verified.", completed);
    xsdk_log_write("Raw flash verified: %" PRIu64 " bytes to %s", completed, device->path);

cleanup:
    if (locked)
        release_usb_device(device);
    if (write_buffer)
        MmFreePhysicalMemory(0, write_buffer);
    if (verify_buffer)
        MmFreePhysicalMemory(0, verify_buffer);
    if (descriptor >= 0)
        (void)close(descriptor);

    if (!success) {
        flash_succeeded = false;
        xsdk_log_write("Raw flash failed at %" PRIu64 " bytes; status 0x%08X",
            completed, (unsigned)last_io_status);
    }

    return success;
}

static void render_confirmation(uint32_t held_ms)
{
    uint32_t address;
    if (!begin_frame(&address))
        return;

    draw_header("Final confirmation required.");
    draw_at(42, 140, RED_ARGB, "WARNING: ALL DATA ON THE SELECTED USB DEVICE WILL BE DESTROYED.");
    draw_at(42, 196, TEXT_ARGB, "Image: %s", selected_image);
    draw_at(42, 230, TEXT_ARGB, "Image bytes: %" PRIu64, selected_image_bytes);
    draw_at(42, 264, TEXT_ARGB, "Target: %s", devices[selected_device].label);
    draw_at(42, 298, TEXT_ARGB, "Target capacity: %" PRIu64 " bytes", devices[selected_device].capacity_bytes);
    draw_at(42, 348, GREEN_ARGB, "%s", selected_image_report);
    draw_at(42, 382, YELLOW_ARGB, "The image is copied raw from byte 0. No ISO conversion is performed.");
    draw_at(42, 420, MUTED_ARGB, "MBR validation is structural only; it cannot guarantee this PC will boot.");
    draw_at(42, 454, MUTED_ARGB, "Hold A for 3 seconds to start. Release to cancel the timer. B goes back.");

    if (held_ms != 0)
        draw_at(42, 466, RED_ARGB, "Confirmation: %u / 3000 ms", held_ms);

    draw_at(42, 630, MUTED_ARGB, "The internal HDD is source-only; only Mass0, Mass1 or Mass2 can be targets.");
    end_frame(address);
}

static void render_done(void)
{
    uint32_t address;
    if (!begin_frame(&address))
        return;

    draw_header("Flash operation finished.");
    draw_at(42, 190, flash_succeeded ? GREEN_ARGB : RED_ARGB,
        "%s", flash_succeeded ? "IMAGE WRITTEN AND VERIFIED" : "FLASH FAILED");
    draw_at(42, 244, TEXT_ARGB, "%s", result_message);
    draw_at(42, 330, MUTED_ARGB, "The USB may contain a partial image if the operation failed.");
    draw_at(42, 374, MUTED_ARGB, "Do not boot from a failed or unverified flash.");
    draw_at(42, 660, BLUE_ARGB, "Press BACK to exit.");
    end_frame(address);
}

static void render_unsupported(void)
{
    uint32_t address;
    if (!begin_frame(&address))
        return;

    draw_header("Safe mode - raw writing disabled.");
    draw_at(42, 180, RED_ARGB, "UNSUPPORTED XBOX KERNEL BUILD");
    draw_at(42, 232, TEXT_ARGB, "This first raw writer supports kernel build 17559 only.");
    draw_at(42, 276, MUTED_ARGB, "The low-level USB device layout is version-specific.");
    draw_at(42, 320, MUTED_ARGB, "No USB device is opened, dismounted or modified on this screen.");
    draw_at(42, 660, BLUE_ARGB, "Press BACK to exit.");
    end_frame(address);
}

static void handle_browser_input(uint16_t pressed)
{
    if ((pressed & INPUT_GAMEPAD_X) || (pressed & INPUT_GAMEPAD_START)) {
        (void)refresh_directory();
        return;
    }

    if (pressed & INPUT_GAMEPAD_B) {
        move_to_parent();
        return;
    }

    if (pressed & INPUT_GAMEPAD_DPAD_UP) {
        if (selected_entry > 0)
            --selected_entry;
        keep_selection_visible();
    }

    if (pressed & INPUT_GAMEPAD_DPAD_DOWN) {
        if (selected_entry + 1 < entry_count)
            ++selected_entry;
        keep_selection_visible();
    }

    if ((pressed & INPUT_GAMEPAD_A) && selected_entry < entry_count) {
        const ImageEntry *item = &entries[selected_entry];
        char path[PATH_BYTES];

        if (!make_path(path, current_directory, item->name)) {
            (void)snprintf(result_message, sizeof(result_message), "Path is too long.");
            return;
        }

        if (item->directory) {
            (void)snprintf(current_directory, sizeof(current_directory), "%s", path);
            (void)refresh_directory();
            return;
        }

        if (!is_supported_file(item->name)) {
            (void)snprintf(result_message, sizeof(result_message), "Only .iso and .img are accepted.");
            return;
        }

        (void)snprintf(selected_image, sizeof(selected_image), "%s", path);
        selected_image_bytes = item->bytes;
        if (!inspect_image_file(selected_image, selected_image_bytes, &selected_boot_info))
            return;
        scan_usb_devices();
        screen = SCREEN_TARGET;
    }
}

static void handle_target_input(uint16_t pressed)
{
    if (pressed & INPUT_GAMEPAD_B) {
        screen = SCREEN_BROWSER;
        return;
    }

    if (pressed & INPUT_GAMEPAD_X) {
        scan_usb_devices();
        return;
    }

    if (pressed & INPUT_GAMEPAD_DPAD_UP) {
        if (selected_device > 0)
            --selected_device;
    }

    if (pressed & INPUT_GAMEPAD_DPAD_DOWN) {
        if (selected_device + 1 < device_count)
            ++selected_device;
    }

    if ((pressed & INPUT_GAMEPAD_A) && device_count > 0) {
        UsbDevice *device = &devices[selected_device];
        if (!image_size_is_compatible(
                selected_image_bytes, device->capacity_bytes, device->sector_bytes)) {
            (void)snprintf(result_message, sizeof(result_message),
                "Image must fit the target and be aligned to %u-byte sectors.", device->sector_bytes);
            return;
        }

        screen = SCREEN_CONFIRM;
        (void)snprintf(result_message, sizeof(result_message), "Review the destructive-write warning.");
    }
}

int main(void)
{
    uint16_t previous_buttons = 0;
    uint64_t hold_started = 0;
    uint32_t held_ms = 0;
    NTSTATUS status;

    (void)xsdk_splash_show(800);

    status = xsdk_gpu_open();
    if (!NT_SUCCESS(status))
        return 1;

    status = xsdk_text_open();
    if (!NT_SUCCESS(status)) {
        (void)xsdk_gpu_close();
        return 1;
    }

    status = xsdk_present_open(XSDK_DISPLAY_720P, 3, 1, &screen_width, &screen_height);
    if (!NT_SUCCESS(status)) {
        xsdk_text_close();
        (void)xsdk_gpu_close();
        return 1;
    }

    if (!XboxKrnlVersion || XboxKrnlVersion->build != SUPPORTED_KERNEL_BUILD) {
        screen = SCREEN_UNSUPPORTED;
        while (true) {
            INPUT_STATE input = {0};
            (void)XamInputGetState(0, 0, &input);
            if (input.gamepad.buttons & INPUT_GAMEPAD_BACK)
                break;
            render_unsupported();
        }
        goto shutdown;
    }

    (void)refresh_directory();
    scan_usb_devices();
    xsdk_log_write("KIX X360 USB Flasher started on kernel build %u.", XboxKrnlVersion->build);

    while (true) {
        INPUT_STATE input = {0};
        const uint16_t buttons = XamInputGetState(0, 0, &input) == ERROR_SUCCESS
            ? input.gamepad.buttons : 0;
        const uint16_t pressed = buttons & (uint16_t)~previous_buttons;
        previous_buttons = buttons;

        if (buttons & INPUT_GAMEPAD_BACK)
            break;

        switch (screen) {
        case SCREEN_BROWSER:
            handle_browser_input(pressed);
            render_browser();
            break;

        case SCREEN_TARGET:
            handle_target_input(pressed);
            render_targets();
            break;

        case SCREEN_CONFIRM:
            if (pressed & INPUT_GAMEPAD_B) {
                hold_started = 0;
                held_ms = 0;
                screen = SCREEN_TARGET;
                break;
            }

            if (buttons & INPUT_GAMEPAD_A) {
                if (hold_started == 0)
                    hold_started = system_time();

                held_ms = (uint32_t)((system_time() - hold_started) / FILETIME_PER_MS);
                if (held_ms >= HOLD_CONFIRM_MS) {
                    screen = SCREEN_WRITING;
                    (void)snprintf(result_message, sizeof(result_message), "Writing and verifying image...");
                    (void)flash_raw_image(&devices[selected_device], selected_image, selected_image_bytes);
                    screen = SCREEN_DONE;
                    hold_started = 0;
                    held_ms = 0;
                }
            } else {
                hold_started = 0;
                held_ms = 0;
            }

            if (screen == SCREEN_CONFIRM)
                render_confirmation(held_ms);
            break;

        case SCREEN_WRITING:
            render_progress(0, selected_image_bytes, "Starting raw write...");
            break;

        case SCREEN_DONE:
            render_done();
            break;

        case SCREEN_UNSUPPORTED:
            render_unsupported();
            break;
        }
    }

shutdown:
    release_devices();
    xsdk_present_close();
    xsdk_text_close();
    (void)xsdk_gpu_close();
    return 0;
}
