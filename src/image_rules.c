#include "image_rules.h"

#include <string.h>

static char ascii_lower(char value)
{
    if (value >= 'A' && value <= 'Z')
        return (char)(value - 'A' + 'a');
    return value;
}

static int ends_with_case_insensitive(const char *path, const char *suffix)
{
    const size_t path_length = strlen(path);
    const size_t suffix_length = strlen(suffix);

    if (path_length < suffix_length)
        return 0;

    path += path_length - suffix_length;
    while (*suffix) {
        if (ascii_lower(*path++) != ascii_lower(*suffix++))
            return 0;
    }
    return 1;
}

ImageKind image_kind_from_path(const char *path)
{
    if (!path || !path[0])
        return IMAGE_KIND_UNSUPPORTED;

    if (ends_with_case_insensitive(path, ".iso"))
        return IMAGE_KIND_ISO;
    if (ends_with_case_insensitive(path, ".img"))
        return IMAGE_KIND_IMG;

    return IMAGE_KIND_UNSUPPORTED;
}

int image_size_is_compatible(uint64_t image_bytes, uint64_t target_bytes, uint32_t sector_bytes)
{
    if (image_bytes == 0 || target_bytes == 0 || image_bytes > target_bytes)
        return 0;

    if (sector_bytes < 512 || sector_bytes > 4096)
        return 0;

    if ((sector_bytes & (sector_bytes - 1)) != 0)
        return 0;

    return image_bytes % sector_bytes == 0;
}

static uint32_t read_le32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
        ((uint32_t)bytes[1] << 8) |
        ((uint32_t)bytes[2] << 16) |
        ((uint32_t)bytes[3] << 24);
}

static ImageBootKind partition_kind(uint8_t type)
{
    switch (type) {
    case 0x01:
        return IMAGE_BOOT_FAT12;
    case 0x04:
    case 0x06:
    case 0x0E:
        return IMAGE_BOOT_FAT16;
    case 0x0B:
    case 0x0C:
        return IMAGE_BOOT_FAT32;
    case 0x07:
        return IMAGE_BOOT_NTFS;
    default:
        return IMAGE_BOOT_INVALID;
    }
}

ImageBootStatus image_inspect_mbr(const uint8_t mbr[512], uint64_t image_bytes, ImageBootInfo *info)
{
    unsigned active_count = 0;
    unsigned active_index = 0;
    int has_boot_code = 0;
    uint64_t total_sectors;

    if (info) {
        info->kind = IMAGE_BOOT_INVALID;
        info->partition_start_lba = 0;
        info->partition_sectors = 0;
    }

    if (!mbr || image_bytes < 512 || (image_bytes % 512) != 0)
        return IMAGE_BOOT_BAD_SIZE;

    if (mbr[510] != 0x55 || mbr[511] != 0xAA)
        return IMAGE_BOOT_BAD_SIGNATURE;

    for (unsigned i = 0; i < 440; ++i) {
        if (mbr[i] != 0) {
            has_boot_code = 1;
            break;
        }
    }
    if (!has_boot_code)
        return IMAGE_BOOT_NO_BOOT_CODE;

    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t *entry = &mbr[446 + i * 16];
        if (entry[0] == 0x80) {
            active_index = i;
            ++active_count;
        } else if (entry[0] != 0x00) {
            return IMAGE_BOOT_UNSUPPORTED_PARTITION;
        }
    }

    if (active_count == 0)
        return IMAGE_BOOT_NO_ACTIVE_PARTITION;
    if (active_count != 1)
        return IMAGE_BOOT_MULTIPLE_ACTIVE_PARTITIONS;

    {
        const uint8_t *entry = &mbr[446 + active_index * 16];
        const uint8_t type = entry[4];
        const uint32_t start = read_le32(&entry[8]);
        const uint32_t sectors = read_le32(&entry[12]);
        const ImageBootKind kind = partition_kind(type);

        if (kind == IMAGE_BOOT_INVALID)
            return IMAGE_BOOT_UNSUPPORTED_PARTITION;

        total_sectors = image_bytes / 512;
        if (start == 0 || sectors == 0 || (uint64_t)start >= total_sectors ||
            (uint64_t)sectors > total_sectors - start)
            return IMAGE_BOOT_PARTITION_OUT_OF_RANGE;

        if (info) {
            info->kind = kind;
            info->partition_start_lba = start;
            info->partition_sectors = sectors;
        }
    }

    return IMAGE_BOOT_OK;
}

const char *image_boot_kind_name(ImageBootKind kind)
{
    switch (kind) {
    case IMAGE_BOOT_FAT12:
        return "FAT12";
    case IMAGE_BOOT_FAT16:
        return "FAT16";
    case IMAGE_BOOT_FAT32:
        return "FAT32";
    case IMAGE_BOOT_NTFS:
        return "NTFS";
    default:
        return "unknown";
    }
}

const char *image_boot_status_message(ImageBootStatus status)
{
    switch (status) {
    case IMAGE_BOOT_OK:
        return "Legacy-BIOS MBR structure validated.";
    case IMAGE_BOOT_BAD_SIZE:
        return "Image is smaller than one sector or is not 512-byte aligned.";
    case IMAGE_BOOT_BAD_SIGNATURE:
        return "No 0x55AA MBR signature. A normal Windows CD ISO is not a USB-HDD image.";
    case IMAGE_BOOT_NO_BOOT_CODE:
        return "The MBR boot-code area is empty; the disk image is not bootable as a BIOS hard disk.";
    case IMAGE_BOOT_NO_ACTIVE_PARTITION:
        return "The MBR has no active primary partition.";
    case IMAGE_BOOT_MULTIPLE_ACTIVE_PARTITIONS:
        return "The MBR has more than one active primary partition.";
    case IMAGE_BOOT_UNSUPPORTED_PARTITION:
        return "The active partition is not FAT12, FAT16, FAT32 or NTFS.";
    case IMAGE_BOOT_PARTITION_OUT_OF_RANGE:
        return "The active partition extends beyond the image file.";
    default:
        return "Unknown boot-layout validation error.";
    }
}
