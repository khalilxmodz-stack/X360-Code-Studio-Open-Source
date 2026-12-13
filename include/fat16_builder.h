#ifndef KIX_FAT16_BUILDER_H
#define KIX_FAT16_BUILDER_H

#include <stdint.h>

#define FAT16_SECTOR_BYTES 512U
#define FAT16_SHORT_NAME_BYTES 11U

typedef int (*Fat16ReadSectors)(void *context, uint64_t lba, uint32_t count, uint8_t *sectors);
typedef int (*Fat16WriteSectors)(void *context, uint64_t lba, uint32_t count, const uint8_t *sectors);
typedef int (*Fat16ReadSource)(void *context, uint64_t offset, void *buffer, uint32_t bytes);

typedef struct {
    void *context;
    Fat16ReadSectors read_sectors;
    Fat16WriteSectors write_sectors;
    uint64_t total_sectors;
} Fat16BlockDevice;

typedef struct {
    uint16_t first_cluster;
    uint16_t parent_cluster;
    uint32_t next_slot;
    uint32_t max_slots;
} Fat16Directory;

typedef struct {
    Fat16BlockDevice device;
    uint16_t *fat;
    uint32_t partition_start;
    uint32_t partition_sectors;
    uint32_t sectors_per_cluster;
    uint32_t fat_sectors;
    uint32_t root_entries;
    uint32_t root_sectors;
    uint32_t fat1_lba;
    uint32_t fat2_lba;
    uint32_t root_lba;
    uint32_t data_lba;
    uint32_t cluster_count;
    uint16_t next_cluster;
    uint8_t boot_sector[FAT16_SECTOR_BYTES];
    Fat16Directory root;
} Fat16Volume;

typedef enum {
    FAT16_OK = 0,
    FAT16_BAD_ARGUMENT,
    FAT16_NOT_ENOUGH_SPACE,
    FAT16_IO_ERROR,
    FAT16_INVALID_NAME,
    FAT16_DIRECTORY_FULL,
    FAT16_SOURCE_ERROR
} Fat16Status;

/* Creates an MBR with one active FAT16 partition and formats a DOS BPB/VBR. */
Fat16Status fat16_format(Fat16Volume *volume, const Fat16BlockDevice *device,
    const uint8_t mbr_boot_code[446], const uint8_t dos_boot_sector[FAT16_SECTOR_BYTES]);

/* Creates a subdirectory (one cluster, up to sectors_per_cluster*16 entries). */
Fat16Status fat16_create_directory(Fat16Volume *volume, Fat16Directory *parent,
    const char name[FAT16_SHORT_NAME_BYTES], Fat16Directory *created);

/* Copies a file using a random-access source reader (for example, an ISO extent). */
Fat16Status fat16_write_file(Fat16Volume *volume, Fat16Directory *parent,
    const char name[FAT16_SHORT_NAME_BYTES], uint32_t bytes,
    Fat16ReadSource read_source, void *source_context);

/* Writes both FAT copies after all files and directories have been added. */
Fat16Status fat16_finish(Fat16Volume *volume);

/* Releases memory allocated by fat16_format. */
void fat16_close(Fat16Volume *volume);

/* Converts an ISO9660 primary-volume identifier into a DOS 8.3 short name. */
int fat16_make_short_name(const char *iso_name, char output[FAT16_SHORT_NAME_BYTES]);

#endif
