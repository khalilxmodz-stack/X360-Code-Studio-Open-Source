#include "image_rules.h"

#include <stdio.h>
#include <stdlib.h>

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

int main(void)
{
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

    printf("%u checks, %u failures\n", checks, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
