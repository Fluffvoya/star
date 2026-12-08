vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH source
    REPO guillaumeblanc/ozz-animation
    REF 6cbdc790123aa4731d82e255df187b3a8a808256
    SHA512 742e628c568642d9d8090828f9443538a2cc2a80fb857bdf09f5d0bc00a0b12aff4352cd5fa957b40a3186f7c4ce3f8feffe98624a17b7febe0b35a884ae4bdd
    HEAD_REF master
    PATCHES package-targets.patch
)

if(VCPKG_CRT_LINKAGE STREQUAL "dynamic")
    set(dynamic_crt ON)
else()
    set(dynamic_crt OFF)
endif()

vcpkg_cmake_configure(
    SOURCE_PATH "${source}"
    OPTIONS
        -Dozz_build_tools=OFF
        -Dozz_build_samples=OFF
        -Dozz_build_howtos=OFF
        -Dozz_build_tests=OFF
        -Dozz_build_postfix=OFF
        "-Dozz_build_msvc_rt_dll=${dynamic_crt}"
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DCMAKE_CXX_VISIBILITY_PRESET=hidden
        -DCMAKE_VISIBILITY_INLINES_HIDDEN=ON
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/ozz-animation)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_install_copyright(FILE_LIST "${source}/LICENSE.md")
