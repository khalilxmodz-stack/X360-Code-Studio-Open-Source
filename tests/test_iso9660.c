#include "iso9660.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMAGE_SECTORS 800U
#define IMAGE_BYTES (IMAGE_SECTORS * ISO9660_SECTOR_BYTES)

static uint8_t iso[IMAGE_BYTES];

static int count_iso_entry(void *context, const IsoEntry *entry)
{
    unsigned *count = context;
    if (entry && entry->name[0])
        ++*count;
    return 1;
}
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

static void write_le16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void write_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void write_be32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static void put_record(uint8_t *where, uint32_t lba, uint32_t size,
    uint8_t flags, const char *name, uint8_t name_length)
{
    const uint8_t record_length = (uint8_t)(33 + name_length + ((name_length & 1) == 0 ? 1 : 0));
    memset(where, 0, record_length);
    where[0] = record_length;
    write_le32(where + 2, lba);
    write_be32(where + 6, lba);
    write_le32(where + 10, size);
    write_be32(where + 14, size);
    where[25] = flags;
    write_le16(where + 28, 1);
    where[32] = name_length;
    memcpy(where + 33, name, name_length);
}

static uint8_t add_record(uint8_t *sector, uint8_t cursor, uint32_t lba,
    uint32_t size, uint8_t flags, const char *name, uint8_t name_length)
{
    const uint8_t record_length = (uint8_t)(33 + name_length + ((name_length & 1) == 0 ? 1 : 0));
    put_record(sector + cursor, lba, size, flags, name, name_length);
    return (uint8_t)(cursor + record_length);
}

static void put_file(uint32_t lba, const char *contents, uint32_t length)
{
    memset(iso + lba * ISO9660_SECTOR_BYTES, 0, ISO9660_SECTOR_BYTES);
    if (contents && length)
        memcpy(iso + lba * ISO9660_SECTOR_BYTES, contents, length);
}

static void build_fixture(const char *windows_folder)
{
    uint8_t *pvd = iso + 16 * ISO9660_SECTOR_BYTES;
    uint8_t *boot_record = iso + 17 * ISO9660_SECTOR_BYTES;
    uint8_t *catalog = iso + 21 * ISO9660_SECTOR_BYTES;
    uint8_t *root = iso + 22 * ISO9660_SECTOR_BYTES;
    uint8_t *i386_directory = iso + 25 * ISO9660_SECTOR_BYTES;
    uint8_t validation_checksum;
    uint32_t sum = 0;
    uint8_t cursor;

    memset(iso, 0, sizeof(iso));

    pvd[0] = 1;
    memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    put_record(pvd + 156, 22, ISO9660_SECTOR_BYTES, 0x02, "\0", 1);

    boot_record[0] = 0;
    memcpy(boot_record + 1, "CD001", 5);
    boot_record[6] = 1;
    memset(boot_record + 7, ' ', 32);
    memcpy(boot_record + 7, "EL TORITO SPECIFICATION", 23);
    write_le32(boot_record + 71, 21);

    catalog[0] = 1;
    catalog[1] = 0;
    catalog[30] = 0x55;
    catalog[31] = 0xAA;
    catalog[32] = 0x88;
    catalog[33] = 2; /* 1.44 MiB floppy emulation */
    write_le16(catalog + 38, 4);
    write_le32(catalog + 40, 24);

    for (unsigned i = 0; i < 16; ++i)
        sum += (uint32_t)catalog[i * 2] | ((uint32_t)catalog[i * 2 + 1] << 8);
    validation_checksum = (uint8_t)(0U - (sum & 0xFFU));
    write_le16(catalog + 28, (uint16_t)(0U - sum));

    cursor = 0;
    cursor = add_record(root, cursor, 22, ISO9660_SECTOR_BYTES, 0x02, "\0", 1);
    cursor = add_record(root, cursor, 22, ISO9660_SECTOR_BYTES, 0x02, "\1", 1);

    if (windows_folder && strcmp(windows_folder, "WIN95") == 0) {
        cursor = add_record(root, cursor, 23, ISO9660_SECTOR_BYTES, 0x02, "WIN95", 5);
        cursor = add_record(root, cursor, 26, 512, 0x00, "SETUP.EXE;1", 11);
    } else if (windows_folder && strcmp(windows_folder, "WIN98") == 0) {
        cursor = add_record(root, cursor, 23, ISO9660_SECTOR_BYTES, 0x02, "WIN98", 5);
        cursor = add_record(root, cursor, 26, 512, 0x00, "SETUP.EXE;1", 11);
    } else if (windows_folder && strcmp(windows_folder, "I386") == 0) {
        cursor = add_record(root, cursor, 25, ISO9660_SECTOR_BYTES, 0x02, "I386", 4);
        uint8_t inner = 0;
        inner = add_record(i386_directory, inner, 27, 512, 0x00, "SETUPLDR.BIN;1", 14);
        inner = add_record(i386_directory, inner, 28, 512, 0x00, "TXTSETUP.SIF;1", 14);
        inner = add_record(i386_directory, inner, 29, 512, 0x00, "NTDETECT.COM;1", 14);
        (void)add_record(i386_directory, inner, 30, 512, 0x00, "WINNT.EXE;1", 11);
    }

    put_file(24, "boot image", 10);
    put_file(26, "setup", 5);
    put_file(27, "loader", 6);
    put_file(28, "txtsetup", 8);
    put_file(29, "n tdetect", 9);
    (void)cursor;
    (void)validation_checksum;
}

