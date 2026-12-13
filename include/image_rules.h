#ifndef KIX_IMAGE_RULES_H
#define KIX_IMAGE_RULES_H

#include <stdint.h>

typedef enum {
    IMAGE_KIND_UNSUPPORTED = 0,
    IMAGE_KIND_ISO,
    IMAGE_KIND_IMG
} ImageKind;

typedef enum {
    IMAGE_BOOT_INVALID = 0,
    IMAGE_BOOT_FAT12,
    IMAGE_BOOT_FAT16,
    IMAGE_BOOT_FAT32,
    IMAGE_BOOT_NTFS
} ImageBootKind;

typedef enum {
    IMAGE_BOOT_OK = 0,
    IMAGE_BOOT_BAD_SIZE,
    IMAGE_BOOT_BAD_SIGNATURE,
    IMAGE_BOOT_NO_BOOT_CODE,
    IMAGE_BOOT_NO_ACTIVE_PARTITION,
    IMAGE_BOOT_MULTIPLE_ACTIVE_PARTITIONS,
    IMAGE_BOOT_UNSUPPORTED_PARTITION,
    IMAGE_BOOT_PARTITION_OUT_OF_RANGE
} ImageBootStatus;

/* MBR partition metadata for a legacy-BIOS USB disk image. */
typedef struct {
    ImageBootKind kind;
    uint32_t partition_start_lba;
    uint32_t partition_sectors;
} ImageBootInfo;

/* Accepts only the final .iso or .img extension, without case sensitivity. */
ImageKind image_kind_from_path(const char *path);

/* A valid raw image is non-empty, sector-aligned and no larger than the target. */
int image_size_is_compatible(uint64_t image_bytes, uint64_t target_bytes, uint32_t sector_bytes);

/*
 * Checks the image's first 512-byte MBR sector for a boot-code area, the 0x55AA
 * signature, exactly one active primary partition, a supported DOS/Windows
 * filesystem type, and partition bounds that fit inside the image.
 * This is a structural check; it cannot prove that firmware will boot the media.
 */
ImageBootStatus image_inspect_mbr(const uint8_t mbr[512], uint64_t image_bytes, ImageBootInfo *info);
const char *image_boot_kind_name(ImageBootKind kind);
const char *image_boot_status_message(ImageBootStatus status);

#endif
