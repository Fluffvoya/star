vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH source
    REPO SarahWeiii/CoACD
    REF "${VERSION}"
    SHA512 3779e5f908182ecc8a6089ad2a3c3a843d10d3d7534e22a0be48cb207cbdf3571f890fb3d35bfb78d9c75940ea5ac48e959f1f4a9b04d906de83f0e525d6b9e0
    HEAD_REF main
)
vcpkg_from_github(
    OUT_SOURCE_PATH cdt
    REPO artem-ogre/CDT
    REF ec03b309fd18102ab1da069f2edf3b37be5d1fb3
    SHA512 504353e0d588260375347e22d464fd8a938657bcf921415eb5f7100b04f8597723ded6f098aa5612b9afcb201fc2b47951047a0a3f82ee36110713cf10041e09
    HEAD_REF master
)

configure_file("${CURRENT_PORT_DIR}/CMakeLists.txt" "${source}/star-package/CMakeLists.txt" COPYONLY)
vcpkg_cmake_configure(SOURCE_PATH "${source}/star-package" OPTIONS "-DCDT_INCLUDE_DIR=${cdt}/CDT/include")
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME CoACD CONFIG_PATH lib/cmake/CoACD)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${source}/LICENSE" "${cdt}/LICENSE")