static int memory_read(void *context, uint64_t offset, void *buffer, uint32_t bytes)
{
    const uint8_t *source = context;
    if (offset > IMAGE_BYTES || bytes > IMAGE_BYTES - offset)
        return 0;
    memcpy(buffer, source + offset, bytes);
    return 1;
}

static IsoReader make_reader(void)
{
    IsoReader reader;
    reader.read_at = memory_read;
    reader.context = iso;
    reader.image_bytes = sizeof(iso);
    return reader;
}

int main(void)
{
    IsoReader reader;
    IsoVolume volume;
    WindowsIsoInfo info;

    build_fixture("WIN98");
    reader = make_reader();

    check("mount ISO9660 primary volume", iso9660_open(&reader, &volume));
    check("detect El Torito catalog", volume.has_boot_catalog);
    check("detect floppy emulation boot", volume.boot_media == ISO_BOOT_FLOPPY_1440K);
    check("read boot image location", volume.boot_image_lba == 24 && volume.boot_image_bytes == 1440U * 1024U);
    check("detect Windows 98 source", iso9660_detect_windows(&reader, &volume, &info));
    check("Windows 98 classification", info.kind == WINDOWS_SOURCE_98 && info.has_setup_files);
    {
        unsigned root_entries = 0;
        check("enumerate ISO root directory", iso9660_visit_directory(&reader,
            volume.root_extent_lba, volume.root_data_bytes,
            count_iso_entry, &root_entries));
        printf("ISO root entries visited: %u\\n", root_entries);\n        check("root directory returns ordinary entries", root_entries >= 2);
    }
    check("enumerate ordinary ISO directory entries", iso9660_visit_directory(&reader,
        volume.root_extent_lba, volume.root_data_bytes, (IsoEntryVisitor)0, NULL) == 0);

    {
        IsoEntry entry;
        check("find WIN98 directory case-insensitively",
            iso9660_find_child(&reader, volume.root_extent_lba, volume.root_data_bytes, "win98", &entry));
        check("WIN98 entry is directory", entry.is_directory);
        check("read setup file extent", iso9660_read_entry(&reader, &(IsoEntry){26, 512, false, "SETUP.EXE"}, 0,
            (uint8_t[5]){0}, 5));
    }

    build_fixture("WIN95");
    reader = make_reader();
    check("detect Windows 95 source", iso9660_open(&reader, &volume) &&
        iso9660_detect_windows(&reader, &volume, &info) && info.kind == WINDOWS_SOURCE_95);

    build_fixture("I386");
    reader = make_reader();
    check("detect Windows XP source", iso9660_open(&reader, &volume) &&
        iso9660_detect_windows(&reader, &volume, &info) && info.kind == WINDOWS_SOURCE_XP);

    build_fixture(NULL);
    reader = make_reader();
    check("do not misclassify a non-Windows ISO", iso9660_open(&reader, &volume) &&
        !iso9660_detect_windows(&reader, &volume, &info) && info.kind == WINDOWS_SOURCE_UNKNOWN);

    iso[16 * ISO9660_SECTOR_BYTES] = 0;
    check("reject invalid primary descriptor", !iso9660_open(&reader, &volume));

    printf("%u checks, %u failures\n", checks, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
