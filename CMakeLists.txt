cmake_minimum_required(VERSION 3.25)
project(KIX_X360_USB_Flasher C)

add_executable(KIXFlasher
    main.c
    src/image_rules.c
    src/iso9660.c
    src/fat16_builder.c
)

target_include_directories(KIXFlasher PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

set_target_properties(KIXFlasher PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS ON
)

target_compile_options(KIXFlasher PRIVATE
    -Wall
    -Wextra
    -Werror
    -Os
)

xsdk_add_xex(KIXFlasher
    TITLE_ID 0x4B495846
    NAME "KIX X360 USB Flasher"
    VERSION 1.0.0.0
)
