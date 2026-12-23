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


# --- Installation ---
include(GNUInstallDirs)
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/mdfs-fuse)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/mdfs-fuse RENAME copyright)

# --- Debian package (cpack) ---
set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "mdfs-fuse")             # no underscores allowed
set(CPACK_PACKAGE_CONTACT "Dylan Smith <dyls@alioth.net>")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_STRIP_FILES ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)         # name_version_arch.deb
set(CPACK_DEBIAN_PACKAGE_SECTION "otherosfs")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)          # work out library deps
set(CPACK_DEBIAN_PACKAGE_DEPENDS "fuse3")       # for fusermount3
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/spectrumero/mdfs_fuse")
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
"Mounts disc images from SJ Research MDFS Econet fileservers as a
read-only filesystem, with Acorn metadata as extended attributes.")
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
include(CPack)                                  # must come last
