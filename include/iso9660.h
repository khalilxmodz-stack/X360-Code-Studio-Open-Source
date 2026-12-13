#ifndef KIX_ISO9660_H
#define KIX_ISO9660_H

#include <stdbool.h>
#include <stdint.h>

#define ISO9660_SECTOR_BYTES 2048U
#define ISO9660_NAME_BYTES 64U

typedef int (*IsoReadAt)(void *context, uint64_t offset, void *buffer, uint32_t bytes);

typedef struct {
    IsoReadAt read_at;
    void *context;
    uint64_t image_bytes;
} IsoReader;

typedef struct {
    uint32_t extent_lba;
    uint32_t data_bytes;
    bool is_directory;
    char name[ISO9660_NAME_BYTES];
} IsoEntry;

typedef enum {
    ISO_BOOT_NONE = 0,
    ISO_BOOT_NO_EMULATION,
    ISO_BOOT_FLOPPY_1200K,
    ISO_BOOT_FLOPPY_1440K,
    ISO_BOOT_FLOPPY_2880K,
    ISO_BOOT_HARD_DISK
} IsoBootMedia;

typedef struct {
    uint32_t root_extent_lba;
    uint32_t root_data_bytes;
    bool has_boot_catalog;
    bool boot_entry_is_bootable;
    IsoBootMedia boot_media;
    uint32_t boot_catalog_lba;
    uint32_t boot_image_lba;
    uint32_t boot_image_bytes;
    uint16_t boot_load_sectors;
} IsoVolume;

typedef enum {
    WINDOWS_SOURCE_UNKNOWN = 0,
    WINDOWS_SOURCE_95,
    WINDOWS_SOURCE_98,
    WINDOWS_SOURCE_XP
} WindowsSourceKind;

typedef struct {
    WindowsSourceKind kind;
    bool has_setup_files;
    bool has_el_torito;
    IsoBootMedia boot_media;
    uint32_t boot_image_lba;
    uint32_t boot_image_bytes;
} WindowsIsoInfo;

typedef int (*IsoEntryVisitor)(void *context, const IsoEntry *entry);

/* Mounts the ISO 9660 primary volume descriptor and reads its root directory. */
int iso9660_open(const IsoReader *reader, IsoVolume *volume);

/* Finds a direct child by ISO9660 primary-volume name, ignoring case and ;version. */
int iso9660_find_child(const IsoReader *reader, uint32_t directory_lba,
    uint32_t directory_bytes, const char *name, IsoEntry *entry);

/* Visits all ordinary entries in a directory. Returns 0 if the visitor stops or I/O fails. */
int iso9660_visit_directory(const IsoReader *reader, uint32_t directory_lba,
    uint32_t directory_bytes, IsoEntryVisitor visitor, void *context);

/* Reads a file or directory extent using a checked relative offset. */
int iso9660_read_entry(const IsoReader *reader, const IsoEntry *entry,
    uint32_t relative_offset, void *buffer, uint32_t bytes);

/* Detects Windows 95, Windows 98/98 SE, or Windows XP source layouts. */
int iso9660_detect_windows(const IsoReader *reader, const IsoVolume *volume,
    WindowsIsoInfo *info);

#endif
