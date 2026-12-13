#include "image_rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
static unsigned failures;

static void check(const char *name, int condition)
{
    ++checks;
    if (!condition) {
        ++failures;
        fprintf(stderr, "FAIL: %s\n", name);
    }
}

static void write_le32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static void make_mbr(uint8_t mbr[512], uint8_t partition_type, uint32_t start, uint32_t sectors)
{
    memset(mbr, 0, 512);
    mbr[0] = 0xEB;
    mbr[1] = 0x3C;
    mbr[2] = 0x90;
    mbr[3] = 0x4B;
    mbr[4] = 0x49;
    mbr[5] = 0x58;
    mbr[446] = 0x80;
    mbr[450] = partition_type;
    write_le32(&mbr[454], start);
    write_le32(&mbr[458], sectors);
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
}

int main(void)
{
    uint8_t mbr[512];
    ImageBootInfo info;

    check("lowercase ISO", image_kind_from_path("system.iso") == IMAGE_KIND_ISO);
    check("uppercase ISO", image_kind_from_path("SYSTEM.ISO") == IMAGE_KIND_ISO);
    check("mixed case IMG", image_kind_from_path("Disk.ImG") == IMAGE_KIND_IMG);
    check("ISO in path", image_kind_from_path("hdd:/images/os.iso") == IMAGE_KIND_ISO);
    check("reject BIN", image_kind_from_path("disk.bin") == IMAGE_KIND_UNSUPPORTED);
    check("reject compressed image", image_kind_from_path("disk.img.gz") == IMAGE_KIND_UNSUPPORTED);
    check("reject ZIP", image_kind_from_path("disk.zip") == IMAGE_KIND_UNSUPPORTED);
    check("reject null path", image_kind_from_path(NULL) == IMAGE_KIND_UNSUPPORTED);
    check("reject empty path", image_kind_from_path("") == IMAGE_KIND_UNSUPPORTED);

    check("512-byte sectors", image_size_is_compatible(1024, 4096, 512));
    check("4K sectors", image_size_is_compatible(4096, 8192, 4096));
    check("reject empty image", !image_size_is_compatible(0, 4096, 512));
    check("reject image larger than target", !image_size_is_compatible(8192, 4096, 512));
    check("reject non-sector aligned image", !image_size_is_compatible(513, 4096, 512));
    check("reject invalid sector size", !image_size_is_compatible(4096, 8192, 1000));

    make_mbr(mbr, 0x06, 63, 1000);
    check("recognize active FAT16 MBR", image_inspect_mbr(mbr, 2048ULL * 512, &info) == IMAGE_BOOT_OK);
    check("FAT16 metadata", info.kind == IMAGE_BOOT_FAT16 && info.partition_start_lba == 63 &&
        info.partition_sectors == 1000);

    make_mbr(mbr, 0x0C, 2048, 2000);
    check("recognize active FAT32 MBR", image_inspect_mbr(mbr, 4096ULL * 512, &info) == IMAGE_BOOT_OK);
    check("FAT32 label", strcmp(image_boot_kind_name(info.kind), "FAT32") == 0);

    make_mbr(mbr, 0x07, 2048, 2000);
    check("recognize active NTFS MBR", image_inspect_mbr(mbr, 4096ULL * 512, &info) == IMAGE_BOOT_OK);

    make_mbr(mbr, 0x06, 63, 1000);
    mbr[511] = 0;
    check("reject missing MBR signature", image_inspect_mbr(mbr, 2048ULL * 512, &info) ==
        IMAGE_BOOT_BAD_SIGNATURE);

    make_mbr(mbr, 0x06, 63, 1000);
    mbr[446] = 0;
    check("reject no active partition", image_inspect_mbr(mbr, 2048ULL * 512, &info) ==
        IMAGE_BOOT_NO_ACTIVE_PARTITION);

    make_mbr(mbr, 0x06, 63, 1000);
    mbr[462] = 0x80;
    mbr[466] = 0x06;
    write_le32(&mbr[470], 1200);
    write_le32(&mbr[474], 100);
    check("reject multiple active partitions", image_inspect_mbr(mbr, 2048ULL * 512, &info) ==
        IMAGE_BOOT_MULTIPLE_ACTIVE_PARTITIONS);

    make_mbr(mbr, 0x83, 63, 1000);
    check("reject Linux partition for Windows legacy profile", image_inspect_mbr(mbr, 2048ULL * 512, &info) ==
        IMAGE_BOOT_UNSUPPORTED_PARTITION);

    make_mbr(mbr, 0x06, 1900, 500);
    check("reject partition outside image", image_inspect_mbr(mbr, 2048ULL * 512, &info) ==
        IMAGE_BOOT_PARTITION_OUT_OF_RANGE);

    make_mbr(mbr, 0x06, 63, 1000);
    memset(mbr, 0, 446);
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    check("reject MBR with no boot code", image_inspect_mbr(mbr, 2048ULL * 512, &info) ==
        IMAGE_BOOT_NO_BOOT_CODE);
    check("reject unaligned image size", image_inspect_mbr(mbr, 2048ULL * 512 + 1, &info) ==
        IMAGE_BOOT_BAD_SIZE);

    printf("%u checks, %u failures\n", checks, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
