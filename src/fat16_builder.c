#include "fat16_builder.h"

#include <stdlib.h>
#include <string.h>

#define FAT16_PARTITION_START 63U
#define FAT16_ROOT_ENTRIES 512U
#define FAT16_MAX_PARTITION_SECTORS 3900000U
#define FAT16_MIN_CLUSTERS 4085U
#define FAT16_MAX_CLUSTERS 65524U
#define FAT16_EOC 0xFFFFU

static void put_le16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
        ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) |
        ((uint32_t)p[3] << 24);
}

static uint32_t sectors_for_fat(uint32_t clusters)
{
    return ((clusters + 2U) * 2U + FAT16_SECTOR_BYTES - 1U) / FAT16_SECTOR_BYTES;
}

static uint32_t calculate_cluster_count(uint32_t partition_sectors,
    uint32_t sectors_per_cluster, uint32_t *fat_sectors, uint32_t *root_sectors)
{
    uint32_t fat = 1;
    uint32_t clusters = 0;
    const uint32_t root = (FAT16_ROOT_ENTRIES * 32U) / FAT16_SECTOR_BYTES;

    for (unsigned i = 0; i < 16; ++i) {
        const uint32_t overhead = 1U + root + 2U * fat;
        if (partition_sectors <= overhead)
            return 0;
        clusters = (partition_sectors - overhead) / sectors_per_cluster;
        const uint32_t next_fat = sectors_for_fat(clusters);
        if (next_fat == fat)
            break;
        fat = next_fat;
    }

    *fat_sectors = fat;
    *root_sectors = root;
    return clusters;
}

static Fat16Status write_sector(Fat16Volume *volume, uint64_t lba, const uint8_t *data)
{
    if (!volume->device.write_sector(volume->device.context, lba, data))
        return FAT16_IO_ERROR;
    return FAT16_OK;
}

static Fat16Status read_sector(Fat16Volume *volume, uint64_t lba, uint8_t *data)
{
    if (!volume->device.read_sector(volume->device.context, lba, data))
        return FAT16_IO_ERROR;
    return FAT16_OK;
}

static uint32_t cluster_lba(const Fat16Volume *volume, uint16_t cluster)
{
    return volume->data_lba + ((uint32_t)cluster - 2U) * volume->sectors_per_cluster;
}

static uint16_t allocate_cluster(Fat16Volume *volume)
{
    while (volume->next_cluster < volume->cluster_count + 2U &&
        volume->next_cluster < 0xFFF0U) {
        const uint16_t cluster = volume->next_cluster++;
        if (volume->fat[cluster] == 0) {
            volume->fat[cluster] = FAT16_EOC;
            return cluster;
        }
    }
    return 0;
}

static void fill_dir_entry(uint8_t entry[32], const char name[11], uint8_t attributes,
    uint16_t cluster, uint32_t size)
{
    memset(entry, 0, 32);
    memcpy(entry, name, FAT16_SHORT_NAME_BYTES);
    entry[11] = attributes;
    put_le16(entry + 14, 0);
    put_le16(entry + 16, 0x0021);
    put_le16(entry + 18, 0x0021);
    put_le16(entry + 22, 0);
    put_le16(entry + 24, 0x0021);
    put_le16(entry + 26, cluster);
    put_le32(entry + 28, size);
}

static Fat16Status add_directory_entry(Fat16Volume *volume, Fat16Directory *directory,
    const uint8_t entry[32])
{
    uint8_t sector[FAT16_SECTOR_BYTES];
    uint32_t slot = directory->next_slot;
    uint64_t lba;

    if (slot >= directory->max_slots)
        return FAT16_DIRECTORY_FULL;

    if (directory->first_cluster == 0) {
        lba = volume->root_lba + slot / 16U;
    } else {
        const uint32_t byte_offset = slot * 32U;
        lba = cluster_lba(volume, directory->first_cluster) +
            byte_offset / FAT16_SECTOR_BYTES;
    }

    if (read_sector(volume, lba, sector) != FAT16_OK)
        return FAT16_IO_ERROR;

    memcpy(sector + (slot % 16U) * 32U, entry, 32);
    if (write_sector(volume, lba, sector) != FAT16_OK)
        return FAT16_IO_ERROR;

    directory->next_slot++;
    return FAT16_OK;
}

