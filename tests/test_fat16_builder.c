#include "fat16_builder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOCK_SECTORS 4096U
#define MOCK_DISK_SECTORS 4000000ULL

typedef struct {
    uint8_t *bytes;
    unsigned writes;
    unsigned reads;
} MockDisk;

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

static int mock_read(void *context, uint64_t lba, uint32_t count, uint8_t *sectors)
{
    MockDisk *disk = context;
    if (lba > MOCK_SECTORS || count > MOCK_SECTORS - lba)
        return 0;
    memcpy(sectors, disk->bytes + (size_t)lba * 512U, (size_t)count * 512U);
    ++disk->reads;
    return 1;
}

static int mock_write(void *context, uint64_t lba, uint32_t count, const uint8_t *sectors)
{
    MockDisk *disk = context;
    if (lba > MOCK_SECTORS || count > MOCK_SECTORS - lba)
        return 0;
    memcpy(disk->bytes + (size_t)lba * 512U, sectors, (size_t)count * 512U);
    ++disk->writes;
    return 1;
}

static int memory_source(void *context, uint64_t offset, void *buffer, uint32_t bytes)
{
    const char *source = context;
    const size_t length = strlen(source);
    if (offset > length || bytes > length - offset)
        return 0;
    memcpy(buffer, source + offset, bytes);
    return 1;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

int main(void)
{
    MockDisk disk;
    Fat16BlockDevice device;
    Fat16Volume volume;
    Fat16Directory windows_dir;
    uint8_t dos_boot[512] = {0};
    uint8_t mbr_code[446] = {0};
    uint8_t name[11];

    disk.bytes = calloc(MOCK_SECTORS, 512U);
    disk.writes = disk.reads = 0;
    check("allocate sparse test disk", disk.bytes != NULL);
    if (!disk.bytes)
        return EXIT_FAILURE;

    dos_boot[0] = 0xEB;
    dos_boot[1] = 0x3C;
    dos_boot[2] = 0x90;
    dos_boot[510] = 0x55;
    dos_boot[511] = 0xAA;
    mbr_code[0] = 0xFA;

    device.context = &disk;
    device.read_sectors = mock_read;
    device.write_sectors = mock_write;
    device.total_sectors = MOCK_DISK_SECTORS;

    check("format FAT16 volume", fat16_format(&volume, &device, mbr_code, dos_boot) == FAT16_OK);
    check("MBR signature", disk.bytes[510] == 0x55 && disk.bytes[511] == 0xAA);
    check("active primary partition", disk.bytes[446] == 0x80);
    check("FAT16 partition type", disk.bytes[450] == 0x06);
    check("partition starts at sector 63", le32(disk.bytes + 454) == 63);
    check("VBR has DOS boot jump", volume.boot_sector[0] == 0xEB);
    check("VBR bytes per sector", le16(volume.boot_sector + 11) == 512);
    check("VBR FAT count", volume.boot_sector[16] == 2);
    check("VBR root entries", le16(volume.boot_sector + 17) == 512);
    check("FAT16 cluster range", volume.cluster_count >= 4085 && volume.cluster_count <= 65524);
    check("32 KiB FAT16 clusters", volume.sectors_per_cluster == 64);

    check("convert 8.3 name", fat16_make_short_name("setup.exe", (char *)name));
    check("reject long filename", !fat16_make_short_name("thisfilename.exe", (char *)name));
    check("reject invalid punctuation", !fat16_make_short_name("a/b.exe", (char *)name));

    check("create WIN98 directory", fat16_make_short_name("WIN98", (char *)name) &&
        fat16_create_directory(&volume, &volume.root, (const char *)name, &windows_dir) == FAT16_OK);
    check("write SETUP.EXE", fat16_make_short_name("SETUP.EXE", (char *)name) &&
        fat16_write_file(&volume, &volume.root, (const char *)name, 5, memory_source, "Setup") == FAT16_OK);
    check("write BASE4.CAB", fat16_make_short_name("BASE4.CAB", (char *)name) &&
        fat16_write_file(&volume, &windows_dir, (const char *)name, 5, memory_source, "CAB!!") == FAT16_OK);
    check("finish both FAT copies", fat16_finish(&volume) == FAT16_OK);

    check("FAT media descriptor", disk.bytes[(size_t)volume.fat1_lba * 512U] == 0xF8);
    check("FAT reserved entry", disk.bytes[(size_t)volume.fat1_lba * 512U + 3] == 0xFF);
    check("directory cluster marked end-of-chain", volume.fat[2] == 0xFFFF);
    check("root file cluster allocated", volume.fat[3] == 0xFFFF);
    check("nested file cluster allocated", volume.fat[4] == 0xFFFF);
    check("DOS source file bytes written", memcmp(disk.bytes +
        (size_t)(volume.data_lba + 64U) * 512U, "Setup", 5) == 0);
    check("nested source file bytes written", memcmp(disk.bytes +
        (size_t)(volume.data_lba + 128U) * 512U, "CAB!!", 5) == 0);

    check("root directory includes SETUP", memcmp(
        disk.bytes + (size_t)volume.root_lba * 512U + 32, "SETUP   EXE", 11) == 0);
    check("root directory includes WIN98", memcmp(
        disk.bytes + (size_t)volume.root_lba * 512U, "WIN98      ", 11) == 0);
    check("subdirectory has dot and dot-dot entries", memcmp(
        disk.bytes + (size_t)volume.data_lba * 512U, ".          ", 11) == 0 &&
        memcmp(disk.bytes + (size_t)volume.data_lba * 512U + 32U, "..         ", 11) == 0);

    fat16_close(&volume);
    free(disk.bytes);

    printf("%u checks, %u failures\n", checks, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
