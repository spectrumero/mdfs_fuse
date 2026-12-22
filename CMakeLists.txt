cmake_minimum_required(VERSION 3.18.1)
find_package(PkgConfig)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
   message(FATAL_ERROR "Prevented in-tree build. Please create a build directory, e.g. use cmake -B build")
endif ()

set(VERSION_MAJOR "1")
set(VERSION_MINOR "0")
set(VERSION_PATCH "0")
set(VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}")

project(mdfs_fuse
    VERSION ${VERSION}
    LANGUAGES C
    DESCRIPTION "FUSE driver for SJ Research MDFS filesystems"
)

set(SOURCE_FILES
    src/fuse_main.c
    src/mdfs.c
)

pkg_check_modules(FUSE3 REQUIRED fuse3)

add_executable(${PROJECT_NAME} ${SOURCE_FILES})

target_link_libraries(${PROJECT_NAME} PRIVATE ${FUSE3_LIBRARIES})
target_compile_options(${PROJECT_NAME} PRIVATE ${FUSE3_CFLAGS} -Wall -Wno-comment -Werror)