Fat16Status fat16_format(Fat16Volume *volume, const Fat16BlockDevice *device,
    const uint8_t mbr_boot_code[446], const uint8_t dos_boot_sector[512])
{
    uint8_t sector[FAT16_SECTOR_BYTES];
    uint32_t partition_sectors;
    uint32_t fat_sectors = 0;
    uint32_t root_sectors = 0;
    uint32_t cluster_count = 0;
    uint32_t sectors_per_cluster = 64;

    if (!volume || !device || !device->read_sector || !device->write_sector ||
        !mbr_boot_code || !dos_boot_sector ||
        device->total_sectors <= FAT16_PARTITION_START + 65536U ||
        device->total_sectors > 0xFFFFFFFFULL)
        return FAT16_BAD_ARGUMENT;

    memset(volume, 0, sizeof(*volume));
    volume->device = *device;

    if (dos_boot_sector[0] != 0xEB && dos_boot_sector[0] != 0xE9)
        return FAT16_BAD_ARGUMENT;
    if (dos_boot_sector[510] != 0x55 || dos_boot_sector[511] != 0xAA)
        return FAT16_BAD_ARGUMENT;

    partition_sectors = (uint32_t)(device->total_sectors - FAT16_PARTITION_START);
    if (partition_sectors > FAT16_MAX_PARTITION_SECTORS)
        partition_sectors = FAT16_MAX_PARTITION_SECTORS;

    /* Select a cluster size which stays inside the FAT16 cluster-count limits. */
    while (sectors_per_cluster >= 1) {
        cluster_count = calculate_cluster_count(partition_sectors, sectors_per_cluster,
            &fat_sectors, &root_sectors);
        if (cluster_count >= FAT16_MIN_CLUSTERS && cluster_count <= FAT16_MAX_CLUSTERS)
            break;
        if (cluster_count > FAT16_MAX_CLUSTERS) {
            if (sectors_per_cluster >= 128U)
                break;
            sectors_per_cluster *= 2U;
        } else {
            if (sectors_per_cluster == 1U)
                break;
            sectors_per_cluster /= 2U;
        }
    }

    if (cluster_count < FAT16_MIN_CLUSTERS || cluster_count > FAT16_MAX_CLUSTERS)
        return FAT16_NOT_ENOUGH_SPACE;

    volume->partition_start = FAT16_PARTITION_START;
    volume->partition_sectors = partition_sectors;
    volume->sectors_per_cluster = sectors_per_cluster;
    volume->fat_sectors = fat_sectors;
    volume->root_entries = FAT16_ROOT_ENTRIES;
    volume->root_sectors = root_sectors;
    volume->fat1_lba = volume->partition_start + 1U;
    volume->fat2_lba = volume->fat1_lba + fat_sectors;
    volume->root_lba = volume->fat2_lba + fat_sectors;
    volume->data_lba = volume->root_lba + root_sectors;
    volume->cluster_count = cluster_count;
    volume->next_cluster = 2;

    volume->fat = calloc((size_t)cluster_count + 2U, sizeof(uint16_t));
    if (!volume->fat)
        return FAT16_NOT_ENOUGH_SPACE;

    volume->fat[0] = 0xFFF8;
    volume->fat[1] = 0xFFFF;

    /* Build a Legacy BIOS MBR with one active FAT16 partition. */
    memset(sector, 0, sizeof(sector));
    memcpy(sector, mbr_boot_code, 446);
    sector[446] = 0x80;     /* Active */
    sector[447] = 1;         /* Start head */
    sector[448] = 1;         /* Start sector / cylinder high bits */
    sector[449] = 0;         /* Start cylinder */
    sector[450] = 0x06;      /* FAT16, under 2 GiB */
    sector[451] = 0xFE;
    sector[452] = 0xFF;
    sector[453] = 0xFF;
    put_le32(sector + 454, volume->partition_start);
    put_le32(sector + 458, volume->partition_sectors);
    sector[510] = 0x55;
    sector[511] = 0xAA;
    if (write_sector(volume, 0, sector) != FAT16_OK)
        goto io_fail;

    /* Preserve the DOS bootstrap from the El Torito floppy and replace its BPB. */
    memcpy(volume->boot_sector, dos_boot_sector, FAT16_SECTOR_BYTES);
    put_le16(volume->boot_sector + 11, FAT16_SECTOR_BYTES);
    volume->boot_sector[13] = (uint8_t)sectors_per_cluster;
    put_le16(volume->boot_sector + 14, 1);
    volume->boot_sector[16] = 2;
    put_le16(volume->boot_sector + 17, FAT16_ROOT_ENTRIES);
    put_le16(volume->boot_sector + 19, 0);
    volume->boot_sector[21] = 0xF8;
    put_le16(volume->boot_sector + 22, (uint16_t)fat_sectors);
    put_le16(volume->boot_sector + 24, 63);
    put_le16(volume->boot_sector + 26, 255);
    put_le32(volume->boot_sector + 28, volume->partition_start);
    put_le32(volume->boot_sector + 32, volume->partition_sectors);
    volume->boot_sector[36] = 0x80;
    volume->boot_sector[37] = 0;
    volume->boot_sector[38] = 0x29;
    put_le32(volume->boot_sector + 39, 0x58494B31U);
    memcpy(volume->boot_sector + 43, "KIX SETUP  ", 11);
    memcpy(volume->boot_sector + 54, "FAT16   ", 8);
    volume->boot_sector[510] = 0x55;
    volume->boot_sector[511] = 0xAA;

    if (write_sector(volume, volume->partition_start, volume->boot_sector) != FAT16_OK)
        goto io_fail;

    /* Initialize FAT copies. FAT[0] and FAT[1] are the reserved entries. */
    for (uint32_t i = 0; i < fat_sectors; ++i) {
        memset(sector, 0, sizeof(sector));
        if (i == 0) {
            sector[0] = 0xF8;
            sector[1] = 0xFF;
            sector[2] = 0xFF;
            sector[3] = 0xFF;
        }
        if (write_sector(volume, volume->fat1_lba + i, sector) != FAT16_OK ||
            write_sector(volume, volume->fat2_lba + i, sector) != FAT16_OK)
            goto io_fail;
    }

    /* Clear the fixed root directory. */
    memset(sector, 0, sizeof(sector));
    for (uint32_t i = 0; i < root_sectors; ++i) {
        if (write_sector(volume, volume->root_lba + i, sector) != FAT16_OK)
            goto io_fail;
    }

    volume->root.first_cluster = 0;
    volume->root.parent_cluster = 0;
    volume->root.next_slot = 0;
    volume->root.max_slots = FAT16_ROOT_ENTRIES;

    return FAT16_OK;

io_fail:
    free(volume->fat);
    volume->fat = NULL;
    return FAT16_IO_ERROR;
}

