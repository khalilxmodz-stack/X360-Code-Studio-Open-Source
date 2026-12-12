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
