cmake_minimum_required(VERSION 3.25)
project(X360CodeStudio C)

add_executable(X360CodeStudio main.c)
set_target_properties(X360CodeStudio PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(X360CodeStudio PRIVATE -Wall -Wextra -Werror)
xsdk_add_xex(X360CodeStudio)
