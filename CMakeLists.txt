cmake_minimum_required(VERSION 3.25)
project(KIX_X360_USB_Flasher C)

find_program(NASM_EXECUTABLE nasm REQUIRED)

set(KIX_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(KIX_MBR_BIN "${KIX_GENERATED_DIR}/mbr_boot.bin")
set(KIX_MBR_HEADER "${KIX_GENERATED_DIR}/mbr_boot.h")

add_custom_command(
    OUTPUT "${KIX_MBR_HEADER}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${KIX_GENERATED_DIR}"
    COMMAND "${NASM_EXECUTABLE}" -f bin
        -o "${KIX_MBR_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/boot/mbr.asm"
    COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2c.py"
        "${KIX_MBR_BIN}" "${KIX_MBR_HEADER}"
    DEPENDS boot/mbr.asm tools/bin2c.py
    VERBATIM
)

add_custom_target(kix_boot_assets DEPENDS "${KIX_MBR_HEADER}")

add_executable(KIXFlasher
    main.c
    src/image_rules.c
    src/iso9660.c
    src/fat16_builder.c
)
add_dependencies(KIXFlasher kix_boot_assets)

target_include_directories(KIXFlasher PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    "${KIX_GENERATED_DIR}"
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
