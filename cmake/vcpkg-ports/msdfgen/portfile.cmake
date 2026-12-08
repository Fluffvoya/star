# The upstream MinGW shared build does not export the C++ contour APIs.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH source
    REPO Chlumsky/msdfgen
    REF "v${VERSION}"
    SHA512 5a136996de6ae013d223cd246548613d2928adcd6c3357333447086817351816c1b49e3eb119f3fe299745a50684d312db9410adf7671120b9e38fee8b96ff29
    HEAD_REF master
)

if(VCPKG_CRT_LINKAGE STREQUAL "dynamic")
    set(dynamic_crt ON)
else()
    set(dynamic_crt OFF)
endif()

vcpkg_cmake_configure(
    SOURCE_PATH "${source}"
    OPTIONS
        -DMSDFGEN_CORE_ONLY=ON
        -DMSDFGEN_BUILD_STANDALONE=OFF
        -DMSDFGEN_USE_VCPKG=OFF
        -DMSDFGEN_USE_OPENMP=OFF
        -DMSDFGEN_USE_SKIA=OFF
        -DMSDFGEN_INSTALL=ON
        "-DMSDFGEN_DYNAMIC_RUNTIME=${dynamic_crt}"
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DCMAKE_CXX_VISIBILITY_PRESET=hidden
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/msdfgen)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${source}/LICENSE.txt")