Fat16Status fat16_create_directory(Fat16Volume *volume, Fat16Directory *parent,
    const char name[FAT16_SHORT_NAME_BYTES], Fat16Directory *created)
{
    uint8_t sector[FAT16_SECTOR_BYTES];
    uint8_t entry[32];
    uint16_t cluster;
    Fat16Status status;

    if (!volume || !volume->fat || !parent || !name || !created)
        return FAT16_BAD_ARGUMENT;

    cluster = allocate_cluster(volume);
    if (cluster == 0)
        return FAT16_NOT_ENOUGH_SPACE;

    memset(sector, 0, sizeof(sector));
    for (uint32_t i = 0; i < volume->sectors_per_cluster; ++i) {
        if (write_sector(volume, cluster_lba(volume, cluster) + i, sector) != FAT16_OK)
            return FAT16_IO_ERROR;
    }

    *created = (Fat16Directory){cluster, parent->first_cluster, 2,
        volume->sectors_per_cluster * 16U};

    fill_dir_entry(entry, ".          ", 0x10, cluster, 0);
    status = add_directory_entry(volume, created, entry);
    if (status != FAT16_OK)
        return status;

    fill_dir_entry(entry, "..         ", 0x10, parent->first_cluster, 0);
    status = add_directory_entry(volume, created, entry);
    if (status != FAT16_OK)
        return status;

    fill_dir_entry(entry, name, 0x10, cluster, 0);
    return add_directory_entry(volume, parent, entry);
}

