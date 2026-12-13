#include "iso9660.h"

#include <stddef.h>
#include <string.h>

#define ISO_PVD_LBA 16U
#define ISO_BOOT_RECORD_LBA 17U
#define ISO_DIRECTORY_FLAG 0x02U
#define ISO_RECORD_FIXED_BYTES 33U
#define ISO_BOOT_CATALOG_ENTRY_BYTES 32U

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
        ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) |
        ((uint32_t)p[3] << 24);
}

static int read_checked(const IsoReader *reader, uint64_t offset, void *buffer, uint32_t bytes)
{
    if (!reader || !reader->read_at || !buffer || bytes == 0)
        return 0;
    if (offset > reader->image_bytes || (uint64_t)bytes > reader->image_bytes - offset)
        return 0;
    return reader->read_at(reader->context, offset, buffer, bytes) != 0;
}

static int ascii_equal_folded(const char *left, const char *right)
{
    while (*left && *right) {
        unsigned char a = (unsigned char)*left++;
        unsigned char b = (unsigned char)*right++;

        if (a >= 'a' && a <= 'z')
            a = (unsigned char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z')
            b = (unsigned char)(b - 'a' + 'A');

        if (a != b)
            return 0;
    }
    return *left == '\0' && *right == '\0';
}

static int normalize_identifier(const uint8_t *identifier, uint8_t length,
    char output[ISO9660_NAME_BYTES])
{
    size_t out = 0;

    if (!identifier || length == 0 || length >= ISO9660_NAME_BYTES)
        return 0;

    for (uint8_t i = 0; i < length; ++i) {
        const uint8_t ch = identifier[i];

        if (ch == ';')
            break;
        if (ch == 0)
            return 0;
        if (out + 1 >= ISO9660_NAME_BYTES)
            return 0;

        output[out++] = (char)ch;
    }

    while (out > 0 && output[out - 1] == '.')
        --out;
    output[out] = '\0';

    return out > 0;
}

static int parse_directory_record(const uint8_t *record, uint8_t length, IsoEntry *entry)
{
    uint8_t identifier_length;

    if (!record || !entry || length < ISO_RECORD_FIXED_BYTES)
        return 0;

    identifier_length = record[32];
    if ((uint16_t)ISO_RECORD_FIXED_BYTES + identifier_length > length)
        return 0;

    if (!normalize_identifier(record + ISO_RECORD_FIXED_BYTES, identifier_length, entry->name))
        return 0;

    entry->extent_lba = read_le32(record + 2);
    entry->data_bytes = read_le32(record + 10);
    entry->is_directory = (record[25] & ISO_DIRECTORY_FLAG) != 0;

    return entry->extent_lba != 0 && entry->data_bytes != 0;
}

static int inspect_boot_catalog(const IsoReader *reader, IsoVolume *volume)
{
    uint8_t boot_record[ISO9660_SECTOR_BYTES];
    uint8_t catalog[ISO9660_SECTOR_BYTES];
    uint32_t catalog_lba;
    uint32_t sum = 0;
    uint16_t checksum;
    const uint8_t *validation;
    const uint8_t *boot_entry;
    uint64_t image_offset;

    if (!read_checked(reader, (uint64_t)ISO_BOOT_RECORD_LBA * ISO9660_SECTOR_BYTES,
            boot_record, sizeof(boot_record)))
        return 0;

    if (boot_record[0] != 0 || memcmp(boot_record + 1, "CD001", 5) != 0 ||
        boot_record[6] != 1 ||
        memcmp(boot_record + 7, "EL TORITO SPECIFICATION", 23) != 0)
        return 1; /* A valid ISO may not contain an El Torito record. */

    catalog_lba = read_le32(boot_record + 71);
    image_offset = (uint64_t)catalog_lba * ISO9660_SECTOR_BYTES;

    if (catalog_lba == 0 ||
        !read_checked(reader, image_offset, catalog, sizeof(catalog)))
        return 0;

    validation = catalog;
    if (validation[0] != 1 || validation[1] != 0 ||
        validation[30] != 0x55 || validation[31] != 0xAA)
        return 0;

    for (unsigned i = 0; i < 16; ++i)
        sum += read_le16(validation + i * 2);
    checksum = (uint16_t)sum;
    if (checksum != 0)
        return 0;

    boot_entry = catalog + ISO_BOOT_CATALOG_ENTRY_BYTES;
    volume->has_boot_catalog = true;
    volume->boot_catalog_lba = catalog_lba;
    volume->boot_entry_is_bootable = boot_entry[0] == 0x88;
    volume->boot_load_sectors = read_le16(boot_entry + 6);
    volume->boot_image_lba = read_le32(boot_entry + 8);

    switch (boot_entry[1] & 0x0F) {
    case 0:
        volume->boot_media = ISO_BOOT_NO_EMULATION;
        volume->boot_image_bytes = (uint32_t)volume->boot_load_sectors * 512U;
        break;
    case 1:
        volume->boot_media = ISO_BOOT_FLOPPY_1200K;
        volume->boot_image_bytes = 1200U * 1024U;
        break;
    case 2:
        volume->boot_media = ISO_BOOT_FLOPPY_1440K;
        volume->boot_image_bytes = 1440U * 1024U;
        break;
    case 3:
        volume->boot_media = ISO_BOOT_FLOPPY_2880K;
        volume->boot_image_bytes = 2880U * 1024U;
        break;
    case 4:
        volume->boot_media = ISO_BOOT_HARD_DISK;
        volume->boot_image_bytes = 0;
        break;
    default:
        volume->boot_media = ISO_BOOT_NONE;
        volume->boot_image_bytes = 0;
        break;
    }

    if (!volume->boot_entry_is_bootable || volume->boot_image_lba == 0)
        return 0;

    if (volume->boot_image_bytes != 0) {
        const uint64_t boot_offset = (uint64_t)volume->boot_image_lba * ISO9660_SECTOR_BYTES;
        if (boot_offset > reader->image_bytes ||
            volume->boot_image_bytes > reader->image_bytes - boot_offset)
            return 0;
    }

    return 1;
}

int iso9660_open(const IsoReader *reader, IsoVolume *volume)
{
    uint8_t descriptor[ISO9660_SECTOR_BYTES];
    const uint8_t *root_record;

    if (!reader || !volume || reader->image_bytes < 18ULL * ISO9660_SECTOR_BYTES ||
        (reader->image_bytes % ISO9660_SECTOR_BYTES) != 0)
        return 0;

    memset(volume, 0, sizeof(*volume));

    if (!read_checked(reader, (uint64_t)ISO_PVD_LBA * ISO9660_SECTOR_BYTES,
            descriptor, sizeof(descriptor)))
        return 0;

    if (descriptor[0] != 1 || memcmp(descriptor + 1, "CD001", 5) != 0 ||
        descriptor[6] != 1)
        return 0;

    root_record = descriptor + 156;
    if (root_record[0] < ISO_RECORD_FIXED_BYTES ||
        root_record[32] != 1 || root_record[33] != 0 ||
        (root_record[25] & ISO_DIRECTORY_FLAG) == 0)
        return 0;

    volume->root_extent_lba = read_le32(root_record + 2);
    volume->root_data_bytes = read_le32(root_record + 10);

    if (volume->root_extent_lba == 0 || volume->root_data_bytes == 0 ||
        (uint64_t)volume->root_extent_lba * ISO9660_SECTOR_BYTES > reader->image_bytes ||
        volume->root_data_bytes > reader->image_bytes -
            (uint64_t)volume->root_extent_lba * ISO9660_SECTOR_BYTES)
        return 0;

    return inspect_boot_catalog(reader, volume);
}

int iso9660_find_child(const IsoReader *reader, uint32_t directory_lba,
    uint32_t directory_bytes, const char *name, IsoEntry *entry)
{
    uint8_t sector[ISO9660_SECTOR_BYTES];
    uint32_t position = 0;

    if (!reader || !name || !name[0] || !entry || directory_lba == 0 || directory_bytes == 0)
        return 0;

    while (position < directory_bytes) {
        const uint32_t remaining = directory_bytes - position;
        const uint32_t amount = remaining < ISO9660_SECTOR_BYTES
            ? remaining : ISO9660_SECTOR_BYTES;
        const uint64_t offset = (uint64_t)directory_lba * ISO9660_SECTOR_BYTES + position;

        memset(sector, 0, sizeof(sector));
        if (!read_checked(reader, offset, sector, amount))
            return 0;

        uint32_t cursor = 0;
        while (cursor < amount) {
            const uint8_t record_length = sector[cursor];

            if (record_length == 0) {
                break; /* Directory records never cross a sector boundary. */
            }

            if ((uint32_t)record_length > amount - cursor)
                return 0;

            if (record_length >= ISO_RECORD_FIXED_BYTES) {
                IsoEntry candidate;
                memset(&candidate, 0, sizeof(candidate));

                if (parse_directory_record(sector + cursor, record_length, &candidate) &&
                    ascii_equal_folded(candidate.name, name)) {
                    *entry = candidate;
                    return 1;
                }
            }

            cursor += record_length;
        }

        position += amount;
    }

    return 0;
}


int iso9660_visit_directory(const IsoReader *reader, uint32_t directory_lba,
    uint32_t directory_bytes, IsoEntryVisitor visitor, void *context)
{
    uint8_t sector[ISO9660_SECTOR_BYTES];
    uint32_t position = 0;

    if (!reader || !visitor || directory_lba == 0 || directory_bytes == 0)
        return 0;

    while (position < directory_bytes) {
        const uint32_t remaining = directory_bytes - position;
        const uint32_t amount = remaining < ISO9660_SECTOR_BYTES
            ? remaining : ISO9660_SECTOR_BYTES;
        const uint64_t offset = (uint64_t)directory_lba * ISO9660_SECTOR_BYTES + position;

        memset(sector, 0, sizeof(sector));
        if (!read_checked(reader, offset, sector, amount))
            return 0;

        uint32_t cursor = 0;
        while (cursor < amount) {
            const uint8_t record_length = sector[cursor];

            if (record_length == 0)
                break;
            if ((uint32_t)record_length > amount - cursor)
                return 0;

            if (record_length >= ISO_RECORD_FIXED_BYTES) {
                const uint8_t identifier_length = sector[cursor + 32];
                const uint8_t *identifier = sector + cursor + ISO_RECORD_FIXED_BYTES;

                /* ISO special identifiers 0 and 1 mean the current/parent directory. */
                if (identifier_length != 1 || (identifier[0] != 0 && identifier[0] != 1)) {
                    IsoEntry entry;
                    memset(&entry, 0, sizeof(entry));
                    if (parse_directory_record(sector + cursor, record_length, &entry) &&
                        !visitor(context, &entry))
                        return 0;
                }
            }

            cursor += record_length;
        }

        position += amount;
    }

    return 1;
}

int iso9660_read_entry(const IsoReader *reader, const IsoEntry *entry,
    uint32_t relative_offset, void *buffer, uint32_t bytes)
{
    uint64_t offset;

    if (!reader || !entry || !buffer || bytes == 0 ||
        relative_offset > entry->data_bytes ||
        bytes > entry->data_bytes - relative_offset)
        return 0;

    offset = (uint64_t)entry->extent_lba * ISO9660_SECTOR_BYTES + relative_offset;
    return read_checked(reader, offset, buffer, bytes);
}

static int contains_file(const IsoReader *reader, const IsoEntry *directory, const char *filename)
{
    IsoEntry child;
    return directory && directory->is_directory &&
        iso9660_find_child(reader, directory->extent_lba, directory->data_bytes, filename, &child) &&
        !child.is_directory;
}

int iso9660_detect_windows(const IsoReader *reader, const IsoVolume *volume,
    WindowsIsoInfo *info)
{
    IsoEntry setup;
    IsoEntry directory;
    IsoEntry i386;
    int has_root_setup;

    if (!reader || !volume || !info)
        return 0;

    memset(info, 0, sizeof(*info));
    info->kind = WINDOWS_SOURCE_UNKNOWN;
    info->has_el_torito = volume->has_boot_catalog;
    info->boot_media = volume->boot_media;
    info->boot_image_lba = volume->boot_image_lba;
    info->boot_image_bytes = volume->boot_image_bytes;

    has_root_setup = iso9660_find_child(reader, volume->root_extent_lba,
        volume->root_data_bytes, "SETUP.EXE", &setup) && !setup.is_directory;

    if (has_root_setup &&
        iso9660_find_child(reader, volume->root_extent_lba, volume->root_data_bytes,
            "WIN95", &directory) && directory.is_directory) {
        info->kind = WINDOWS_SOURCE_95;
        info->has_setup_files = true;
        return 1;
    }

    if (has_root_setup &&
        iso9660_find_child(reader, volume->root_extent_lba, volume->root_data_bytes,
            "WIN98", &directory) && directory.is_directory) {
        info->kind = WINDOWS_SOURCE_98;
        info->has_setup_files = true;
        return 1;
    }

    if (iso9660_find_child(reader, volume->root_extent_lba, volume->root_data_bytes,
            "I386", &i386) && i386.is_directory &&
        contains_file(reader, &i386, "WINNT.EXE") &&
        contains_file(reader, &i386, "SETUPLDR.BIN") &&
        contains_file(reader, &i386, "TXTSETUP.SIF") &&
        contains_file(reader, &i386, "NTDETECT.COM")) {
        info->kind = WINDOWS_SOURCE_XP;
        info->has_setup_files = true;
        return 1;
    }

    return 0;
}
