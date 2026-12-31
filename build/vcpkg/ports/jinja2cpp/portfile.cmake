vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Cheaterdev/Jinja2Cpp
    REF "${VERSION}"
    SHA512 5441c7a5ba4dfa45bced5a6ac31e1ea46810c04574e3d226e1261bfba2e990996325765df19fd89b81ad46365a2d68d5e93081350881a704797a46350b5dc685
    HEAD_REF master
)

string(COMPARE EQUAL "${VCPKG_LIBRARY_LINKAGE}" "dynamic" JINJA2CPP_BUILD_SHARED)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DJINJA2CPP_DEPS_MODE=external
        -DJINJA2CPP_BUILD_TESTS=OFF
        -DJINJA2CPP_STRICT_WARNINGS=OFF
        -DJINJA2CPP_BUILD_SHARED=${JINJA2CPP_BUILD_SHARED}
)

vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(CONFIG_PATH "lib/${PORT}")
vcpkg_fixup_pkgconfig()

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share"
)

file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