Fat16Status fat16_write_file(Fat16Volume *volume, Fat16Directory *parent,
    const char name[FAT16_SHORT_NAME_BYTES], uint32_t bytes,
    Fat16ReadSource read_source, void *source_context)
{
    uint8_t entry[32];
    uint8_t sector[FAT16_SECTOR_BYTES];
    uint32_t remaining = bytes;
    uint64_t source_offset = 0;
    uint16_t first_cluster = 0;
    uint16_t previous_cluster = 0;
    Fat16Status status;

    if (!volume || !volume->fat || !parent || !name || !read_source)
        return FAT16_BAD_ARGUMENT;

    while (remaining != 0) {
        const uint16_t cluster = allocate_cluster(volume);
        if (cluster == 0)
            return FAT16_NOT_ENOUGH_SPACE;

        if (first_cluster == 0)
            first_cluster = cluster;
        if (previous_cluster != 0)
            volume->fat[previous_cluster] = cluster;
        previous_cluster = cluster;

        for (uint32_t s = 0; s < volume->sectors_per_cluster; ++s) {
            const uint32_t amount = remaining < FAT16_SECTOR_BYTES
                ? remaining : FAT16_SECTOR_BYTES;
            memset(sector, 0, sizeof(sector));
            if (amount != 0 && !read_source(source_context, source_offset, sector, amount))
                return FAT16_SOURCE_ERROR;
            status = write_sector(volume, cluster_lba(volume, cluster) + s, sector);
            if (status != FAT16_OK)
                return status;
            remaining -= amount;
            source_offset += amount;
        }
    }

    fill_dir_entry(entry, name, 0x20, first_cluster, bytes);
    return add_directory_entry(volume, parent, entry);
}

Fat16Status fat16_finish(Fat16Volume *volume)
{
    uint8_t sector[FAT16_SECTOR_BYTES];

    if (!volume || !volume->fat)
        return FAT16_BAD_ARGUMENT;

    for (uint32_t i = 0; i < volume->fat_sectors; ++i) {
        memset(sector, 0, sizeof(sector));
        for (uint32_t j = 0; j < FAT16_SECTOR_BYTES / 2U; ++j) {
            const uint32_t index = i * (FAT16_SECTOR_BYTES / 2U) + j;
            if (index < volume->cluster_count + 2U)
                put_le16(sector + j * 2U, volume->fat[index]);
        }

        if (write_sector(volume, volume->fat1_lba + i, sector) != FAT16_OK ||
            write_sector(volume, volume->fat2_lba + i, sector) != FAT16_OK)
            return FAT16_IO_ERROR;
    }

    return FAT16_OK;
}

void fat16_close(Fat16Volume *volume)
{
    if (!volume)
        return;
    free(volume->fat);
    volume->fat = NULL;
}

int fat16_make_short_name(const char *iso_name, char output[FAT16_SHORT_NAME_BYTES])
{
    size_t base_length = 0;
    size_t extension_length = 0;
    const char *dot = NULL;

    if (!iso_name || !iso_name[0] || !output)
        return 0;

    memset(output, ' ', FAT16_SHORT_NAME_BYTES);
    for (const char *p = iso_name; *p; ++p) {
        if (*p == '.')
            dot = p;
    }

    const size_t length = strlen(iso_name);
    const size_t base_limit = dot ? (size_t)(dot - iso_name) : length;
    const size_t ext_limit = dot ? length - base_limit - 1U : 0U;

    if (base_limit == 0 || base_limit > 8U || ext_limit > 3U)
        return 0;

    for (size_t i = 0; i < base_limit; ++i) {
        unsigned char ch = (unsigned char)iso_name[i];
        if (ch >= 'a' && ch <= 'z')
            ch = (unsigned char)(ch - 'a' + 'A');
        if (ch < 0x21 || ch > 0x7E || ch == '.' || ch == '/' || ch == '\\')
            return 0;
        output[i] = (char)ch;
        ++base_length;
    }

    if (dot) {
        for (size_t i = 0; i < ext_limit; ++i) {
            unsigned char ch = (unsigned char)dot[1 + i];
            if (ch >= 'a' && ch <= 'z')
                ch = (unsigned char)(ch - 'a' + 'A');
            if (ch < 0x21 || ch > 0x7E || ch == '.' || ch == '/' || ch == '\\')
                return 0;
            output[8U + i] = (char)ch;
            ++extension_length;
        }
    }

    return base_length != 0 && (dot == NULL || extension_length != 0);
}
