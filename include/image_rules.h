#ifndef KIX_IMAGE_RULES_H
#define KIX_IMAGE_RULES_H

#include <stdint.h>

typedef enum {
    IMAGE_KIND_UNSUPPORTED = 0,
    IMAGE_KIND_ISO,
    IMAGE_KIND_IMG
} ImageKind;

/* Accepts only the final .iso or .img extension, without case sensitivity. */
ImageKind image_kind_from_path(const char *path);

/* A valid raw image is non-empty, sector-aligned and no larger than the target. */
int image_size_is_compatible(uint64_t image_bytes, uint64_t target_bytes, uint32_t sector_bytes);

#endif
